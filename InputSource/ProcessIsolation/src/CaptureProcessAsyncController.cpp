#include "CaptureProcessAsyncController.h"

#ifdef _WIN32

#include "LifecycleTaskRunner.h"

#include <QThread>

#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>

namespace captureipc
{
namespace
{
constexpr std::size_t ErrorCodeBytes = sizeof(std::uint32_t);

std::string workerErrorText(const WireMessage& response)
{
    if (response.payload.size() < ErrorCodeBytes)
        return "Worker returned a malformed Error response.";

    std::uint32_t code = 0;
    for (unsigned i = 0; i < ErrorCodeBytes; ++i)
        code |= static_cast<std::uint32_t>(
            std::to_integer<unsigned char>(response.payload[i])) << (i * 8U);

    std::string detail;
    detail.reserve(response.payload.size() - ErrorCodeBytes);
    for (std::size_t i = ErrorCodeBytes; i < response.payload.size(); ++i)
        detail.push_back(static_cast<char>(std::to_integer<unsigned char>(response.payload[i])));

    return "Capture worker error " + std::to_string(code) +
        (detail.empty() ? "." : ": " + detail);
}

void setWorkerFailure(CaptureProcessAsyncController::Result& result,
                      const WireMessage& response)
{
    result.status = CaptureProcessAsyncController::Status::Failed;
    result.error = workerErrorText(response);
}

void captureException(CaptureProcessAsyncController::Result& result,
                      std::exception_ptr failure)
{
    if (!failure)
        return;
    try
    {
        std::rethrow_exception(failure);
    }
    catch (const std::exception& error)
    {
        result.error = error.what();
    }
    catch (...)
    {
        result.error = "Unknown exception in asynchronous capture-process operation.";
    }
    result.status = CaptureProcessAsyncController::Status::Failed;
}
} // namespace

class CaptureProcessAsyncController::RunnerHolder final
{
public:
    RunnerHolder() = default;
    inputsource::LifecycleTaskRunner runner;
};

CaptureProcessAsyncController::CaptureProcessAsyncController(QObject* parent)
    : CaptureProcessAsyncController(Options{}, parent)
{
}

CaptureProcessAsyncController::CaptureProcessAsyncController(Options options, QObject* parent)
    : QObject(parent), options_(std::move(options)),
      runner_(std::make_unique<RunnerHolder>())
{
}

CaptureProcessAsyncController::~CaptureProcessAsyncController() = default;

bool CaptureProcessAsyncController::onOwnerThread() const noexcept
{
    return QThread::currentThread() == thread();
}

bool CaptureProcessAsyncController::enqueue(
    Operation operation, Task task, Completion completion)
{
    if (!onOwnerThread() || runner_->runner.isRunning() || !task)
        return false;

    auto result = std::make_shared<Result>();
    result->operation = operation;
    const bool started = runner_->runner.start(
        [task = std::move(task), result]() mutable
        {
            task(*result);
        },
        [this, result, completion = std::move(completion)](std::exception_ptr failure) mutable
        {
            captureException(*result, failure);
            if (supervisor_)
            {
                result->workerState = supervisor_->state();
                result->hasWorkerState = true;
            }
            applyResult(*result);
            if (completion)
                completion(std::move(*result));
        });
    return started;
}

void CaptureProcessAsyncController::applyResult(const Result& result) noexcept
{
    if (result.hasWorkerState)
    {
        switch (result.workerState)
        {
        case CaptureProcessSupervisorState::NotStarted:
            if (result.operation == Operation::Start)
                state_ = State::Failed;
            break;
        case CaptureProcessSupervisorState::Starting:
            state_ = State::Starting;
            break;
        case CaptureProcessSupervisorState::Running:
            state_ = State::Running;
            break;
        case CaptureProcessSupervisorState::Failed:
            state_ = State::Failed;
            sourceOpen_ = false;
            if (sourceMetadata_ && sourceMetadata_->sourceGeneration > lastSourceGeneration_)
                lastSourceGeneration_ = sourceMetadata_->sourceGeneration;
            sourceMetadata_.reset();
            activeSourceGeneration_ = 0;
            lastSequence_ = 0;
            break;
        case CaptureProcessSupervisorState::Unreaped:
            state_ = State::Unreaped;
            break;
        case CaptureProcessSupervisorState::Stopped:
            state_ = State::Stopped;
            sourceOpen_ = false;
            if (sourceMetadata_ && sourceMetadata_->sourceGeneration > lastSourceGeneration_)
                lastSourceGeneration_ = sourceMetadata_->sourceGeneration;
            sourceMetadata_.reset();
            activeSourceGeneration_ = 0;
            lastSequence_ = 0;
            break;
        }
    }

    if (result.protocolViolation)
        state_ = State::Failed;

    if (result.status == Status::SourceLost)
    {
        sourceOpen_ = false;
        sourceMetadata_.reset();
        activeSourceGeneration_ = 0;
        lastSequence_ = 0;
    }

    if (result.status == Status::Succeeded)
    {
        switch (result.operation)
        {
        case Operation::Open:
            sourceOpen_ = true;
            sourceMetadata_ = result.sourceMetadata;
            activeSourceGeneration_ = result.sourceMetadata
                ? result.sourceMetadata->sourceGeneration : 0;
            lastSequence_ = 0;
            break;
        case Operation::Read:
            if (result.frame)
            {
                activeSourceGeneration_ = result.frame->descriptor.sourceGeneration;
                lastSourceGeneration_ = activeSourceGeneration_;
                lastSequence_ = result.frame->descriptor.sequence;
            }
            break;
        case Operation::Close:
        case Operation::Shutdown:
            sourceOpen_ = false;
            if (sourceMetadata_ && sourceMetadata_->sourceGeneration > lastSourceGeneration_)
                lastSourceGeneration_ = sourceMetadata_->sourceGeneration;
            sourceMetadata_.reset();
            activeSourceGeneration_ = 0;
            lastSequence_ = 0;
            break;
        default:
            break;
        }
    }

    if (result.status == Status::Succeeded && result.operation == Operation::Start)
        state_ = State::Running;
}

bool CaptureProcessAsyncController::start(
    std::wstring workerExecutablePath, std::wstring workingDirectory,
    Completion completion)
{
    const auto minimumPayload =
        static_cast<std::uint64_t>(FrameDescriptorWireSize) + options_.maximumFrameBytes;
    if (!onOwnerThread() || state_ != State::NotStarted || runner_->runner.isRunning() ||
        workerExecutablePath.empty() || options_.maximumWidth == 0 ||
        options_.maximumHeight == 0 || options_.maximumFrameBytes == 0 ||
        options_.maximumFrameBytes > 256ULL * 1024ULL * 1024ULL ||
        minimumPayload > options_.maximumPayloadBytes ||
        options_.startupTimeout.count() <= 0 || options_.requestTimeout.count() <= 0 ||
        options_.gracefulShutdownTimeout.count() <= 0 ||
        options_.terminationTimeout.count() <= 0)
        return false;

    supervisor_ = std::make_shared<CaptureProcessSupervisor>();
    state_ = State::Starting;
    const auto supervisor = supervisor_;
    const auto options = options_;
    const bool accepted = enqueue(Operation::Start,
        [supervisor, options, executable = std::move(workerExecutablePath),
         directory = std::move(workingDirectory)](Result& result)
        {
            result.status = supervisor->start(
                executable, directory, options.maximumPayloadBytes,
                options.startupTimeout, options.terminationTimeout, result.error,
                options.diagnosticsEnabled)
                ? Status::Succeeded : Status::Failed;
            result.parentDiagnostics = supervisor->diagnosticsSnapshot(0);
            result.parentDiagnostics = supervisor->diagnosticsSnapshot(0);
            result.parentDiagnostics = supervisor->diagnosticsSnapshot(0);
            result.workerState = supervisor->state();
            result.hasWorkerState = true;
        }, std::move(completion));

    if (!accepted)
    {
        supervisor_.reset();
        state_ = State::NotStarted;
    }
    return accepted;
}

bool CaptureProcessAsyncController::open(
    SourceConfiguration configuration, Completion completion)
{
    if (!onOwnerThread() || state_ != State::Running || sourceOpen_ ||
        runner_->runner.isRunning() || !supervisor_)
        return false;

    std::vector<std::byte> payload;
    if (encodeSourceConfiguration(configuration, payload) != ProtocolError::None)
    {
        return enqueue(Operation::Open,
            [](Result& result)
            {
                result.status = Status::Failed;
                result.error = "Source configuration failed protocol validation.";
            }, std::move(completion));
    }

    const auto supervisor = supervisor_;
    const auto timeout = options_.requestTimeout;
    const auto terminationTimeout = options_.terminationTimeout;
    const auto options = options_;
    const auto lastGeneration = lastSourceGeneration_;
    return enqueue(Operation::Open,
        [supervisor, timeout, terminationTimeout, options, lastGeneration,
         payload = std::move(payload)](Result& result) mutable
        {
            WireMessage response;
            if (!supervisor->request(MessageType::Open, std::move(payload), timeout,
                                     terminationTimeout, response, result.error))
            {
                result.status = Status::Failed;
            }
            else if (response.type == MessageType::Error)
            {
                setWorkerFailure(result, response);
            }
            else if (response.type != MessageType::OpenResult)
            {
                result.status = Status::Failed;
                result.protocolViolation = true;
                result.error = "OpenResult has an unexpected response type.";
            }
            else
            {
                captureipc::SourceMetadata wireMetadata;
                if (decodeSourceMetadata(response.payload, wireMetadata) != ProtocolError::None ||
                    wireMetadata.width > options.maximumWidth ||
                    wireMetadata.height > options.maximumHeight ||
                    wireMetadata.sourceGeneration <= lastGeneration)
                {
                    result.status = Status::Failed;
                    result.protocolViolation = true;
                    result.error = "OpenResult source metadata is malformed, out of bounds, or stale.";
                }
                else
                {
                    SourceMetadata metadata;
                    metadata.width = wireMetadata.width;
                    metadata.height = wireMetadata.height;
                    metadata.frameCount = wireMetadata.frameCount;
                    metadata.fpsMicro = wireMetadata.fpsMicro;
                    metadata.durationNanoseconds = wireMetadata.durationNanoseconds;
                    metadata.sourceGeneration = wireMetadata.sourceGeneration;
                    result.sourceMetadata = metadata;
                    result.status = Status::Succeeded;
                }
            }
            result.workerState = supervisor->state();
            result.hasWorkerState = true;
        }, std::move(completion));
}

bool CaptureProcessAsyncController::read(Completion completion)
{
    if (!onOwnerThread() || state_ != State::Running || !sourceOpen_ ||
        runner_->runner.isRunning() || !supervisor_)
        return false;

    const auto supervisor = supervisor_;
    const auto options = options_;
    const auto expectedGeneration = activeSourceGeneration_;
    const auto lastGeneration = lastSourceGeneration_;
    const auto previousSequence = lastSequence_;
    return enqueue(Operation::Read,
        [supervisor, options, expectedGeneration, lastGeneration, previousSequence](Result& result)
        {
            WireMessage response;
            if (!supervisor->request(MessageType::Read, {}, options.requestTimeout,
                                     options.terminationTimeout, response, result.error))
            {
                result.status = Status::Failed;
            }
            else if (response.type == MessageType::Error)
            {
                setWorkerFailure(result, response);
            }
            else if (response.type == MessageType::NoFrameYet || response.type == MessageType::EndOfStream || response.type == MessageType::SourceLost)
            {
                if (!response.payload.empty())
                {
                    result.status = Status::Failed;
                    result.protocolViolation = true;
                    result.error = "Live/EOF/SourceLost response must have an empty payload.";
                }
                else
                {
                    result.status = response.type == MessageType::NoFrameYet ? Status::NoFrameYet :
                        response.type == MessageType::EndOfStream ? Status::EndOfStream : Status::SourceLost;
                }
            }
            else if (response.type != MessageType::Frame ||
                     response.payload.size() < FrameDescriptorWireSize)
            {
                result.status = Status::Failed;
                result.protocolViolation = true;
                result.error = "Frame response is truncated or has an unexpected type.";
            }
            else
            {
                Frame frame;
                const auto descriptorBytes = std::span<const std::byte>(
                    response.payload.data(), FrameDescriptorWireSize);
                const auto decoded = decodeFrameDescriptor(descriptorBytes, frame.descriptor);
                const auto payloadLimit = static_cast<std::uint64_t>(
                    std::numeric_limits<std::size_t>::max() - FrameDescriptorWireSize);
                if (decoded != ProtocolError::None ||
                    validateFrameDescriptor(frame.descriptor, options.maximumWidth,
                                            options.maximumHeight, options.maximumFrameBytes)
                        != ProtocolError::None ||
                    frame.descriptor.sourceGeneration == 0 ||
                    frame.descriptor.sequence == 0 ||
                    (expectedGeneration != 0 &&
                     frame.descriptor.sourceGeneration != expectedGeneration) ||
                    (expectedGeneration == 0 &&
                     frame.descriptor.sourceGeneration <= lastGeneration) ||
                    frame.descriptor.sequence != previousSequence + 1 ||
                    frame.descriptor.payloadBytes > payloadLimit ||
                    response.payload.size() != FrameDescriptorWireSize +
                        static_cast<std::size_t>(frame.descriptor.payloadBytes))
                {
                    result.status = Status::Failed;
                    result.protocolViolation = true;
                    result.error = "Frame descriptor, generation, sequence, or payload length is invalid.";
                }
                else
                {
                    frame.wirePayload = std::move(response.payload);
                    result.frame = std::move(frame);
                    result.status = Status::Succeeded;
                }
            }
            result.workerState = supervisor->state();
            result.hasWorkerState = true;
        }, std::move(completion));
}

bool CaptureProcessAsyncController::seek(
    std::uint64_t targetNanoseconds, std::uint64_t rangeStartNanoseconds,
    std::uint64_t rangeEndNanoseconds, Completion completion)
{
    if (!onOwnerThread() || state_ != State::Running || !sourceOpen_ ||
        runner_->runner.isRunning() || !supervisor_)
        return false;
    std::vector<std::byte> payload;
    const SeekRequest request{targetNanoseconds, rangeStartNanoseconds, rangeEndNanoseconds};
    if (encodeSeekRequest(request, payload) != ProtocolError::None)
        return false;
    const auto supervisor = supervisor_;
    const auto timeout = options_.requestTimeout;
    const auto terminationTimeout = options_.terminationTimeout;
    return enqueue(Operation::Seek,
        [supervisor, timeout, terminationTimeout, parentAfterCursor, payload = std::move(payload)](Result& result) mutable
        {
            WireMessage response;
            if (!supervisor->request(MessageType::Seek, std::move(payload), timeout,
                                     terminationTimeout, response, result.error))
                result.status = Status::Failed;
            else if (response.type == MessageType::Error)
                setWorkerFailure(result, response);
            else if (response.type != MessageType::SeekResult || !response.payload.empty())
            {
                result.status = Status::Failed;
                result.protocolViolation = true;
                result.error = "SeekResult must be an empty response.";
            }
            else
                result.status = Status::Succeeded;
            result.workerState = supervisor->state();
            result.hasWorkerState = true;
        }, std::move(completion));
}

bool CaptureProcessAsyncController::close(Completion completion)
{
    if (!onOwnerThread() || state_ != State::Running || !sourceOpen_ ||
        runner_->runner.isRunning() || !supervisor_)
        return false;

    const auto supervisor = supervisor_;
    const auto timeout = options_.requestTimeout;
    const auto terminationTimeout = options_.terminationTimeout;
    return enqueue(Operation::Close,
        [supervisor, timeout, terminationTimeout](Result& result)
        {
            WireMessage response;
            if (!supervisor->request(MessageType::Close, {}, timeout,
                                     terminationTimeout, response, result.error))
            {
                result.status = Status::Failed;
            }
            else if (response.type == MessageType::Error)
            {
                setWorkerFailure(result, response);
            }
            else if (response.type != MessageType::Status || !response.payload.empty())
            {
                result.status = Status::Failed;
                result.protocolViolation = true;
                result.error = "Close response must be an empty Status message.";
            }
            else
            {
                result.status = Status::Succeeded;
            }
            result.workerState = supervisor->state();
            result.hasWorkerState = true;
        }, std::move(completion));
}

bool CaptureProcessAsyncController::requestDiagnostics(
    std::uint64_t afterCursor, Completion completion)
{
    return requestDiagnostics(afterCursor, 0, std::move(completion));
}

bool CaptureProcessAsyncController::requestDiagnostics(
    std::uint64_t afterCursor, std::uint64_t parentAfterCursor,
    Completion completion)
{
    if (!onOwnerThread() || state_ != State::Running || !options_.diagnosticsEnabled ||
        runner_->runner.isRunning() || !supervisor_)
        return false;

    std::vector<std::byte> payload;
    if (encodeDiagnosticsCursor(afterCursor, payload) != ProtocolError::None)
        return false;

    const auto supervisor = supervisor_;
    const auto timeout = options_.requestTimeout;
    const auto terminationTimeout = options_.terminationTimeout;
    return enqueue(Operation::DiagnosticsSnapshot,
        [supervisor, timeout, terminationTimeout, parentAfterCursor, payload = std::move(payload)](Result& result) mutable
        {
            WireMessage response;
            if (!supervisor->request(MessageType::DiagnosticsSnapshot, std::move(payload),
                                     timeout, terminationTimeout, response, result.error))
            {
                result.status = Status::Failed;
                return;
            }
            if (response.type == MessageType::Error)
            {
                setWorkerFailure(result, response);
                return;
            }
            DiagnosticSnapshot snapshot;
            if (response.type != MessageType::DiagnosticsSnapshotResult ||
                decodeDiagnosticsSnapshot(response.payload, snapshot) != ProtocolError::None)
            {
                result.status = Status::Failed;
                result.protocolViolation = true;
                result.error = "Worker returned a malformed diagnostics snapshot.";
                return;
            }
            result.workerDiagnostics = std::move(snapshot);
            result.parentDiagnostics = supervisor->diagnosticsSnapshot(parentAfterCursor);
            result.status = Status::Succeeded;
        }, std::move(completion));
}

bool CaptureProcessAsyncController::shutdown(Completion completion)
{
    if (!onOwnerThread() || runner_->runner.isRunning() || !supervisor_ ||
        (state_ != State::Running && state_ != State::Failed))
        return false;

    const auto supervisor = supervisor_;
    const auto gracefulTimeout = options_.gracefulShutdownTimeout;
    const auto terminationTimeout = options_.terminationTimeout;
    return enqueue(Operation::Shutdown,
        [supervisor, gracefulTimeout, terminationTimeout](Result& result)
        {
            WireMessage finalResponse;
            const bool stopped = supervisor->shutdown(
                gracefulTimeout, terminationTimeout, result.error, &finalResponse);
            result.status = stopped ? Status::Succeeded : Status::Failed;
            if (stopped && finalResponse.type == MessageType::ShutdownResult)
            {
                DiagnosticSnapshot snapshot;
                if (decodeDiagnosticsSnapshot(finalResponse.payload, snapshot) == ProtocolError::None)
                    result.workerDiagnostics = std::move(snapshot);
                else
                {
                    result.protocolViolation = true;
                    result.error = "Worker final ShutdownResult diagnostics payload is malformed.";
                    result.status = Status::Failed;
                }
            }
            result.parentDiagnostics = supervisor->diagnosticsSnapshot(0);
            result.workerState = supervisor->state();
            result.hasWorkerState = true;
        }, std::move(completion));
}

bool CaptureProcessAsyncController::isBusy() const noexcept
{
    return onOwnerThread() && runner_->runner.isRunning();
}

CaptureProcessAsyncController::State CaptureProcessAsyncController::state() const noexcept
{
    return state_;
}

bool CaptureProcessAsyncController::sourceOpen() const noexcept
{
    return sourceOpen_;
}

std::optional<CaptureProcessAsyncController::SourceMetadata>
CaptureProcessAsyncController::sourceMetadata() const noexcept
{
    return sourceMetadata_;
}

DWORD CaptureProcessAsyncController::workerProcessId() const noexcept
{
    return supervisor_ ? supervisor_->workerProcessId() : 0;
}
} // namespace captureipc

#endif // _WIN32

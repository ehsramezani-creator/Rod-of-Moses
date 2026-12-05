#include "CaptureProcessSupervisor.h"
#ifdef _WIN32
#include "WindowsNamedPipe.h"
#include "WindowsWorkerProcess.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
namespace captureipc
{
namespace
{
constexpr DWORD SupervisorTerminationExitCode = 0xE100U;
using Clock = std::chrono::steady_clock;
std::chrono::milliseconds remainingUntil(Clock::time_point deadline)
{
    return std::max(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()),
                    std::chrono::milliseconds::zero());
}
bool isRequestTypeSupported(MessageType type) noexcept
{
    switch (type)
    {
    case MessageType::Open: case MessageType::Read: case MessageType::Seek:
    case MessageType::Pause: case MessageType::Resume: case MessageType::Close:
    case MessageType::Status: case MessageType::DiagnosticsSnapshot: return true;
    default: return false;
    }
}
bool isExpectedResponse(MessageType request, const WireMessage& response) noexcept
{
    if (response.type == MessageType::Error) return response.payload.size() >= sizeof(std::uint32_t);
    switch (request)
    {
    case MessageType::Open: return response.type == MessageType::OpenResult;
    case MessageType::Read: return response.type == MessageType::Frame || response.type == MessageType::NoFrameYet || response.type == MessageType::EndOfStream || response.type == MessageType::SourceLost;
    case MessageType::Seek: return response.type == MessageType::SeekResult;
    case MessageType::Pause: case MessageType::Resume: case MessageType::Close:
    case MessageType::Status: return response.type == MessageType::Status;
    case MessageType::DiagnosticsSnapshot: return response.type == MessageType::DiagnosticsSnapshotResult;
    default: return false;
    }
}
void appendDiagnostic(std::string& destination, const std::string& detail)
{
    if (detail.empty()) return;
    if (!destination.empty()) destination += " ";
    destination += detail;
}

std::uint64_t currentQpcTicks() noexcept
{
    LARGE_INTEGER value{};
    return QueryPerformanceCounter(&value) && value.QuadPart >= 0
        ? static_cast<std::uint64_t>(value.QuadPart) : 0;
}

class ScopedSupervisorDiagnostic final
{
public:
    ScopedSupervisorDiagnostic(CaptureDiagnosticsCollector* collector,
        DiagnosticOperation operation, std::uint64_t requestId,
        std::uint64_t sourceGeneration, std::uint64_t qpcFrequency,
        bool retainInRing = true) noexcept
        : collector_(collector), active_(collector_ && collector_->enabled()),
          retainInRing_(retainInRing)
    {
        if (!active_)
            return;
        record_.operationId = collector_->nextOperationId();
        record_.requestId = requestId;
        record_.sourceGeneration = sourceGeneration;
        record_.operation = operation;
        record_.outcome = DiagnosticOutcome::BackendError;
        record_.qpcFrequency = qpcFrequency;
        record_.startQpcTicks = currentQpcTicks();
    }

    ~ScopedSupervisorDiagnostic()
    {
        if (!active_)
            return;
        record_.endQpcTicks = currentQpcTicks();
        collector_->record(record_, retainInRing_);
    }

    void setOutcome(DiagnosticOutcome outcome) noexcept { record_.outcome = outcome; }
    void setCancellation(DiagnosticCancellation cancellation) noexcept
    { record_.cancellation = cancellation; }

private:
    CaptureDiagnosticsCollector* collector_ = nullptr;
    bool active_ = false;
    bool retainInRing_ = true;
    DiagnosticRecord record_{};
};
} // namespace
struct CaptureProcessSupervisor::Impl final
{
    WindowsWorkerProcess process;
    WindowsNamedPipe pipe;
    SessionNonce nonce{};
    std::uint64_t nextRequestId = 1;
    std::size_t maximumPayloadBytes = 0;
    bool diagnosticsEnabled = false;
    std::uint64_t qpcFrequency = 0;
    std::uint64_t sourceGeneration = 0;
    std::unique_ptr<CaptureDiagnosticsCollector> diagnostics;
    CaptureProcessSupervisorState state = CaptureProcessSupervisorState::NotStarted;
    bool terminateAndReap(std::chrono::milliseconds timeout, std::string& error)
    {
        if (process.state() == WorkerProcessState::Reaped)
        {
            pipe.closeAfterPeerExit();
            if (pipe.hasUnconfirmedIo())
            {
                state = CaptureProcessSupervisorState::Unreaped;
                appendDiagnostic(error, "Worker exited, but named-pipe I/O completion remains unconfirmed; transport state is retained.");
                return false;
            }
            state = CaptureProcessSupervisorState::Failed;
            return true;
        }
        if (process.state() == WorkerProcessState::Failed ||
            process.state() == WorkerProcessState::NotStarted)
        {
            pipe.closeAfterPeerExit();
            if (pipe.hasUnconfirmedIo())
            {
                state = CaptureProcessSupervisorState::Unreaped;
                appendDiagnostic(error, "Named-pipe I/O completion remains unconfirmed; transport state is retained.");
                return false;
            }
            state = CaptureProcessSupervisorState::Failed;
            return true;
        }
        ScopedSupervisorDiagnostic releaseEvent(diagnostics.get(),
            DiagnosticOperation::ResourceRelease, 0, sourceGeneration, qpcFrequency);
        std::string terminationError;
        if (!process.terminateAndWait(timeout, SupervisorTerminationExitCode, terminationError))
        {
            releaseEvent.setOutcome(DiagnosticOutcome::Unreaped);
            releaseEvent.setCancellation(DiagnosticCancellation::Unconfirmed);
            state = CaptureProcessSupervisorState::Unreaped;
            appendDiagnostic(error, "Worker exit could not be confirmed; process and pipe state are retained.");
            appendDiagnostic(error, terminationError);
            return false;
        }
        pipe.closeAfterPeerExit();
        if (pipe.hasUnconfirmedIo())
        {
            releaseEvent.setOutcome(DiagnosticOutcome::Unreaped);
            releaseEvent.setCancellation(DiagnosticCancellation::Unconfirmed);
            state = CaptureProcessSupervisorState::Unreaped;
            appendDiagnostic(error, "Worker exited, but named-pipe I/O completion remains unconfirmed; transport state is retained.");
            return false;
        }
        releaseEvent.setOutcome(DiagnosticOutcome::Completed);
        releaseEvent.setCancellation(DiagnosticCancellation::ForcedTermination);
        state = CaptureProcessSupervisorState::Failed;
        return true;
    }
    void failAndReap(std::chrono::milliseconds timeout, std::string& error, const char* reason)
    {
        if (reason && *reason) appendDiagnostic(error, reason);
        static_cast<void>(terminateAndReap(timeout, error));
    }
};
CaptureProcessSupervisor::CaptureProcessSupervisor() : impl_(std::make_unique<Impl>()) {}
CaptureProcessSupervisor::~CaptureProcessSupervisor()
{
    if (!impl_) return;
    if (impl_->state == CaptureProcessSupervisorState::Running)
    {
        std::string ignored;
        static_cast<void>(shutdown(std::chrono::milliseconds(500), std::chrono::seconds(5), ignored));
    }
    // Preserve OVERLAPPED storage and handles if process/I/O completion is unconfirmed.
    if (impl_->state == CaptureProcessSupervisorState::Unreaped ||
        impl_->process.state() == WorkerProcessState::Unreaped ||
        impl_->pipe.hasUnconfirmedIo())
        static_cast<void>(impl_.release());
}
bool CaptureProcessSupervisor::start(
    const std::wstring& workerExecutablePath, const std::wstring& workingDirectory,
    std::size_t maximumPayloadBytes, std::chrono::milliseconds startupTimeout,
    std::chrono::milliseconds terminationTimeout, std::string& error,
    bool diagnosticsEnabled)
{
    error.clear();
    if (!impl_ || impl_->state != CaptureProcessSupervisorState::NotStarted)
    { error = "Capture process supervisor can be started exactly once."; return false; }
    if (maximumPayloadBytes == 0 ||
        maximumPayloadBytes > std::numeric_limits<std::size_t>::max() - WireHeaderSize)
    { error = "Capture worker payload bound is zero or exceeds the safe wire-size range."; return false; }
    impl_->maximumPayloadBytes = maximumPayloadBytes;
    impl_->diagnosticsEnabled = diagnosticsEnabled;
    LARGE_INTEGER qpcFrequency{};
    QueryPerformanceFrequency(&qpcFrequency);
    impl_->qpcFrequency = qpcFrequency.QuadPart > 0
        ? static_cast<std::uint64_t>(qpcFrequency.QuadPart) : 0;
    impl_->diagnostics = std::make_unique<CaptureDiagnosticsCollector>(impl_->qpcFrequency);
    impl_->diagnostics->setEnabled(diagnosticsEnabled);
    ScopedSupervisorDiagnostic startEvent(impl_->diagnostics.get(),
        DiagnosticOperation::Start, 0, 0, impl_->qpcFrequency);
    impl_->state = CaptureProcessSupervisorState::Starting;
    std::wstring pipeName;
    if (!WindowsNamedPipe::makeUniquePipeName(pipeName, error) ||
        !WindowsNamedPipe::makeSessionNonce(impl_->nonce, error) ||
        !impl_->pipe.createServer(pipeName, error))
    {
        impl_->state = CaptureProcessSupervisorState::Failed;
        impl_->pipe.closeAfterPeerExit();
        return false;
    }
    if (!impl_->process.launch(workerExecutablePath, {L"--pipe", pipeName}, workingDirectory, error))
    {
        if (impl_->process.state() == WorkerProcessState::Unreaped)
        {
            impl_->state = CaptureProcessSupervisorState::Unreaped;
            appendDiagnostic(error, "Worker startup failed and process exit remains unconfirmed.");
        }
        else
        {
            impl_->state = CaptureProcessSupervisorState::Failed;
            impl_->pipe.closeAfterPeerExit();
        }
        return false;
    }
    const auto deadline = Clock::now() + startupTimeout;
    if (!impl_->pipe.accept(remainingUntil(deadline), error))
    {
        impl_->failAndReap(terminationTimeout, error, "Worker did not connect to its control endpoint.");
        return false;
    }
    WireMessage hello;
    hello.type = MessageType::Hello;
    hello.requestId = impl_->nextRequestId++;
    hello.sessionNonce = impl_->nonce;
    if (encodeProtocolVersionPayload(hello.payload, impl_->diagnosticsEnabled) != ProtocolError::None)
    {
        error = "Could not encode the capture-worker protocol version handshake.";
        impl_->failAndReap(terminationTimeout, error, nullptr);
        return false;
    }
    if (!impl_->pipe.send(hello, impl_->maximumPayloadBytes, remainingUntil(deadline), error))
    {
        impl_->failAndReap(terminationTimeout, error, "Worker handshake request could not be sent.");
        return false;
    }
    WireMessage acknowledgement;
    if (!impl_->pipe.receive(acknowledgement, impl_->maximumPayloadBytes,
                             remainingUntil(deadline), error))
    {
        impl_->failAndReap(terminationTimeout, error, "Worker handshake response was not received.");
        return false;
    }
    std::uint16_t peerMajor = 0, peerMinor = 0;
    bool peerDiagnosticsEnabled = false;
    if (acknowledgement.type != MessageType::HelloAck ||
        acknowledgement.requestId != hello.requestId ||
        acknowledgement.sessionNonce != impl_->nonce ||
        decodeProtocolVersionPayload(acknowledgement.payload, peerMajor, peerMinor, peerDiagnosticsEnabled) != ProtocolError::None ||
        peerMajor != ProtocolMajor || peerMinor != ProtocolMinor ||
        peerDiagnosticsEnabled != impl_->diagnosticsEnabled)
    {
        error = "Worker handshake response has an invalid type, request ID, session nonce, or payload.";
        impl_->failAndReap(terminationTimeout, error, nullptr);
        return false;
    }
    impl_->state = CaptureProcessSupervisorState::Running;
    startEvent.setOutcome(DiagnosticOutcome::Completed);
    return true;
}
bool CaptureProcessSupervisor::request(
    MessageType type, std::vector<std::byte> payload,
    std::chrono::milliseconds requestTimeout, std::chrono::milliseconds terminationTimeout,
    WireMessage& response, std::string& error)
{
    error.clear(); response = {};
    if (!impl_ || impl_->state != CaptureProcessSupervisorState::Running)
    { error = "Capture worker is not running."; return false; }
    if (!isRequestTypeSupported(type))
    { error = "Capture worker request type is not an allowed source command."; return false; }
    if (impl_->nextRequestId == std::numeric_limits<std::uint64_t>::max())
    {
        error = "Capture worker request ID space is exhausted; session must be restarted.";
        impl_->failAndReap(terminationTimeout, error, nullptr);
        return false;
    }
    WireMessage requestMessage;
    requestMessage.type = type;
    requestMessage.requestId = impl_->nextRequestId++;
    requestMessage.sessionNonce = impl_->nonce;
    requestMessage.payload = std::move(payload);
    DiagnosticOperation diagnosticOperation = DiagnosticOperation::ResourceRelease;
    bool retainDiagnostic = true;
    switch (type)
    {
    case MessageType::Open: diagnosticOperation = DiagnosticOperation::Open; break;
    case MessageType::Read: diagnosticOperation = DiagnosticOperation::Read; retainDiagnostic = false; break;
    case MessageType::Seek: diagnosticOperation = DiagnosticOperation::Seek; break;
    case MessageType::Close: diagnosticOperation = DiagnosticOperation::Close; break;
    default: break;
    }
    ScopedSupervisorDiagnostic operationEvent(
        type == MessageType::DiagnosticsSnapshot ? nullptr : impl_->diagnostics.get(),
        diagnosticOperation, requestMessage.requestId,
        type == MessageType::Open ? impl_->sourceGeneration + 1 : impl_->sourceGeneration,
        impl_->qpcFrequency, retainDiagnostic);
    const auto deadline = Clock::now() + requestTimeout;
    if (!impl_->pipe.send(requestMessage, impl_->maximumPayloadBytes, remainingUntil(deadline), error))
    {
        operationEvent.setOutcome(DiagnosticOutcome::TransportError);
        impl_->failAndReap(terminationTimeout, error, "Capture worker request transmission failed.");
        return false;
    }
    if (!impl_->pipe.receive(response, impl_->maximumPayloadBytes, remainingUntil(deadline), error))
    {
        operationEvent.setOutcome(DiagnosticOutcome::RequestTimeout);
        operationEvent.setCancellation(DiagnosticCancellation::SupervisorTimeout);
        impl_->failAndReap(terminationTimeout, error, "Capture worker response missed its request deadline.");
        return false;
    }
    if (response.requestId != requestMessage.requestId ||
        response.sessionNonce != impl_->nonce || !isExpectedResponse(type, response))
    {
        operationEvent.setOutcome(DiagnosticOutcome::TransportError);
        response = {};
        error = "Capture worker returned a stale, uncorrelated, or invalid response.";
        impl_->failAndReap(terminationTimeout, error, nullptr);
        return false;
    }
    if (response.type == MessageType::Error)
        operationEvent.setOutcome(DiagnosticOutcome::BackendError);
    else if (response.type == MessageType::NoFrameYet)
        operationEvent.setOutcome(DiagnosticOutcome::NoFrameYet);
    else if (response.type == MessageType::EndOfStream)
        operationEvent.setOutcome(DiagnosticOutcome::EndOfStream);
    else if (response.type == MessageType::SourceLost)
        operationEvent.setOutcome(DiagnosticOutcome::SourceLost);
    else
        operationEvent.setOutcome(DiagnosticOutcome::Completed);

    if (type == MessageType::Open && response.type == MessageType::OpenResult)
    {
        SourceConfiguration configuration;
        SourceMetadata metadata;
        if (decodeSourceConfiguration(requestMessage.payload, configuration) == ProtocolError::None &&
            decodeSourceMetadata(response.payload, metadata) == ProtocolError::None)
        {
            impl_->sourceGeneration = metadata.sourceGeneration;
            DiagnosticBackend backend = DiagnosticBackend::Unknown;
            if (configuration.type == WorkerSourceType::DirectWindow)
                backend = DiagnosticBackend::DirectWgc;
            else if (configuration.type == WorkerSourceType::RecordedFile)
                backend = DiagnosticBackend::RecordedOpenCv;

            if (impl_->diagnostics)
                impl_->diagnostics->setContext(static_cast<std::uint16_t>(configuration.type),
                                               backend, metadata.sourceGeneration);
        }
    }
    return true;
}
bool CaptureProcessSupervisor::shutdown(
    std::chrono::milliseconds gracefulTimeout, std::chrono::milliseconds terminationTimeout,
    std::string& error, WireMessage* finalResponse)
{
    error.clear();
    if (!impl_) { error = "Capture process supervisor has no active state."; return false; }
    if (impl_->state == CaptureProcessSupervisorState::Stopped) return true;
    if (impl_->state == CaptureProcessSupervisorState::Unreaped)
    { error = "Capture worker is unreaped; its process and transport state remain retained."; return false; }
    if (impl_->state == CaptureProcessSupervisorState::Failed)
    {
        if (impl_->process.state() == WorkerProcessState::Reaped ||
            impl_->process.state() == WorkerProcessState::Failed ||
            impl_->process.state() == WorkerProcessState::NotStarted)
        { impl_->state = CaptureProcessSupervisorState::Stopped; return true; }
        error = "Failed capture worker still requires explicit reaping.";
        return false;
    }
    if (impl_->state != CaptureProcessSupervisorState::Running)
    { error = "Capture worker cannot be stopped from its current lifecycle state."; return false; }
    if (impl_->nextRequestId == std::numeric_limits<std::uint64_t>::max())
    {
        error = "Request ID space is exhausted; graceful shutdown is skipped.";
        std::string terminationError;
        if (!impl_->process.terminateAndWait(terminationTimeout, SupervisorTerminationExitCode,
                                             terminationError))
        {
            impl_->state = CaptureProcessSupervisorState::Unreaped;
            appendDiagnostic(error, terminationError);
            return false;
        }
        impl_->pipe.closeAfterPeerExit();
        if (impl_->pipe.hasUnconfirmedIo())
        {
            impl_->state = CaptureProcessSupervisorState::Unreaped;
            appendDiagnostic(error, "Worker exited, but named-pipe I/O completion remains unconfirmed; transport state is retained.");
            return false;
        }
        impl_->state = CaptureProcessSupervisorState::Stopped;
        return true;
    }
    ScopedSupervisorDiagnostic shutdownEvent(impl_->diagnostics.get(),
        DiagnosticOperation::Shutdown, impl_->nextRequestId, impl_->sourceGeneration,
        impl_->qpcFrequency);
    WireMessage shutdownMessage;
    shutdownMessage.type = MessageType::Shutdown;
    shutdownMessage.requestId = impl_->nextRequestId++;
    shutdownMessage.sessionNonce = impl_->nonce;
    const auto deadline = Clock::now() + gracefulTimeout;
    bool sent = impl_->pipe.send(shutdownMessage, impl_->maximumPayloadBytes,
                                  remainingUntil(deadline), error);
    if (sent)
    {
        WireMessage response;
        if (!impl_->pipe.receive(response, impl_->maximumPayloadBytes,
                                 remainingUntil(deadline), error))
        {
            shutdownEvent.setOutcome(DiagnosticOutcome::RequestTimeout);
            shutdownEvent.setCancellation(DiagnosticCancellation::SupervisorTimeout);
            sent = false;
        }
        else if (response.type != MessageType::ShutdownResult ||
                 response.requestId != shutdownMessage.requestId ||
                 response.sessionNonce != impl_->nonce)
        {
            shutdownEvent.setOutcome(DiagnosticOutcome::TransportError);
            error = "Worker shutdown response has an invalid type, request ID, or session nonce.";
            sent = false;
        }
        else if (finalResponse)
        {
            *finalResponse = std::move(response);
        }
    }
    if (sent && impl_->process.waitForExit(remainingUntil(deadline), nullptr, error))
    {
        ScopedSupervisorDiagnostic releaseEvent(impl_->diagnostics.get(),
            DiagnosticOperation::ResourceRelease, shutdownMessage.requestId,
            impl_->sourceGeneration, impl_->qpcFrequency);
        impl_->pipe.closeAfterPeerExit();
        if (impl_->pipe.hasUnconfirmedIo())
        {
            releaseEvent.setOutcome(DiagnosticOutcome::Unreaped);
            releaseEvent.setCancellation(DiagnosticCancellation::Unconfirmed);
            shutdownEvent.setOutcome(DiagnosticOutcome::Unreaped);
            impl_->state = CaptureProcessSupervisorState::Unreaped;
            appendDiagnostic(error, "Worker exited, but named-pipe I/O completion remains unconfirmed; transport state is retained.");
            return false;
        }
        releaseEvent.setOutcome(DiagnosticOutcome::Completed);
        shutdownEvent.setOutcome(DiagnosticOutcome::Completed);
        impl_->state = CaptureProcessSupervisorState::Stopped;
        return true;
    }
    shutdownEvent.setOutcome(DiagnosticOutcome::ForcedProcessTermination);
    shutdownEvent.setCancellation(DiagnosticCancellation::ForcedTermination);
    ScopedSupervisorDiagnostic releaseEvent(impl_->diagnostics.get(),
        DiagnosticOperation::ResourceRelease, shutdownMessage.requestId,
        impl_->sourceGeneration, impl_->qpcFrequency);
    std::string terminationError;
    if (!impl_->process.terminateAndWait(terminationTimeout, SupervisorTerminationExitCode,
                                         terminationError))
    {
        releaseEvent.setOutcome(DiagnosticOutcome::Unreaped);
        releaseEvent.setCancellation(DiagnosticCancellation::Unconfirmed);
        shutdownEvent.setOutcome(DiagnosticOutcome::Unreaped);
        impl_->state = CaptureProcessSupervisorState::Unreaped;
        appendDiagnostic(error, "Graceful shutdown failed and worker exit could not be confirmed.");
        appendDiagnostic(error, terminationError);
        return false;
    }
    impl_->pipe.closeAfterPeerExit();
    if (impl_->pipe.hasUnconfirmedIo())
    {
        releaseEvent.setOutcome(DiagnosticOutcome::Unreaped);
        releaseEvent.setCancellation(DiagnosticCancellation::Unconfirmed);
        shutdownEvent.setOutcome(DiagnosticOutcome::Unreaped);
        impl_->state = CaptureProcessSupervisorState::Unreaped;
        appendDiagnostic(error, "Worker exited, but named-pipe I/O completion remains unconfirmed; transport state is retained.");
        return false;
    }
    releaseEvent.setOutcome(DiagnosticOutcome::Completed);
    releaseEvent.setCancellation(DiagnosticCancellation::ForcedTermination);
    impl_->state = CaptureProcessSupervisorState::Stopped;
    return true;
}
CaptureProcessSupervisorState CaptureProcessSupervisor::state() const noexcept
{ return impl_ ? impl_->state : CaptureProcessSupervisorState::Unreaped; }
DWORD CaptureProcessSupervisor::workerProcessId() const noexcept
{ return impl_ ? impl_->process.processId() : 0; }
std::optional<DiagnosticSnapshot> CaptureProcessSupervisor::diagnosticsSnapshot(
    std::uint64_t afterCursor) const
{
    if (!impl_ || !impl_->diagnostics || !impl_->diagnostics->enabled())
        return std::nullopt;
    return impl_->diagnostics->snapshot(afterCursor);
}
} // namespace captureipc
#endif // _WIN32

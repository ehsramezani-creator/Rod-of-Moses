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
} // namespace
struct CaptureProcessSupervisor::Impl final
{
    WindowsWorkerProcess process;
    WindowsNamedPipe pipe;
    SessionNonce nonce{};
    std::uint64_t nextRequestId = 1;
    std::size_t maximumPayloadBytes = 0;
    CaptureProcessSupervisorState state = CaptureProcessSupervisorState::NotStarted;
    std::optional<framecore::diagnostics::Snapshot> lastDiagnosticsSnapshot;
    framecore::diagnostics::Collector parentDiagnostics;
    bool diagnosticsEnabled = false;
    void recordParent(framecore::diagnostics::Operation operation, framecore::diagnostics::Stage stage,
                      framecore::diagnostics::Outcome outcome, std::uint64_t requestId,
                      framecore::diagnostics::ClockSample start, framecore::diagnostics::ClockSample end)
    {
        if (!diagnosticsEnabled)
            return;
        framecore::diagnostics::LifecycleRecord record;
        record.operation = operation; record.stage = stage; record.outcome = outcome;
        record.requestId = requestId; record.startTicks = start.ticks; record.endTicks = end.ticks;
        record.qpcFrequency = start.frequency; record.clockDomain = start.domain;
        if (start.domain == 0 || start.domain != end.domain || start.frequency != end.frequency)
        {
            record.outcome = framecore::diagnostics::Outcome::NotObservable;
            record.clockDomain = 0; record.qpcFrequency = 0;
            record.startTicks = 0; record.endTicks = 0;
        }
        parentDiagnostics.record(record);
    }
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
        const bool terminationWasRequired = process.isRunning();
        const auto terminationStarted = framecore::diagnostics::sampleClock();
        std::string terminationError;
        const bool terminationSucceeded = process.terminateAndWait(timeout, SupervisorTerminationExitCode, terminationError);
        const auto terminationEnded = framecore::diagnostics::sampleClock();
        recordParent(framecore::diagnostics::Operation::Shutdown,
            framecore::diagnostics::Stage::WorkerTermination,
            terminationSucceeded ? (terminationWasRequired ? framecore::diagnostics::Outcome::ForcedTermination : framecore::diagnostics::Outcome::NotObservable) : framecore::diagnostics::Outcome::Unreaped,
            0, terminationStarted, terminationEnded);
        if (!terminationSucceeded)
        {
            state = CaptureProcessSupervisorState::Unreaped;
            appendDiagnostic(error, "Worker exit could not be confirmed; process and pipe state are retained.");
            appendDiagnostic(error, terminationError);
            return false;
        }
        const auto pipeCompletionStarted = framecore::diagnostics::sampleClock();
        pipe.closeAfterPeerExit();
        const bool pipeCompletionUnconfirmed = pipe.hasUnconfirmedIo();
        const auto pipeCompletionEnded = framecore::diagnostics::sampleClock();
        recordParent(framecore::diagnostics::Operation::Shutdown,
            framecore::diagnostics::Stage::PipeCompletion,
            pipeCompletionUnconfirmed ? framecore::diagnostics::Outcome::Unreaped : framecore::diagnostics::Outcome::Completed,
            0, pipeCompletionStarted, pipeCompletionEnded);
        if (pipeCompletionUnconfirmed)
        {
            state = CaptureProcessSupervisorState::Unreaped;
            appendDiagnostic(error, "Worker exited, but named-pipe I/O completion remains unconfirmed; transport state is retained.");
            return false;
        }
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
    std::chrono::milliseconds terminationTimeout, std::string& error)
{
    error.clear();
    if (!impl_ || impl_->state != CaptureProcessSupervisorState::NotStarted)
    { error = "Capture process supervisor can be started exactly once."; return false; }
    if (maximumPayloadBytes == 0 ||
        maximumPayloadBytes > std::numeric_limits<std::size_t>::max() - WireHeaderSize)
    { error = "Capture worker payload bound is zero or exceeds the safe wire-size range."; return false; }
    impl_->maximumPayloadBytes = maximumPayloadBytes;
    impl_->lastDiagnosticsSnapshot.reset();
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
    HandshakeDescriptor handshake;
    wchar_t diagnosticsSetting[8]{};
    const DWORD diagnosticsSettingLength = GetEnvironmentVariableW(
        L"ROD_CAPTURE_DIAGNOSTICS", diagnosticsSetting, 8U);
    handshake.flags = diagnosticsSettingLength == 1 && diagnosticsSetting[0] == L'1' ? 1U : 0U;
    impl_->diagnosticsEnabled = (handshake.flags & 1U) != 0;
    if (encodeHandshakeDescriptor(handshake, hello.payload) != ProtocolError::None)
    {
        error = "Local diagnostics handshake descriptor is invalid.";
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
    if (acknowledgement.type != MessageType::HelloAck ||
        acknowledgement.requestId != hello.requestId ||
        acknowledgement.sessionNonce != impl_->nonce || acknowledgement.payload != hello.payload)
    {
        error = "Worker handshake response has an invalid type, request ID, session nonce, or payload.";
        impl_->failAndReap(terminationTimeout, error, nullptr);
        return false;
    }
    impl_->state = CaptureProcessSupervisorState::Running;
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
    const auto deadline = Clock::now() + requestTimeout;
    const auto sendStarted = framecore::diagnostics::sampleClock();
    const bool sent = impl_->pipe.send(requestMessage, impl_->maximumPayloadBytes, remainingUntil(deadline), error);
    const auto sendEnded = framecore::diagnostics::sampleClock();
    const auto operation = type == MessageType::Open ? framecore::diagnostics::Operation::Open :
        type == MessageType::Read ? framecore::diagnostics::Operation::Read :
        type == MessageType::Seek ? framecore::diagnostics::Operation::Seek :
        type == MessageType::Close ? framecore::diagnostics::Operation::Close :
        framecore::diagnostics::Operation::Unknown;
    impl_->recordParent(operation, framecore::diagnostics::Stage::ParentPipeSend,
        sent ? framecore::diagnostics::Outcome::Completed : framecore::diagnostics::Outcome::NotObservable,
        requestMessage.requestId, sendStarted, sendEnded);
    if (!sent)
    {
        impl_->failAndReap(terminationTimeout, error, "Capture worker request transmission failed.");
        return false;
    }
    const auto receiveStarted = framecore::diagnostics::sampleClock();
    const bool received = impl_->pipe.receive(response, impl_->maximumPayloadBytes, remainingUntil(deadline), error);
    const auto receiveEnded = framecore::diagnostics::sampleClock();
    impl_->recordParent(operation, framecore::diagnostics::Stage::ParentPipeReceive,
        received ? framecore::diagnostics::Outcome::Completed : framecore::diagnostics::Outcome::RequestTimeout,
        requestMessage.requestId, receiveStarted, receiveEnded);
    if (!received)
    {
        impl_->failAndReap(terminationTimeout, error, "Capture worker response missed its request deadline.");
        return false;
    }
    if (response.requestId != requestMessage.requestId ||
        response.sessionNonce != impl_->nonce || !isExpectedResponse(type, response))
    {
        response = {};
        error = "Capture worker returned a stale, uncorrelated, or invalid response.";
        impl_->failAndReap(terminationTimeout, error, nullptr);
        return false;
    }
    if (type == MessageType::DiagnosticsSnapshot)
    {
        framecore::diagnostics::Snapshot snapshot;
        if (response.type == MessageType::DiagnosticsSnapshotResult)
        {
            if (decodeDiagnosticsSnapshot(response.payload, snapshot) != ProtocolError::None)
            {
                response = {};
                error = "Capture worker diagnostics snapshot is malformed; capture worker remains running.";
                return false;
            }
            impl_->lastDiagnosticsSnapshot = snapshot;
        }
    }
    return true;
}
bool CaptureProcessSupervisor::shutdown(
    std::chrono::milliseconds gracefulTimeout, std::chrono::milliseconds terminationTimeout,
    std::string& error)
{
    error.clear();
    if (!impl_) { error = "Capture process supervisor has no active state."; return false; }
    if (impl_->state == CaptureProcessSupervisorState::Stopped) return true;
    // Do not mistake an earlier cursor snapshot for the final ShutdownResult.
    impl_->lastDiagnosticsSnapshot.reset();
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
        const auto reapObserved = framecore::diagnostics::sampleClock();
        impl_->recordParent(framecore::diagnostics::Operation::Shutdown,
            framecore::diagnostics::Stage::WorkerReap, framecore::diagnostics::Outcome::Completed,
            0, reapObserved, reapObserved);
        const auto pipeCompletionStarted = framecore::diagnostics::sampleClock();
        impl_->pipe.closeAfterPeerExit();
        const bool pipeCompletionUnconfirmed = impl_->pipe.hasUnconfirmedIo();
        const auto pipeCompletionEnded = framecore::diagnostics::sampleClock();
        impl_->recordParent(framecore::diagnostics::Operation::Shutdown,
            framecore::diagnostics::Stage::PipeCompletion,
            pipeCompletionUnconfirmed ? framecore::diagnostics::Outcome::Unreaped : framecore::diagnostics::Outcome::Completed,
            0, pipeCompletionStarted, pipeCompletionEnded);
        if (pipeCompletionUnconfirmed)
        {
            impl_->state = CaptureProcessSupervisorState::Unreaped;
            appendDiagnostic(error, "Worker exited, but named-pipe I/O completion remains unconfirmed; transport state is retained.");
            return false;
        }
        impl_->state = CaptureProcessSupervisorState::Stopped;
        return true;
    }
    WireMessage shutdownMessage;
    shutdownMessage.type = MessageType::Shutdown;
    shutdownMessage.requestId = impl_->nextRequestId++;
    shutdownMessage.sessionNonce = impl_->nonce;
    const auto deadline = Clock::now() + gracefulTimeout;
    const auto gracefulStarted = framecore::diagnostics::sampleClock();
    const bool sent = impl_->pipe.send(shutdownMessage, impl_->maximumPayloadBytes,
                                       remainingUntil(deadline), error);
    WireMessage finalResponse;
    framecore::diagnostics::Snapshot finalSnapshot;
    const bool receivedFinal = sent &&
        impl_->pipe.receive(finalResponse, framecore::diagnostics::MaximumSnapshotBytes,
                            remainingUntil(deadline), error);
    const auto gracefulEnded = framecore::diagnostics::sampleClock();
    impl_->recordParent(framecore::diagnostics::Operation::Shutdown,
        framecore::diagnostics::Stage::GracefulShutdown,
        receivedFinal ? framecore::diagnostics::Outcome::Completed : framecore::diagnostics::Outcome::NotObservable,
        shutdownMessage.requestId, gracefulStarted, gracefulEnded);
    const bool correlatedFinal = receivedFinal &&
        finalResponse.type == MessageType::ShutdownResult &&
        finalResponse.requestId == shutdownMessage.requestId &&
        finalResponse.sessionNonce == impl_->nonce;
    const bool validFinal = correlatedFinal &&
        decodeDiagnosticsSnapshot(finalResponse.payload, finalSnapshot) == ProtocolError::None;
    // Preserve a valid child snapshot even if the worker later misses process-exit confirmation.
    if (validFinal)
        impl_->lastDiagnosticsSnapshot = finalSnapshot;
    if (sent && impl_->process.waitForExit(remainingUntil(deadline), nullptr, error))
    {
        if (!validFinal)
            appendDiagnostic(error, "Worker exited gracefully, but its final diagnostics snapshot was unavailable or invalid.");
        const auto reapObserved = framecore::diagnostics::sampleClock();
        impl_->recordParent(framecore::diagnostics::Operation::Shutdown,
            framecore::diagnostics::Stage::WorkerReap, framecore::diagnostics::Outcome::Completed,
            shutdownMessage.requestId, reapObserved, reapObserved);
        const auto pipeCompletionStarted = framecore::diagnostics::sampleClock();
        impl_->pipe.closeAfterPeerExit();
        const bool pipeCompletionUnconfirmed = impl_->pipe.hasUnconfirmedIo();
        const auto pipeCompletionEnded = framecore::diagnostics::sampleClock();
        impl_->recordParent(framecore::diagnostics::Operation::Shutdown,
            framecore::diagnostics::Stage::PipeCompletion,
            pipeCompletionUnconfirmed ? framecore::diagnostics::Outcome::Unreaped : framecore::diagnostics::Outcome::Completed,
            shutdownMessage.requestId, pipeCompletionStarted, pipeCompletionEnded);
        if (pipeCompletionUnconfirmed)
        {
            impl_->state = CaptureProcessSupervisorState::Unreaped;
            appendDiagnostic(error, "Worker exited, but named-pipe I/O completion remains unconfirmed; transport state is retained.");
            return false;
        }
        impl_->state = CaptureProcessSupervisorState::Stopped;
        return true;
    }
    const bool terminationWasRequired = impl_->process.isRunning();
    const auto terminationStarted = framecore::diagnostics::sampleClock();
    std::string terminationError;
    const bool terminationSucceeded = impl_->process.terminateAndWait(
        terminationTimeout, SupervisorTerminationExitCode, terminationError);
    const auto terminationEnded = framecore::diagnostics::sampleClock();
    impl_->recordParent(framecore::diagnostics::Operation::Shutdown,
        framecore::diagnostics::Stage::WorkerTermination,
        terminationSucceeded ? (terminationWasRequired ? framecore::diagnostics::Outcome::ForcedTermination : framecore::diagnostics::Outcome::NotObservable) : framecore::diagnostics::Outcome::Unreaped,
        shutdownMessage.requestId, terminationStarted, terminationEnded);
    if (!terminationSucceeded)
    {
        impl_->state = CaptureProcessSupervisorState::Unreaped;
        appendDiagnostic(error, "Graceful shutdown failed and worker exit could not be confirmed.");
        appendDiagnostic(error, terminationError);
        return false;
    }
    const auto reapObserved = framecore::diagnostics::sampleClock();
    impl_->recordParent(framecore::diagnostics::Operation::Shutdown,
        framecore::diagnostics::Stage::WorkerReap, framecore::diagnostics::Outcome::Completed,
        shutdownMessage.requestId, reapObserved, reapObserved);
    const auto pipeCompletionStarted = framecore::diagnostics::sampleClock();
    impl_->pipe.closeAfterPeerExit();
    const bool pipeCompletionUnconfirmed = impl_->pipe.hasUnconfirmedIo();
    const auto pipeCompletionEnded = framecore::diagnostics::sampleClock();
    impl_->recordParent(framecore::diagnostics::Operation::Shutdown,
        framecore::diagnostics::Stage::PipeCompletion,
        pipeCompletionUnconfirmed ? framecore::diagnostics::Outcome::Unreaped : framecore::diagnostics::Outcome::Completed,
        shutdownMessage.requestId, pipeCompletionStarted, pipeCompletionEnded);
    if (pipeCompletionUnconfirmed)
    {
        impl_->state = CaptureProcessSupervisorState::Unreaped;
        appendDiagnostic(error, "Worker exited, but named-pipe I/O completion remains unconfirmed; transport state is retained.");
        return false;
    }
    impl_->state = CaptureProcessSupervisorState::Stopped;
    return true;
}
CaptureProcessSupervisorState CaptureProcessSupervisor::state() const noexcept
{ return impl_ ? impl_->state : CaptureProcessSupervisorState::Unreaped; }
DWORD CaptureProcessSupervisor::workerProcessId() const noexcept
{ return impl_ ? impl_->process.processId() : 0; }
std::optional<framecore::diagnostics::Snapshot> CaptureProcessSupervisor::lastDiagnosticsSnapshot() const noexcept
{ return impl_ ? impl_->lastDiagnosticsSnapshot : std::nullopt; }
framecore::diagnostics::Snapshot CaptureProcessSupervisor::parentDiagnosticsSnapshot() const noexcept
{ return impl_ ? impl_->parentDiagnostics.snapshot() : framecore::diagnostics::Snapshot{}; }
} // namespace captureipc
#endif // _WIN32

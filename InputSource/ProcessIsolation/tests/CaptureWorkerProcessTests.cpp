#include "WindowsWorkerProcess.h"
#include "WindowsNamedPipe.h"

#ifdef _WIN32

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace
{
void check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void runPipeScenario(const std::wstring& helperPath, std::size_t responsePayloadBytes,
                     std::size_t receiveLimit, bool expectAccepted)
{
    std::string error;
    std::wstring pipeName;
    check(captureipc::WindowsNamedPipe::makeUniquePipeName(pipeName, error),
          "unique local pipe name is generated");

    captureipc::WindowsNamedPipe pipe;
    check(pipe.createServer(pipeName, error), "current-user-only pipe server is created");

    captureipc::WindowsWorkerProcess child;
    check(child.launch(helperPath,
                       {L"--pipe-client", pipeName, std::to_wstring(responsePayloadBytes)},
                       L"", error),
          "pipe test child launches inside its Job Object");
    check(pipe.accept(std::chrono::seconds(5), error),
          "named-pipe client connects before the deadline");

    captureipc::WireMessage hello;
    hello.type = captureipc::MessageType::Hello;
    hello.requestId = 41;
    check(captureipc::WindowsNamedPipe::makeSessionNonce(hello.sessionNonce, error),
          "cryptographically generated session nonce is nonzero");
    check(pipe.send(hello, 256U * 1024U, std::chrono::seconds(5), error),
          "parent sends protocol handshake");

    captureipc::WireMessage acknowledgement;
    const bool received = pipe.receive(acknowledgement, receiveLimit,
                                       std::chrono::seconds(5), error);
    check(received == expectAccepted,
          "receive enforces configured payload bound");
    if (expectAccepted)
    {
        check(acknowledgement.type == captureipc::MessageType::HelloAck,
              "worker handshake response type is validated");
        check(acknowledgement.requestId == hello.requestId,
              "handshake response correlates to its request");
        check(acknowledgement.sessionNonce == hello.sessionNonce,
              "handshake response carries the session nonce");
        check(acknowledgement.payload.size() == responsePayloadBytes,
              "large response is reconstructed across pipe transfers");
        for (std::size_t index = 0; index < acknowledgement.payload.size(); ++index)
            check(acknowledgement.payload[index] ==
                      static_cast<std::byte>(index & 0xFFU),
                  "large response payload bytes retain their order");
    }

    if (expectAccepted)
    {
        captureipc::WireMessage shutdown;
        shutdown.type = captureipc::MessageType::Shutdown;
        shutdown.requestId = 42;
        shutdown.sessionNonce = hello.sessionNonce;
        check(pipe.send(shutdown, 256U * 1024U, std::chrono::seconds(5), error),
              "parent sends worker shutdown");
        check(child.waitForExit(std::chrono::seconds(5), nullptr, error),
              "pipe client exits before the deadline");
    }
    else
    {
        check(child.terminateAndWait(std::chrono::seconds(5), 0xE002, error),
              "worker is terminated after an oversized message is rejected");
    }
    pipe.closeAfterPeerExit();
}

struct ForcedWaitState final
{
    unsigned int zeroTimeoutsToForce = 2;
};

DWORD WINAPI forceInitialTimeouts(HANDLE handle, DWORD timeout, void* context)
{
    auto* state = static_cast<ForcedWaitState*>(context);
    if (timeout == 0 && state && state->zeroTimeoutsToForce > 0)
    {
        --state->zeroTimeoutsToForce;
        return WAIT_TIMEOUT;
    }
    return ::WaitForSingleObject(handle, timeout);
}

void runUnconfirmedCancellationScenario(const std::wstring& helperPath)
{
    std::string error;
    std::wstring pipeName;
    check(captureipc::WindowsNamedPipe::makeUniquePipeName(pipeName, error),
          "cancellation test creates a unique pipe name");

    ForcedWaitState waitState;
    const captureipc::WindowsNamedPipeTestHooks hooks{&forceInitialTimeouts, &waitState};
    captureipc::WindowsNamedPipe pipe(&hooks);
    check(pipe.createServer(pipeName, error), "cancellation test creates its pipe server");

    captureipc::WindowsWorkerProcess child;
    check(child.launch(helperPath, {L"--pipe-stall-client", pipeName}, L"", error),
          "silent pipe peer launches under process containment");
    check(pipe.accept(std::chrono::seconds(5), error),
          "silent pipe peer connects");

    captureipc::WireMessage hello;
    hello.type = captureipc::MessageType::Hello;
    hello.requestId = 71;
    check(captureipc::WindowsNamedPipe::makeSessionNonce(hello.sessionNonce, error),
          "cancellation test nonce is generated");
    check(pipe.send(hello, 256U * 1024U, std::chrono::seconds(5), error),
          "cancellation test sends handshake");
    captureipc::WireMessage acknowledgement;
    check(pipe.receive(acknowledgement, 256U * 1024U, std::chrono::seconds(5), error),
          "silent peer acknowledges handshake");

    captureipc::WireMessage request;
    request.type = captureipc::MessageType::Read;
    request.requestId = 72;
    request.sessionNonce = hello.sessionNonce;
    check(pipe.send(request, 256U * 1024U, std::chrono::seconds(5), error),
          "cancellation test sends a read request");

    captureipc::WireMessage response;
    check(!pipe.receive(response, 256U * 1024U, std::chrono::milliseconds(0), error),
          "read deadline expires while peer remains silent");
    check(pipe.hasUnconfirmedIo(),
          "unconfirmed cancellation retains OVERLAPPED, event, and I/O buffer state");
    check(waitState.zeroTimeoutsToForce == 0,
          "test forced both the initial timeout and unconfirmed cancellation observation");

    check(child.terminateAndWait(std::chrono::seconds(5), 0xE003, error),
          "silent peer is terminated and process exit is confirmed");
    pipe.closeAfterPeerExit();
    check(!pipe.hasUnconfirmedIo(),
          "retained I/O state is released only after peer exit and pipe closure");
    check(!pipe.connected(), "closed pipe is no longer connected");
}

}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2)
        return 2;

    const std::wstring helperPath = argv[1];
    std::string error;
    DWORD exitCode = 0;

    captureipc::WindowsWorkerProcess cleanExit;
    check(cleanExit.launch(helperPath, {L"--exit", L"23"}, L"", error),
          "contained helper process launches");
    check(cleanExit.state() == captureipc::WorkerProcessState::Running,
          "launched process enters Running state");
    check(cleanExit.waitForExit(std::chrono::seconds(5), &exitCode, error),
          "clean helper process exits before deadline");
    check(exitCode == 23, "worker exit code is observed");
    check(cleanExit.state() == captureipc::WorkerProcessState::Reaped,
          "confirmed exit enters Reaped state");

    captureipc::WindowsWorkerProcess blocked;
    check(blocked.launch(helperPath, {L"--hang", L"0"}, L"", error),
          "blocking helper process launches");
    check(!blocked.waitForExit(std::chrono::milliseconds(20), nullptr, error),
          "wait deadline does not block indefinitely");
    check(blocked.state() == captureipc::WorkerProcessState::Running,
          "ordinary wait timeout preserves the live process handle");
    check(blocked.terminateAndWait(std::chrono::seconds(5), 0xE001, error),
          "Job Object termination is followed by confirmed process exit");
    check(blocked.state() == captureipc::WorkerProcessState::Reaped,
          "terminated process is reaped");

    captureipc::WindowsWorkerProcess invalid;
    check(!invalid.launch(L"Z:\\missing\\InputSourceWorker.exe", {}, L"", error),
          "missing executable fails closed");
    check(invalid.state() == captureipc::WorkerProcessState::Failed,
          "failed launch is not marked running");

    runPipeScenario(helperPath, 96U * 1024U, 128U * 1024U, true);
    runPipeScenario(helperPath, 4U * 1024U, 64U, false);
    runUnconfirmedCancellationScenario(helperPath);

    std::cout << "All CaptureWorkerProcess and named-pipe tests passed, including unconfirmed cancellation retention.\n";
    return EXIT_SUCCESS;
}

#endif

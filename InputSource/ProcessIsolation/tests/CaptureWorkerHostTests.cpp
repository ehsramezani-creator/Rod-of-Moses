#include "WindowsNamedPipe.h"
#include "WindowsWorkerProcess.h"

#ifdef _WIN32

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace
{
constexpr std::size_t MaximumPayloadBytes = 1024U * 1024U;

void check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

std::uint32_t readUint32(const std::vector<std::byte>& payload)
{
    if (payload.size() < 4)
        return 0;
    std::uint32_t value = 0;
    for (unsigned int index = 0; index < 4; ++index)
        value |= static_cast<std::uint32_t>(std::to_integer<unsigned char>(payload[index]))
                 << (index * 8U);
    return value;
}

void runWorkerSession(const std::wstring& workerPath)
{
    std::string error;
    std::wstring pipeName;
    captureipc::SessionNonce nonce{};
    check(captureipc::WindowsNamedPipe::makeUniquePipeName(pipeName, error),
          "production worker endpoint name is generated");
    check(captureipc::WindowsNamedPipe::makeSessionNonce(nonce, error),
          "production worker session nonce is generated");

    captureipc::WindowsNamedPipe pipe;
    check(pipe.createServer(pipeName, error),
          "production worker endpoint is restricted to the current user");

    captureipc::WindowsWorkerProcess worker;
    check(worker.launch(workerPath, {L"--pipe", pipeName}, L"", error),
          "production InputSourceWorker launches in its Job Object");
    check(pipe.accept(std::chrono::seconds(5), error),
          "production worker connects to its parent endpoint");

    captureipc::WireMessage hello;
    hello.type = captureipc::MessageType::Hello;
    hello.requestId = 1;
    hello.sessionNonce = nonce;
    check(pipe.send(hello, MaximumPayloadBytes, std::chrono::seconds(5), error),
          "parent sends the production worker handshake");

    captureipc::WireMessage acknowledgement;
    check(pipe.receive(acknowledgement, MaximumPayloadBytes,
                       std::chrono::seconds(5), error),
          "production worker returns HelloAck");
    check(acknowledgement.type == captureipc::MessageType::HelloAck,
          "production worker acknowledges the protocol");
    check(acknowledgement.requestId == hello.requestId,
          "production worker correlates the handshake request");
    check(acknowledgement.sessionNonce == nonce,
          "production worker echoes the exact session nonce");
    check(acknowledgement.payload.empty(),
          "HelloAck has no unversioned extension payload");

    captureipc::WireMessage open;
    open.type = captureipc::MessageType::Open;
    open.requestId = 2;
    open.sessionNonce = nonce;
    check(pipe.send(open, MaximumPayloadBytes, std::chrono::seconds(5), error),
          "parent sends an Open command to the production worker");

    captureipc::WireMessage response;
    check(pipe.receive(response, MaximumPayloadBytes, std::chrono::seconds(5), error),
          "production worker returns a response for Open");
    check(response.type == captureipc::MessageType::Error,
          "unwired capture backend is reported as an explicit Error");
    check(response.requestId == open.requestId,
          "Open error correlates to the original request");
    check(response.sessionNonce == nonce,
          "Open error remains bound to the active session");
    check(readUint32(response.payload) == static_cast<std::uint32_t>(captureipc::WorkerErrorCode::BackendNotAvailable),
          "Open error identifies BackendNotAvailable");

    captureipc::WireMessage shutdown;
    shutdown.type = captureipc::MessageType::Shutdown;
    shutdown.requestId = 3;
    shutdown.sessionNonce = nonce;
    check(pipe.send(shutdown, MaximumPayloadBytes, std::chrono::seconds(5), error),
          "parent requests graceful worker shutdown");
    check(worker.waitForExit(std::chrono::seconds(5), nullptr, error),
          "production worker exits before the shutdown deadline");
    check(worker.state() == captureipc::WorkerProcessState::Reaped,
          "production worker reaches confirmed Reaped state");
    pipe.closeAfterPeerExit();
}

void runWorkerRejectsWrongHandshake(const std::wstring& workerPath)
{
    std::string error;
    std::wstring pipeName;
    captureipc::SessionNonce nonce{};
    check(captureipc::WindowsNamedPipe::makeUniquePipeName(pipeName, error),
          "negative test endpoint name is generated");
    check(captureipc::WindowsNamedPipe::makeSessionNonce(nonce, error),
          "negative test session nonce is generated");

    captureipc::WindowsNamedPipe pipe;
    check(pipe.createServer(pipeName, error),
          "negative test endpoint is created");

    captureipc::WindowsWorkerProcess worker;
    check(worker.launch(workerPath, {L"--pipe", pipeName}, L"", error),
          "production worker launches for invalid-handshake test");
    check(pipe.accept(std::chrono::seconds(5), error),
          "production worker connects for invalid-handshake test");

    captureipc::WireMessage invalidHello;
    invalidHello.type = captureipc::MessageType::Status;
    invalidHello.requestId = 1;
    invalidHello.sessionNonce = nonce;
    check(pipe.send(invalidHello, MaximumPayloadBytes, std::chrono::seconds(5), error),
          "parent sends a non-Hello first message");

    DWORD exitCode = 0;
    check(worker.waitForExit(std::chrono::seconds(5), &exitCode, error),
          "worker rejects the invalid handshake and exits");
    check(exitCode == 12,
          "worker reports the invalid first message with the expected exit code");
    pipe.closeAfterPeerExit();
}
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2)
        return 2;

    const std::wstring workerPath = argv[1];
    runWorkerSession(workerPath);
    runWorkerRejectsWrongHandshake(workerPath);

    std::cout << "All production InputSourceWorker host tests passed.\n";
    return EXIT_SUCCESS;
}

#endif

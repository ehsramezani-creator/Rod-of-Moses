#include "CaptureProcessSupervisor.h"
#ifdef _WIN32
#include <Windows.h>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
namespace
{
void check(bool condition, const char* message)
{
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(EXIT_FAILURE); }
}
std::uint32_t readUint32(const std::vector<std::byte>& payload)
{
    if (payload.size() < 4) return 0;
    std::uint32_t value = 0;
    for (unsigned int index = 0; index < 4; ++index)
        value |= static_cast<std::uint32_t>(std::to_integer<unsigned char>(payload[index])) << (index * 8U);
    return value;
}
void runFaultCase(const wchar_t* workerPath, const wchar_t* mode,
                  std::chrono::milliseconds requestTimeout, const char* description,
                  captureipc::MessageType requestType = captureipc::MessageType::Open)
{
    check(SetEnvironmentVariableW(L"CAPTURE_WORKER_FAULT_MODE", mode) != 0,
          "fault mode environment variable is set");
    captureipc::CaptureProcessSupervisor supervisor;
    std::string error;
    const bool started = supervisor.start(workerPath, L"", 1024U * 1024U,
                                          std::chrono::seconds(5), std::chrono::seconds(5), error);
    check(SetEnvironmentVariableW(L"CAPTURE_WORKER_FAULT_MODE", nullptr) != 0,
          "fault mode environment variable is cleared after child launch");
    check(started, "fault-injection worker completes the normal startup handshake");
    if (std::wstring(mode) == L"disconnect")
        Sleep(150);
    captureipc::WireMessage response;
    const bool accepted = supervisor.request(requestType, {},
        requestTimeout, std::chrono::seconds(5), response, error);
    check(!accepted, description);
    check(supervisor.state() == captureipc::CaptureProcessSupervisorState::Failed,
          "failed request terminates the worker and confirms process reap");
}
}
int wmain(int argc, wchar_t** argv)
{
    if (argc != 3) return 2;
    captureipc::CaptureProcessSupervisor supervisor;
    std::string error;
    check(supervisor.start(argv[1], L"", 1024U * 1024U, std::chrono::seconds(5),
                           std::chrono::seconds(5), error),
          "supervisor launches worker and validates the Hello handshake");
    check(supervisor.state() == captureipc::CaptureProcessSupervisorState::Running,
          "successful handshake enters Running state");
    check(supervisor.workerProcessId() != 0, "supervisor exposes active worker process ID");
    captureipc::WireMessage response;
    check(!supervisor.request(captureipc::MessageType::Hello, {}, std::chrono::seconds(1),
                              std::chrono::seconds(1), response, error),
          "supervisor rejects internal handshake messages as source commands");
    check(supervisor.state() == captureipc::CaptureProcessSupervisorState::Running,
          "invalid local command does not damage the active worker");
    check(supervisor.request(captureipc::MessageType::Open, {}, std::chrono::seconds(5),
                             std::chrono::seconds(5), response, error),
          "supervisor sends a correlated Open request and receives its response");
    check(response.type == captureipc::MessageType::Error,
          "unwired source factory returns an explicit Error response");
    check(response.requestId == 2, "response correlates with the first post-handshake request");
    check(readUint32(response.payload) ==
              static_cast<std::uint32_t>(captureipc::WorkerErrorCode::BackendNotAvailable),
          "response identifies BackendNotAvailable");
    check(supervisor.shutdown(std::chrono::seconds(5), std::chrono::seconds(5), error),
          "supervisor performs graceful Shutdown and confirms process exit");
    check(supervisor.state() == captureipc::CaptureProcessSupervisorState::Stopped,
          "confirmed shutdown enters Stopped state");

    runFaultCase(argv[2], L"disconnect", std::chrono::seconds(2),
                 "supervisor rejects a request after the worker disconnects");
    runFaultCase(argv[2], L"delay", std::chrono::milliseconds(150),
                 "supervisor enforces the request deadline when worker response is delayed");
    runFaultCase(argv[2], L"wrong-id", std::chrono::seconds(2),
                 "supervisor rejects a response with an unrelated request ID");
    runFaultCase(argv[2], L"wrong-type", std::chrono::seconds(2),
                 "supervisor rejects a response type that does not match Open");
    runFaultCase(argv[2], L"bad-magic", std::chrono::seconds(2),
                 "supervisor rejects a response with malformed wire magic");
    runFaultCase(argv[2], L"bad-version", std::chrono::seconds(2),
                 "supervisor rejects an unsupported wire protocol version");
    runFaultCase(argv[2], L"invalid-type", std::chrono::seconds(2),
                 "supervisor rejects an unknown wire message type");
    runFaultCase(argv[2], L"partial-header", std::chrono::seconds(2),
                 "supervisor rejects a peer that closes during a wire header");
    runFaultCase(argv[2], L"partial-payload", std::chrono::seconds(2),
                 "supervisor rejects a peer that closes during a message payload");
    runFaultCase(argv[2], L"partial-frame", std::chrono::seconds(2),
                 "supervisor rejects a frame whose pixel payload is truncated",
                 captureipc::MessageType::Read);
    std::cout << "All CaptureProcessSupervisor tests passed, including malformed wire, partial-frame, and worker-failure cases.\n";
    return EXIT_SUCCESS;
}
#endif // _WIN32

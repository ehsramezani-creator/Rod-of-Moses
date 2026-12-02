#include "CaptureProcessSupervisor.h"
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
}
int wmain(int argc, wchar_t** argv)
{
    if (argc != 2) return 2;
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
    std::cout << "All CaptureProcessSupervisor tests passed.\n";
    return EXIT_SUCCESS;
}
#endif // _WIN32

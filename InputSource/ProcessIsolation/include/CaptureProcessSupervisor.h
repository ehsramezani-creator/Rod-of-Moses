#pragma once
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "CaptureWorkerProtocol.h"
#include <Windows.h>
#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>
namespace captureipc
{
enum class CaptureProcessSupervisorState { NotStarted, Starting, Running, Failed, Unreaped, Stopped };
// Synchronous single-owner API: call serially from one dedicated non-GUI thread.
// The Qt/application async controller is a separate integration layer.
class CaptureProcessSupervisor final
{
public:
    CaptureProcessSupervisor();
    ~CaptureProcessSupervisor();
    CaptureProcessSupervisor(const CaptureProcessSupervisor&) = delete;
    CaptureProcessSupervisor& operator=(const CaptureProcessSupervisor&) = delete;
    CaptureProcessSupervisor(CaptureProcessSupervisor&&) = delete;
    CaptureProcessSupervisor& operator=(CaptureProcessSupervisor&&) = delete;
    bool start(const std::wstring& workerExecutablePath, const std::wstring& workingDirectory,
               std::size_t maximumPayloadBytes,
               std::chrono::milliseconds startupTimeout,
               std::chrono::milliseconds terminationTimeout, std::string& error,
               bool diagnosticsEnabled = false);
    bool request(MessageType type, std::vector<std::byte> payload,
                 std::chrono::milliseconds requestTimeout,
                 std::chrono::milliseconds terminationTimeout,
                 WireMessage& response, std::string& error);
    bool shutdown(std::chrono::milliseconds gracefulTimeout,
                  std::chrono::milliseconds terminationTimeout, std::string& error,
                  WireMessage* finalResponse = nullptr);
    CaptureProcessSupervisorState state() const noexcept;
    DWORD workerProcessId() const noexcept;
    std::optional<DiagnosticSnapshot> diagnosticsSnapshot(std::uint64_t afterCursor = 0) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace captureipc
#endif // _WIN32

#pragma once

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <chrono>
#include <string>
#include <vector>

namespace captureipc
{
enum class WorkerProcessState
{
    NotStarted,
    Running,
    Unreaped,
    Reaped,
    Failed
};

class WindowsWorkerProcess final
{
public:
    WindowsWorkerProcess() = default;
    ~WindowsWorkerProcess();

    WindowsWorkerProcess(const WindowsWorkerProcess&) = delete;
    WindowsWorkerProcess& operator=(const WindowsWorkerProcess&) = delete;
    WindowsWorkerProcess(WindowsWorkerProcess&&) = delete;
    WindowsWorkerProcess& operator=(WindowsWorkerProcess&&) = delete;

    bool launch(
        const std::wstring& executablePath,
        const std::vector<std::wstring>& arguments,
        const std::wstring& workingDirectory,
        std::string& error);

    bool waitForExit(
        std::chrono::milliseconds timeout,
        DWORD* exitCode,
        std::string& error);

    bool terminateAndWait(
        std::chrono::milliseconds timeout,
        DWORD terminationExitCode,
        std::string& error) noexcept;

    bool isRunning() const noexcept;
    WorkerProcessState state() const noexcept { return state_; }
    DWORD processId() const noexcept { return processId_; }

private:
    static std::wstring quoteArgument(const std::wstring& argument);
    static DWORD timeoutToMilliseconds(std::chrono::milliseconds timeout) noexcept;
    void closeAfterConfirmedExit() noexcept;

    HANDLE job_ = nullptr;
    HANDLE process_ = nullptr;
    HANDLE primaryThread_ = nullptr;
    DWORD processId_ = 0;
    WorkerProcessState state_ = WorkerProcessState::NotStarted;
};
} // namespace captureipc

#endif // _WIN32

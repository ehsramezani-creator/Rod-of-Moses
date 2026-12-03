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
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
struct WindowsWorkerProcessTestHooks final
{
    BOOL (WINAPI* terminateJobObject)(HANDLE job, UINT exitCode, void* context) = nullptr;
    BOOL (WINAPI* terminateProcess)(HANDLE process, UINT exitCode, void* context) = nullptr;
    DWORD (WINAPI* waitForSingleObject)(HANDLE handle, DWORD timeout, void* context) = nullptr;
    BOOL (WINAPI* getExitCodeProcess)(HANDLE process, LPDWORD exitCode, void* context) = nullptr;
    void* context = nullptr;
};
#endif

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
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
    explicit WindowsWorkerProcess(const WindowsWorkerProcessTestHooks* testHooks) noexcept
        : testHooks_(testHooks) {}
#endif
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
        std::string& error);

    bool isRunning() const noexcept;
    WorkerProcessState state() const noexcept { return state_; }
    DWORD processId() const noexcept { return processId_; }

private:
    static std::wstring quoteArgument(const std::wstring& argument);
    static DWORD timeoutToMilliseconds(std::chrono::milliseconds timeout) noexcept;
    DWORD waitForSingleObject(HANDLE handle, DWORD timeout) const noexcept;
    BOOL terminateJobObject(HANDLE job, UINT exitCode) const noexcept;
    BOOL terminateProcess(HANDLE process, UINT exitCode) const noexcept;
    BOOL getExitCodeProcess(HANDLE process, LPDWORD exitCode) const noexcept;
    void closeAfterConfirmedExit() noexcept;

    HANDLE job_ = nullptr;
    HANDLE process_ = nullptr;
    HANDLE primaryThread_ = nullptr;
    DWORD processId_ = 0;
    WorkerProcessState state_ = WorkerProcessState::NotStarted;
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
    const WindowsWorkerProcessTestHooks* testHooks_ = nullptr;
#endif
};
} // namespace captureipc

#endif // _WIN32

#include "WindowsWorkerProcess.h"

#ifdef _WIN32

#include <cstdint>
#include <filesystem>
#include <system_error>
#include <utility>

namespace captureipc
{
namespace
{
std::string windowsError(const char* operation, DWORD code)
{
    return std::string(operation) + " failed: " +
        std::system_category().message(static_cast<int>(code));
}
}

WindowsWorkerProcess::~WindowsWorkerProcess()
{
    if (primaryThread_)
    {
        CloseHandle(primaryThread_);
        primaryThread_ = nullptr;
    }

    // Normal lifecycle must explicitly terminate and confirm exit before
    // destroying this object. During final application teardown, closing the
    // Job Object is the fail-safe that requests termination of any remaining
    // child; no shared-memory transport is owned by this process wrapper.
    if (process_ && waitForSingleObject(process_, 0) == WAIT_TIMEOUT)
    {
        if (job_)
            static_cast<void>(terminateJobObject(job_, ERROR_PROCESS_ABORTED));
        // Also cover the startup-failure case where Job Object assignment
        // itself failed and the suspended process is not a job member.
        static_cast<void>(terminateProcess(process_, ERROR_PROCESS_ABORTED));
    }
    if (job_)
    {
        CloseHandle(job_);
        job_ = nullptr;
    }
    if (process_)
    {
        CloseHandle(process_);
        process_ = nullptr;
    }
}

DWORD WindowsWorkerProcess::waitForSingleObject(HANDLE handle, DWORD timeout) const noexcept
{
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
    if (testHooks_ && testHooks_->waitForSingleObject)
        return testHooks_->waitForSingleObject(handle, timeout, testHooks_->context);
#endif
    return ::WaitForSingleObject(handle, timeout);
}

BOOL WindowsWorkerProcess::terminateJobObject(HANDLE job, UINT exitCode) const noexcept
{
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
    if (testHooks_ && testHooks_->terminateJobObject)
        return testHooks_->terminateJobObject(job, exitCode, testHooks_->context);
#endif
    return ::TerminateJobObject(job, exitCode);
}

BOOL WindowsWorkerProcess::terminateProcess(HANDLE process, UINT exitCode) const noexcept
{
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
    if (testHooks_ && testHooks_->terminateProcess)
        return testHooks_->terminateProcess(process, exitCode, testHooks_->context);
#endif
    return ::TerminateProcess(process, exitCode);
}

BOOL WindowsWorkerProcess::getExitCodeProcess(HANDLE process, LPDWORD exitCode) const noexcept
{
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
    if (testHooks_ && testHooks_->getExitCodeProcess)
        return testHooks_->getExitCodeProcess(process, exitCode, testHooks_->context);
#endif
    return ::GetExitCodeProcess(process, exitCode);
}

std::wstring WindowsWorkerProcess::quoteArgument(const std::wstring& argument)
{
    std::wstring result;
    result.push_back(L'"');
    std::size_t backslashes = 0;
    for (const wchar_t character : argument)
    {
        if (character == L'\\')
        {
            ++backslashes;
            continue;
        }
        if (character == L'"')
        {
            result.append(backslashes * 2U + 1U, L'\\');
            result.push_back(L'"');
            backslashes = 0;
            continue;
        }
        result.append(backslashes, L'\\');
        backslashes = 0;
        result.push_back(character);
    }
    result.append(backslashes * 2U, L'\\');
    result.push_back(L'"');
    return result;
}

DWORD WindowsWorkerProcess::timeoutToMilliseconds(
    std::chrono::milliseconds timeout) noexcept
{
    if (timeout.count() < 0)
        return 0;
    constexpr auto maxFinite = static_cast<std::int64_t>(INFINITE) - 1;
    if (timeout.count() > maxFinite)
        return INFINITE - 1;
    return static_cast<DWORD>(timeout.count());
}

bool WindowsWorkerProcess::launch(
    const std::wstring& executablePath,
    const std::vector<std::wstring>& arguments,
    const std::wstring& workingDirectory,
    std::string& error)
{
    error.clear();
    if (state_ != WorkerProcessState::NotStarted || executablePath.empty() ||
        !std::filesystem::path(executablePath).is_absolute())
    {
        error = "Worker process requires one launch with an absolute executable path.";
        return false;
    }

    try
    {
        job_ = CreateJobObjectW(nullptr, nullptr);
        if (!job_)
        {
            error = windowsError("CreateJobObjectW", GetLastError());
            state_ = WorkerProcessState::Failed;
            return false;
        }

        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(
                job_, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        {
            error = windowsError("SetInformationJobObject", GetLastError());
            CloseHandle(job_);
            job_ = nullptr;
            state_ = WorkerProcessState::Failed;
            return false;
        }

        std::wstring commandLine = quoteArgument(executablePath);
        for (const auto& argument : arguments)
        {
            commandLine.push_back(L' ');
            commandLine += quoteArgument(argument);
        }
        std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
        mutableCommand.push_back(L'\0');

        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION processInfo{};
        const DWORD creationFlags = CREATE_SUSPENDED | CREATE_NO_WINDOW;
        if (!CreateProcessW(
                executablePath.c_str(),
                mutableCommand.data(),
                nullptr,
                nullptr,
                FALSE,
                creationFlags,
                nullptr,
                workingDirectory.empty() ? nullptr : workingDirectory.c_str(),
                &startup,
                &processInfo))
        {
            error = windowsError("CreateProcessW", GetLastError());
            CloseHandle(job_);
            job_ = nullptr;
            state_ = WorkerProcessState::Failed;
            return false;
        }

        process_ = processInfo.hProcess;
        primaryThread_ = processInfo.hThread;
        processId_ = processInfo.dwProcessId;
        if (!AssignProcessToJobObject(job_, process_))
        {
            const DWORD failure = GetLastError();
            static_cast<void>(terminateProcess(process_, ERROR_PROCESS_ABORTED));
            const DWORD waitResult = waitForSingleObject(process_, INFINITE);
            error = windowsError("AssignProcessToJobObject", failure);
            if (waitResult == WAIT_OBJECT_0)
            {
                closeAfterConfirmedExit();
                state_ = WorkerProcessState::Failed;
            }
            else
            {
                state_ = WorkerProcessState::Unreaped;
                if (error.empty())
                    error = windowsError("WaitForSingleObject", GetLastError());
            }
            return false;
        }

        // The child remains suspended until Job Object containment is active.
        const DWORD resumeResult = ResumeThread(primaryThread_);
        if (resumeResult == static_cast<DWORD>(-1))
        {
            const DWORD failure = GetLastError();
            static_cast<void>(terminateJobObject(job_, ERROR_PROCESS_ABORTED));
            const DWORD waitResult = waitForSingleObject(process_, INFINITE);
            error = windowsError("ResumeThread", failure);
            if (waitResult == WAIT_OBJECT_0)
            {
                closeAfterConfirmedExit();
                state_ = WorkerProcessState::Failed;
            }
            else
            {
                state_ = WorkerProcessState::Unreaped;
                if (error.empty())
                    error = windowsError("WaitForSingleObject", GetLastError());
            }
            return false;
        }

        CloseHandle(primaryThread_);
        primaryThread_ = nullptr;
        state_ = WorkerProcessState::Running;
        return true;
    }
    catch (...)
    {
        error = "Unexpected exception while launching worker process.";
        if (process_)
        {
            static_cast<void>(terminateProcess(process_, ERROR_PROCESS_ABORTED));
            if (job_)
                static_cast<void>(terminateJobObject(job_, ERROR_PROCESS_ABORTED));
            if (waitForSingleObject(process_, INFINITE) == WAIT_OBJECT_0)
            {
                closeAfterConfirmedExit();
                state_ = WorkerProcessState::Failed;
            }
            else
            {
                state_ = WorkerProcessState::Unreaped;
            }
        }
        else if (job_)
        {
            CloseHandle(job_);
            job_ = nullptr;
            state_ = WorkerProcessState::Failed;
        }
        return false;
    }
}

bool WindowsWorkerProcess::waitForExit(
    std::chrono::milliseconds timeout,
    DWORD* exitCode,
    std::string& error)
{
    error.clear();
    if (state_ == WorkerProcessState::Reaped)
        return true;
    if (!process_ || (state_ != WorkerProcessState::Running &&
                      state_ != WorkerProcessState::Unreaped))
    {
        error = "Worker process is not in a waitable state.";
        return state_ == WorkerProcessState::Reaped;
    }

    const DWORD waitResult = waitForSingleObject(process_, timeoutToMilliseconds(timeout));
    if (waitResult == WAIT_TIMEOUT)
    {
        error = "Worker process did not exit before the supervisor deadline.";
        return false;
    }
    if (waitResult != WAIT_OBJECT_0)
    {
        error = windowsError("WaitForSingleObject", GetLastError());
        state_ = WorkerProcessState::Unreaped;
        return false;
    }

    DWORD observedExitCode = 0;
    if (!getExitCodeProcess(process_, &observedExitCode))
    {
        error = windowsError("GetExitCodeProcess", GetLastError());
        state_ = WorkerProcessState::Unreaped;
        return false;
    }
    if (exitCode)
        *exitCode = observedExitCode;
    closeAfterConfirmedExit();
    state_ = WorkerProcessState::Reaped;
    return true;
}

bool WindowsWorkerProcess::terminateAndWait(
    std::chrono::milliseconds timeout,
    DWORD terminationExitCode,
    std::string& error)
{
    error.clear();
    if (state_ == WorkerProcessState::Reaped)
        return true;
    if (!process_ || !job_ ||
        (state_ != WorkerProcessState::Running && state_ != WorkerProcessState::Unreaped))
    {
        error = "Worker process is not active.";
        return state_ == WorkerProcessState::Reaped;
    }

    if (waitForSingleObject(process_, 0) == WAIT_TIMEOUT)
    {
        const BOOL jobTerminationRequested =
            terminateJobObject(job_, terminationExitCode);
        const DWORD jobFailure = jobTerminationRequested ? ERROR_SUCCESS : GetLastError();

        // TerminateProcess also covers a process whose Job Object assignment
        // failed during startup; an already-exiting process may report ACCESS_DENIED.
        const BOOL processTerminationRequested =
            terminateProcess(process_, terminationExitCode);
        const DWORD processFailure =
            processTerminationRequested ? ERROR_SUCCESS : GetLastError();

        if (!jobTerminationRequested && !processTerminationRequested &&
            processFailure != ERROR_ACCESS_DENIED)
        {
            const DWORD failure = jobFailure != ERROR_SUCCESS ? jobFailure : processFailure;
            error = windowsError("TerminateJobObject/TerminateProcess", failure);
            state_ = WorkerProcessState::Unreaped;
            return false;
        }
    }

    if (!waitForExit(timeout, nullptr, error))
    {
        state_ = WorkerProcessState::Unreaped;
        return false;
    }
    return true;
}

bool WindowsWorkerProcess::isRunning() const noexcept
{
    if (!process_ || (state_ != WorkerProcessState::Running &&
                      state_ != WorkerProcessState::Unreaped))
        return false;
    return waitForSingleObject(process_, 0) == WAIT_TIMEOUT;
}

void WindowsWorkerProcess::closeAfterConfirmedExit() noexcept
{
    if (primaryThread_)
    {
        CloseHandle(primaryThread_);
        primaryThread_ = nullptr;
    }
    if (process_)
    {
        CloseHandle(process_);
        process_ = nullptr;
    }
    if (job_)
    {
        CloseHandle(job_);
        job_ = nullptr;
    }
}

} // namespace captureipc

#endif // _WIN32

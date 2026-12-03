#pragma once

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include "CaptureWorkerProtocol.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace captureipc
{
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
struct WindowsNamedPipeTestHooks final
{
    DWORD (WINAPI* waitForSingleObject)(HANDLE handle, DWORD timeout, void* context) = nullptr;
    void* context = nullptr;
};
#endif

class WindowsNamedPipe final
{
public:
    WindowsNamedPipe();
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
    explicit WindowsNamedPipe(const WindowsNamedPipeTestHooks* testHooks) noexcept;
#endif
    ~WindowsNamedPipe();

    WindowsNamedPipe(const WindowsNamedPipe&) = delete;
    WindowsNamedPipe& operator=(const WindowsNamedPipe&) = delete;
    WindowsNamedPipe(WindowsNamedPipe&&) = delete;
    WindowsNamedPipe& operator=(WindowsNamedPipe&&) = delete;

    static bool makeUniquePipeName(std::wstring& name, std::string& error);
    static bool makeSessionNonce(SessionNonce& nonce, std::string& error);

    bool createServer(const std::wstring& name, std::string& error);
    bool connectClient(const std::wstring& name, std::string& error);
    bool accept(std::chrono::milliseconds timeout, std::string& error);

    bool send(const WireMessage& message, std::size_t maximumPayloadBytes,
              std::chrono::milliseconds timeout, std::string& error);
    bool receive(WireMessage& message, std::size_t maximumPayloadBytes,
                 std::chrono::milliseconds timeout, std::string& error);

    bool connected() const noexcept { return connected_ && !faulted_; }
    bool hasUnconfirmedIo() const noexcept { return pending_ || unconfirmedIo_; }
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
    // Close an idle local endpoint to inject transport loss without ending the child.
    bool closeIdleEndpointForTest() noexcept;
#endif

    // The owner must first confirm worker-process exit before closing a pipe
    // whose pending I/O could still reference worker-owned state.
    void closeAfterPeerExit() noexcept;

private:
    bool readExact(std::byte* destination, std::size_t size,
                   std::chrono::milliseconds timeout, std::string& error);
    bool writeExact(const std::byte* source, std::size_t size,
                    std::chrono::milliseconds timeout, std::string& error);
    bool waitPending(std::chrono::milliseconds timeout, DWORD& transferred,
                     std::string& error);
    struct PendingIoStorage;
    bool beginPending(std::string& error);
    void resetPending() noexcept;
    static DWORD timeoutToMilliseconds(std::chrono::milliseconds timeout) noexcept;
    DWORD waitForSingleObject(HANDLE handle, DWORD timeout) noexcept;

    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    std::unique_ptr<PendingIoStorage> pendingStorage_;
    bool pending_ = false;
    bool unconfirmedIo_ = false;
    bool connected_ = false;
    bool server_ = false;
    bool faulted_ = false;
    std::vector<std::byte> ioBuffer_;
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
    const WindowsNamedPipeTestHooks* testHooks_ = nullptr;
#endif
};
} // namespace captureipc

#endif // _WIN32

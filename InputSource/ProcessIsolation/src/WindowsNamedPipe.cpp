#include "WindowsNamedPipe.h"

#ifdef _WIN32

#include <sddl.h>
#include <objbase.h>
#include <system_error>
#include <algorithm>
#include <limits>
#include <iterator>
#include <cstring>

namespace captureipc
{
struct WindowsNamedPipe::PendingIoStorage final
{
    HANDLE pipe = INVALID_HANDLE_VALUE;
    HANDLE event = nullptr;
    OVERLAPPED overlapped{};
    std::vector<std::byte> ioBuffer;
};

namespace
{
std::string windowsError(const char* operation, DWORD code)
{
    return std::string(operation) + " failed: " +
        std::system_category().message(static_cast<int>(code));
}

bool currentUserSecurityAttributes(SECURITY_ATTRIBUTES& attributes,
                                   PSECURITY_DESCRIPTOR& descriptor,
                                   std::string& error)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        error = windowsError("OpenProcessToken", GetLastError());
        return false;
    }

    DWORD required = 0;
    static_cast<void>(GetTokenInformation(token, TokenUser, nullptr, 0, &required));
    if (required == 0)
    {
        error = windowsError("GetTokenInformation(size)", GetLastError());
        CloseHandle(token);
        return false;
    }

    std::vector<std::byte> tokenData(required);
    if (!GetTokenInformation(token, TokenUser, tokenData.data(), required, &required))
    {
        error = windowsError("GetTokenInformation", GetLastError());
        CloseHandle(token);
        return false;
    }
    CloseHandle(token);

    const auto* user = reinterpret_cast<const TOKEN_USER*>(tokenData.data());
    LPWSTR sidText = nullptr;
    if (!ConvertSidToStringSidW(user->User.Sid, &sidText))
    {
        error = windowsError("ConvertSidToStringSidW", GetLastError());
        return false;
    }

    const std::wstring sddl = std::wstring(L"D:P(A;;GA;;;") + sidText + L")";
    LocalFree(sidText);
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr))
    {
        error = windowsError("ConvertStringSecurityDescriptorToSecurityDescriptorW",
                             GetLastError());
        return false;
    }

    attributes = {};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    attributes.bInheritHandle = FALSE;
    return true;
}

std::uint64_t readLittleEndian64(const std::byte* bytes) noexcept
{
    std::uint64_t value = 0;
    for (unsigned int index = 0; index < 8; ++index)
        value |= static_cast<std::uint64_t>(std::to_integer<unsigned char>(bytes[index]))
                 << (index * 8U);
    return value;
}
}

WindowsNamedPipe::WindowsNamedPipe() = default;
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
WindowsNamedPipe::WindowsNamedPipe(const WindowsNamedPipeTestHooks* testHooks) noexcept
    : testHooks_(testHooks) {}
#endif

WindowsNamedPipe::~WindowsNamedPipe()
{
    closeAfterPeerExit();
    if (pending_ && pendingStorage_)
    {
        // The OS may still reference this OVERLAPPED and buffer. Leak the
        // stable heap allocation and its pipe/event handles if completion
        // cannot be confirmed; freeing it would create a kernel use-after-free.
        pendingStorage_->pipe = pipe_;
        pipe_ = INVALID_HANDLE_VALUE;
        static_cast<void>(pendingStorage_.release());
    }
}

DWORD WindowsNamedPipe::waitForSingleObject(HANDLE handle, DWORD timeout) noexcept
{
#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
    if (testHooks_ && testHooks_->waitForSingleObject)
        return testHooks_->waitForSingleObject(handle, timeout, testHooks_->context);
#endif
    return ::WaitForSingleObject(handle, timeout);
}

#ifdef CAPTUREIPC_ENABLE_TEST_HOOKS
bool WindowsNamedPipe::closeIdleEndpointForTest() noexcept
{
    if (pending_ || pipe_ == INVALID_HANDLE_VALUE)
        return false;
    if (!CloseHandle(pipe_))
        return false;
    pipe_ = INVALID_HANDLE_VALUE;
    connected_ = false;
    server_ = false;
    faulted_ = true;
    return true;
}
#endif

bool WindowsNamedPipe::makeUniquePipeName(std::wstring& name, std::string& error)
{
    error.clear();
    GUID identifier{};
    const HRESULT result = CoCreateGuid(&identifier);
    if (FAILED(result))
    {
        error = "CoCreateGuid failed while creating a unique pipe name.";
        return false;
    }

    wchar_t text[40]{};
    if (StringFromGUID2(identifier, text, static_cast<int>(std::size(text))) == 0)
    {
        error = "StringFromGUID2 failed while creating a unique pipe name.";
        return false;
    }
    name = L"\\\\.\\pipe\\RodOfMoses.Capture." + std::wstring(text);
    return true;
}

bool WindowsNamedPipe::makeSessionNonce(SessionNonce& nonce, std::string& error)
{
    error.clear();
    GUID identifier{};
    const HRESULT result = CoCreateGuid(&identifier);
    if (FAILED(result))
    {
        error = "CoCreateGuid failed while creating a session nonce.";
        return false;
    }
    std::memcpy(nonce.data(), &identifier, nonce.size());
    if (isZeroNonce(nonce))
    {
        error = "Generated capture session nonce was unexpectedly zero.";
        return false;
    }
    return true;
}

bool WindowsNamedPipe::createServer(const std::wstring& name, std::string& error)
{
    error.clear();
    if (pipe_ != INVALID_HANDLE_VALUE || name.rfind(L"\\\\.\\pipe\\", 0) != 0)
    {
        error = "Named-pipe server requires an unused object and a local pipe name.";
        return false;
    }

    SECURITY_ATTRIBUTES attributes{};
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!currentUserSecurityAttributes(attributes, descriptor, error))
        return false;

    pipe_ = CreateNamedPipeW(
        name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, 64U * 1024U, 64U * 1024U, 0, &attributes);
    const DWORD failure = pipe_ == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    LocalFree(descriptor);
    if (pipe_ == INVALID_HANDLE_VALUE)
    {
        error = windowsError("CreateNamedPipeW", failure);
        return false;
    }

    server_ = true;
    return true;
}

bool WindowsNamedPipe::connectClient(const std::wstring& name, std::string& error)
{
    error.clear();
    if (pipe_ != INVALID_HANDLE_VALUE || name.rfind(L"\\\\.\\pipe\\", 0) != 0)
    {
        error = "Named-pipe client requires an unused object and a local pipe name.";
        return false;
    }

    pipe_ = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                        OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (pipe_ == INVALID_HANDLE_VALUE)
    {
        error = windowsError("CreateFileW(named pipe)", GetLastError());
        return false;
    }

    DWORD mode = PIPE_READMODE_BYTE;
    if (!SetNamedPipeHandleState(pipe_, &mode, nullptr, nullptr))
    {
        const DWORD failure = GetLastError();
        CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
        error = windowsError("SetNamedPipeHandleState", failure);
        return false;
    }

    connected_ = true;
    return true;
}

bool WindowsNamedPipe::beginPending(std::string& error)
{
    if (pending_ || faulted_ || pipe_ == INVALID_HANDLE_VALUE)
    {
        error = "Named-pipe operation is unavailable or another I/O operation is unconfirmed.";
        return false;
    }

    pendingStorage_ = std::make_unique<PendingIoStorage>();
    pendingStorage_->pipe = pipe_;
    pendingStorage_->event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!pendingStorage_->event)
    {
        const DWORD failure = GetLastError();
        pendingStorage_.reset();
        error = windowsError("CreateEventW", failure);
        return false;
    }

    pendingStorage_->overlapped = {};
    pendingStorage_->overlapped.hEvent = pendingStorage_->event;
    pendingStorage_->ioBuffer = std::move(ioBuffer_);
    pending_ = true;
    unconfirmedIo_ = false;
    return true;
}

void WindowsNamedPipe::resetPending() noexcept
{
    if (pendingStorage_)
    {
        if (pendingStorage_->event)
            CloseHandle(pendingStorage_->event);
        pendingStorage_->event = nullptr;
        pendingStorage_->overlapped = {};
        ioBuffer_ = std::move(pendingStorage_->ioBuffer);
        pendingStorage_.reset();
    }
    pending_ = false;
    unconfirmedIo_ = false;
}

DWORD WindowsNamedPipe::timeoutToMilliseconds(std::chrono::milliseconds timeout) noexcept
{
    if (timeout.count() < 0)
        return 0;
    constexpr auto maximum = static_cast<std::int64_t>(INFINITE) - 1;
    return timeout.count() > maximum ? INFINITE - 1 : static_cast<DWORD>(timeout.count());
}

bool WindowsNamedPipe::waitPending(std::chrono::milliseconds timeout,
                                   DWORD& transferred, std::string& error)
{
    transferred = 0;
    const DWORD wait = waitForSingleObject(pendingStorage_->event, timeoutToMilliseconds(timeout));
    if (wait == WAIT_OBJECT_0)
    {
        const BOOL completed = GetOverlappedResult(pipe_, &pendingStorage_->overlapped, &transferred, FALSE);
        const DWORD failure = completed ? ERROR_SUCCESS : GetLastError();
        resetPending();
        if (!completed)
        {
            error = windowsError("GetOverlappedResult", failure);
            return false;
        }
        return true;
    }
    if (wait == WAIT_FAILED)
    {
        error = windowsError("WaitForSingleObject", GetLastError());
        return false;
    }

    if (!CancelIoEx(pipe_, &pendingStorage_->overlapped))
    {
        const DWORD failure = GetLastError();
        if (failure != ERROR_NOT_FOUND)
        {
            error = windowsError("CancelIoEx", failure);
            return false;
        }
    }

    // Keep OVERLAPPED, event, and its backing buffer alive unless cancellation
    // completion is actually observed. A failed confirmation poisons this
    // endpoint until the peer has exited and closeAfterPeerExit is called.
    const DWORD cancellationWait = waitForSingleObject(pendingStorage_->event, 0);
    if (cancellationWait == WAIT_OBJECT_0)
    {
        const BOOL completed = GetOverlappedResult(pipe_, &pendingStorage_->overlapped, &transferred, FALSE);
        const DWORD failure = completed ? ERROR_SUCCESS : GetLastError();
        resetPending();
        if (completed)
        {
            error = "Named-pipe operation completed at its deadline.";
            return false;
        }
        if (failure == ERROR_OPERATION_ABORTED)
        {
            error = "Named-pipe operation timed out and cancellation was confirmed.";
            return false;
        }
        error = windowsError("GetOverlappedResult(after cancellation)", failure);
        return false;
    }

    error = cancellationWait == WAIT_FAILED
        ? windowsError("WaitForSingleObject(cancellation)", GetLastError())
        : "Named-pipe I/O timed out; cancellation is not confirmed and operation storage is retained.";
    return false;
}

bool WindowsNamedPipe::accept(std::chrono::milliseconds timeout, std::string& error)
{
    error.clear();
    if (!server_ || connected_ || pipe_ == INVALID_HANDLE_VALUE ||
        !beginPending(error))
        return false;

    const BOOL result = ConnectNamedPipe(pipe_, &pendingStorage_->overlapped);
    if (result)
    {
        resetPending();
        connected_ = true;
        return true;
    }

    const DWORD failure = GetLastError();
    if (failure == ERROR_PIPE_CONNECTED)
    {
        resetPending();
        connected_ = true;
        return true;
    }
    if (failure != ERROR_IO_PENDING)
    {
        resetPending();
        error = windowsError("ConnectNamedPipe", failure);
        faulted_ = true;
        return false;
    }

    DWORD transferred = 0;
    if (!waitPending(timeout, transferred, error))
    {
        faulted_ = true;
        return false;
    }
    connected_ = true;
    return true;
}

bool WindowsNamedPipe::readExact(std::byte* destination, std::size_t size,
                                 std::chrono::milliseconds timeout, std::string& error)
{
    const auto boundedTimeout = std::chrono::milliseconds(timeoutToMilliseconds(timeout));
    const auto deadline = std::chrono::steady_clock::now() + boundedTimeout;
    std::size_t offset = 0;
    while (offset < size)
    {
        if (!beginPending(error))
            return false;
        const DWORD request = static_cast<DWORD>(std::min<std::size_t>(
            size - offset, static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
        DWORD transferred = 0;
        const BOOL result = ReadFile(pipe_, destination + offset, request, &transferred, &pendingStorage_->overlapped);
        if (!result)
        {
            const DWORD failure = GetLastError();
            if (failure != ERROR_IO_PENDING)
            {
                resetPending();
                error = windowsError("ReadFile(named pipe)", failure);
                faulted_ = true;
                return false;
            }
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now());
            if (!waitPending(std::max(remaining, std::chrono::milliseconds::zero()),
                             transferred, error))
            {
                faulted_ = true;
                return false;
            }
        }
        else
        {
            resetPending();
        }
        if (transferred == 0)
        {
            error = "Named-pipe peer closed the connection during a read.";
            faulted_ = true;
            return false;
        }
        offset += transferred;
    }
    return true;
}

bool WindowsNamedPipe::writeExact(const std::byte* source, std::size_t size,
                                  std::chrono::milliseconds timeout, std::string& error)
{
    const auto boundedTimeout = std::chrono::milliseconds(timeoutToMilliseconds(timeout));
    const auto deadline = std::chrono::steady_clock::now() + boundedTimeout;
    std::size_t offset = 0;
    while (offset < size)
    {
        if (!beginPending(error))
            return false;
        const DWORD request = static_cast<DWORD>(std::min<std::size_t>(
            size - offset, static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
        DWORD transferred = 0;
        const BOOL result = WriteFile(pipe_, source + offset, request, &transferred, &pendingStorage_->overlapped);
        if (!result)
        {
            const DWORD failure = GetLastError();
            if (failure != ERROR_IO_PENDING)
            {
                resetPending();
                error = windowsError("WriteFile(named pipe)", failure);
                faulted_ = true;
                return false;
            }
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now());
            if (!waitPending(std::max(remaining, std::chrono::milliseconds::zero()),
                             transferred, error))
            {
                faulted_ = true;
                return false;
            }
        }
        else
        {
            resetPending();
        }
        if (transferred == 0)
        {
            error = "Named-pipe write completed without transferring bytes.";
            faulted_ = true;
            return false;
        }
        offset += transferred;
    }
    return true;
}

bool WindowsNamedPipe::send(const WireMessage& message, std::size_t maximumPayloadBytes,
                            std::chrono::milliseconds timeout, std::string& error)
{
    error.clear();
    if (!connected() || pending_)
    {
        error = "Named-pipe send requires a connected endpoint with no pending I/O.";
        return false;
    }

    std::vector<std::byte> encoded;
    const auto protocolError = encodeMessage(message, maximumPayloadBytes, encoded);
    if (protocolError != ProtocolError::None)
    {
        error = "Capture IPC message failed protocol validation before transmission.";
        return false;
    }
    ioBuffer_ = std::move(encoded);
    const bool result = writeExact(ioBuffer_.data(), ioBuffer_.size(), timeout, error);
    if (!pending_)
        ioBuffer_.clear();
    return result;
}

bool WindowsNamedPipe::receive(WireMessage& message, std::size_t maximumPayloadBytes,
                               std::chrono::milliseconds timeout, std::string& error)
{
    error.clear();
    message = {};
    if (!connected() || pending_ ||
        maximumPayloadBytes > std::numeric_limits<std::size_t>::max() - WireHeaderSize)
    {
        error = "Named-pipe receive requires a connected endpoint and a valid payload bound.";
        return false;
    }

    const auto boundedTimeout = std::chrono::milliseconds(timeoutToMilliseconds(timeout));
    const auto deadline = std::chrono::steady_clock::now() + boundedTimeout;
    const auto remainingTimeout = [&deadline]() {
        return std::max(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now()),
            std::chrono::milliseconds::zero());
    };

    ioBuffer_.assign(WireHeaderSize, std::byte{0});
    if (!readExact(ioBuffer_.data(), WireHeaderSize, remainingTimeout(), error))
    {
        if (!pending_)
            ioBuffer_.clear();
        return false;
    }

    const std::uint64_t payloadBytes = readLittleEndian64(ioBuffer_.data() + 36);
    if (payloadBytes > maximumPayloadBytes ||
        payloadBytes > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max() - WireHeaderSize))
    {
        ioBuffer_.clear();
        faulted_ = true;
        error = "Capture IPC payload length exceeds the configured receive bound.";
        return false;
    }

    const auto total = WireHeaderSize + static_cast<std::size_t>(payloadBytes);
    ioBuffer_.resize(total);
    if (payloadBytes != 0 &&
        !readExact(ioBuffer_.data() + WireHeaderSize, static_cast<std::size_t>(payloadBytes),
                   remainingTimeout(), error))
    {
        if (!pending_)
            ioBuffer_.clear();
        return false;
    }

    const auto protocolError = decodeMessage(ioBuffer_, maximumPayloadBytes, message);
    ioBuffer_.clear();
    if (protocolError != ProtocolError::None)
    {
        faulted_ = true;
        error = "Received capture IPC record failed protocol validation.";
        return false;
    }
    return true;
}

void WindowsNamedPipe::closeAfterPeerExit() noexcept
{
    if (pending_ && pendingStorage_)
    {
        // Process exit does not prove that the local overlapped operation has
        // completed. Retain every referenced object unless the event signals.
        static_cast<void>(CancelIoEx(pipe_, &pendingStorage_->overlapped));
        const DWORD wait = waitForSingleObject(pendingStorage_->event, INFINITE);
        if (wait != WAIT_OBJECT_0)
        {
            unconfirmedIo_ = true;
            faulted_ = true;
            return;
        }

        DWORD transferred = 0;
        static_cast<void>(GetOverlappedResult(
            pipe_, &pendingStorage_->overlapped, &transferred, FALSE));
        resetPending();
    }

    if (pipe_ != INVALID_HANDLE_VALUE)
    {
        CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
    }

    connected_ = false;
    server_ = false;
    faulted_ = false;
    unconfirmedIo_ = false;
    ioBuffer_.clear();
}
} // namespace captureipc

#endif // _WIN32

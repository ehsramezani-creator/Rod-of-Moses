#include "WindowsNamedPipe.h"
#ifdef _WIN32
#include <Windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr std::size_t MaximumPayloadBytes = 1024U * 1024U;
bool sendResponse(captureipc::WindowsNamedPipe& pipe, const captureipc::WireMessage& request,
                  std::uint64_t requestId, captureipc::MessageType responseType,
                  std::string& error)
{
    captureipc::WireMessage response;
    response.type = responseType;
    response.requestId = requestId;
    response.sessionNonce = request.sessionNonce;
    if (responseType == captureipc::MessageType::Error)
        response.payload = {std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}};
    return pipe.send(response, MaximumPayloadBytes, std::chrono::seconds(2), error);
}

bool readExact(HANDLE pipe, std::byte* destination, std::size_t size)
{
    std::size_t offset = 0;
    while (offset < size)
    {
        DWORD transferred = 0;
        const DWORD requested = static_cast<DWORD>(
            std::min<std::size_t>(size - offset, static_cast<std::size_t>(MAXDWORD)));
        if (!ReadFile(pipe, destination + offset, requested, &transferred, nullptr) ||
            transferred == 0)
            return false;
        offset += transferred;
    }
    return true;
}

bool writeExact(HANDLE pipe, const std::byte* source, std::size_t size)
{
    std::size_t offset = 0;
    while (offset < size)
    {
        DWORD transferred = 0;
        const DWORD requested = static_cast<DWORD>(
            std::min<std::size_t>(size - offset, static_cast<std::size_t>(MAXDWORD)));
        if (!WriteFile(pipe, source + offset, requested, &transferred, nullptr) ||
            transferred == 0)
            return false;
        offset += transferred;
    }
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

bool readMessage(HANDLE pipe, captureipc::WireMessage& message)
{
    std::array<std::byte, captureipc::WireHeaderSize> header{};
    if (!readExact(pipe, header.data(), header.size()))
        return false;

    const std::uint64_t payloadBytes = readLittleEndian64(header.data() + 36);
    if (payloadBytes > MaximumPayloadBytes)
        return false;

    std::vector<std::byte> wire(header.begin(), header.end());
    wire.resize(header.size() + static_cast<std::size_t>(payloadBytes));
    if (payloadBytes != 0 &&
        !readExact(pipe, wire.data() + header.size(), static_cast<std::size_t>(payloadBytes)))
        return false;
    return captureipc::decodeMessage(wire, MaximumPayloadBytes, message) ==
           captureipc::ProtocolError::None;
}

bool writeMessage(HANDLE pipe, const captureipc::WireMessage& message,
                  std::vector<std::byte>& wire)
{
    if (captureipc::encodeMessage(message, MaximumPayloadBytes, wire) !=
        captureipc::ProtocolError::None)
        return false;
    return writeExact(pipe, wire.data(), wire.size());
}

int runRawWireFault(const std::wstring& pipeName, const std::wstring& mode)
{
    HANDLE pipe = CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE)
        return 30;

    captureipc::WireMessage hello;
    std::uint16_t peerMajor = 0, peerMinor = 0;
    bool diagnosticsEnabled = false;
    bool diagnosticsEnabled = false;
    if (!readMessage(pipe, hello) || hello.type != captureipc::MessageType::Hello ||
        hello.requestId == 0 || captureipc::isZeroNonce(hello.sessionNonce) ||
        captureipc::decodeProtocolVersionPayload(hello.payload, peerMajor, peerMinor, diagnosticsEnabled) !=
            captureipc::ProtocolError::None ||
        peerMajor != captureipc::ProtocolMajor || peerMinor != captureipc::ProtocolMinor)
    {
        CloseHandle(pipe);
        return 31;
    }

    captureipc::WireMessage acknowledgement;
    acknowledgement.type = captureipc::MessageType::HelloAck;
    acknowledgement.requestId = hello.requestId;
    acknowledgement.sessionNonce = hello.sessionNonce;
    if (captureipc::encodeProtocolVersionPayload(acknowledgement.payload, diagnosticsEnabled) !=
        captureipc::ProtocolError::None)
    {
        CloseHandle(pipe);
        return 32;
    }
    std::vector<std::byte> wire;
    if (!writeMessage(pipe, acknowledgement, wire))
    {
        CloseHandle(pipe);
        return 32;
    }

    captureipc::WireMessage request;
    if (!readMessage(pipe, request) ||
        (request.type != captureipc::MessageType::Open &&
         request.type != captureipc::MessageType::Read))
    {
        CloseHandle(pipe);
        return 33;
    }

    captureipc::WireMessage response;
    response.type = mode == L"partial-frame" ? captureipc::MessageType::Frame
                                               : captureipc::MessageType::Error;
    response.requestId = request.requestId;
    response.sessionNonce = request.sessionNonce;
    if (response.type == captureipc::MessageType::Frame)
    {
        captureipc::FrameDescriptor descriptor;
        descriptor.width = 1;
        descriptor.height = 1;
        descriptor.rowStride = 3;
        descriptor.pixelFormat = captureipc::PixelFormat::Bgr24;
        descriptor.payloadBytes = 3;
        descriptor.capturedQpcTicks = 1;
        descriptor.qpcFrequency = 1;
        std::vector<std::byte> descriptorBytes;
        if (captureipc::encodeFrameDescriptor(descriptor, descriptorBytes) !=
            captureipc::ProtocolError::None)
        {
            CloseHandle(pipe);
            return 34;
        }
        response.payload = std::move(descriptorBytes);
        response.payload.push_back(std::byte{0x11});
        response.payload.push_back(std::byte{0x22});
        response.payload.push_back(std::byte{0x33});
    }
    else
    {
        response.payload = {std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}};
        if (mode == L"partial-payload")
            response.payload.resize(16, std::byte{0x5A});
    }

    if (captureipc::encodeMessage(response, MaximumPayloadBytes, wire) !=
        captureipc::ProtocolError::None)
    {
        CloseHandle(pipe);
        return 35;
    }

    std::size_t bytesToWrite = wire.size();
    if (mode == L"bad-magic")
        wire[0] = std::byte{0};
    else if (mode == L"bad-version")
        wire[4] = std::byte{2};
    else if (mode == L"invalid-type")
        wire[8] = std::byte{0xFF};
    else if (mode == L"partial-header")
        bytesToWrite = 13;
    else if (mode == L"partial-payload")
        bytesToWrite = captureipc::WireHeaderSize + 5;
    else if (mode == L"partial-frame")
        bytesToWrite = captureipc::WireHeaderSize + captureipc::FrameDescriptorWireSize + 1;

    const bool written = writeExact(pipe, wire.data(), bytesToWrite);
    CloseHandle(pipe);
    return written ? 0 : 36;
}
}

int wmain(int argc, wchar_t** argv)
{
    // Prevent Windows Error Reporting from displaying an interactive crash
    // dialog for the deliberate child-only unhandled exception test.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);

    if (argc != 3 || std::wstring(argv[1]) != L"--pipe") return 2;
    wchar_t modeBuffer[64]{};
    const DWORD modeLength = GetEnvironmentVariableW(
        L"CAPTURE_WORKER_FAULT_MODE", modeBuffer, static_cast<DWORD>(std::size(modeBuffer)));
    if (modeLength == 0 || modeLength >= std::size(modeBuffer)) return 3;
    const std::wstring mode(modeBuffer, modeLength);

    if (mode == L"bad-magic" || mode == L"bad-version" || mode == L"invalid-type" ||
        mode == L"partial-header" || mode == L"partial-payload" || mode == L"partial-frame")
        return runRawWireFault(argv[2], mode);

    captureipc::WindowsNamedPipe pipe;
    std::string error;
    if (!pipe.connectClient(argv[2], error)) return 10;
    captureipc::WireMessage hello;
    std::uint16_t peerMajor = 0, peerMinor = 0;
    if (!pipe.receive(hello, MaximumPayloadBytes, std::chrono::seconds(5), error) ||
        hello.type != captureipc::MessageType::Hello || hello.requestId == 0 ||
        captureipc::isZeroNonce(hello.sessionNonce) ||
        captureipc::decodeProtocolVersionPayload(hello.payload, peerMajor, peerMinor, diagnosticsEnabled) !=
            captureipc::ProtocolError::None ||
        peerMajor != captureipc::ProtocolMajor || peerMinor != captureipc::ProtocolMinor) return 11;
    captureipc::WireMessage ack;
    ack.type = captureipc::MessageType::HelloAck;
    ack.requestId = hello.requestId;
    ack.sessionNonce = hello.sessionNonce;
    if (captureipc::encodeProtocolVersionPayload(ack.payload, diagnosticsEnabled) != captureipc::ProtocolError::None ||
        !pipe.send(ack, MaximumPayloadBytes, std::chrono::seconds(5), error)) return 12;
    if (mode == L"disconnect") return 0;
    if (mode == L"pipe-loss")
    {
        // Drop the transport while deliberately keeping the child alive.
        // The parent must detect the broken pipe and terminate/reap this process.
        if (!pipe.closeIdleEndpointForTest())
            return 16;
        Sleep(5000);
        return 17;
    }
    captureipc::WireMessage request;
    if (!pipe.receive(request, MaximumPayloadBytes, std::chrono::seconds(5), error)) return 13;
    if (mode == L"unhandled-access-violation")
    {
        // Exercise the real child-process exception boundary. The parent test
        // must observe the abnormal exit and confirm process reaping; this
        // exception is intentionally confined to the disposable test child.
        RaiseException(EXCEPTION_ACCESS_VIOLATION, EXCEPTION_NONCONTINUABLE, 0, nullptr);
        return 19;
    }
    if (mode == L"abrupt-exit-after-request")
    {
        // Deterministic OS-level process death after the parent has an
        // outstanding request; this avoids an unhandled-exception dialog.
        const BOOL terminated = TerminateProcess(GetCurrentProcess(), 0xC001U);
        return terminated ? 0 : 18;
    }
    if (mode == L"delay")
    {
        Sleep(5000);
        return 0;
    }
    if (mode == L"wrong-id")
        return sendResponse(pipe, request, request.requestId + 1,
                            captureipc::MessageType::Error, error) ? 0 : 14;
    if (mode == L"wrong-type")
        return sendResponse(pipe, request, request.requestId,
                            captureipc::MessageType::Status, error) ? 0 : 15;
    return 4;
}
#endif // _WIN32

#include "WindowsNamedPipe.h"
#ifdef _WIN32
#include <Windows.h>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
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
}
int wmain(int argc, wchar_t** argv)
{
    if (argc != 3 || std::wstring(argv[1]) != L"--pipe") return 2;
    wchar_t modeBuffer[64]{};
    const DWORD modeLength = GetEnvironmentVariableW(
        L"CAPTURE_WORKER_FAULT_MODE", modeBuffer, static_cast<DWORD>(std::size(modeBuffer)));
    if (modeLength == 0 || modeLength >= std::size(modeBuffer)) return 3;
    const std::wstring mode(modeBuffer, modeLength);
    captureipc::WindowsNamedPipe pipe;
    std::string error;
    if (!pipe.connectClient(argv[2], error)) return 10;
    captureipc::WireMessage hello;
    if (!pipe.receive(hello, MaximumPayloadBytes, std::chrono::seconds(5), error) ||
        hello.type != captureipc::MessageType::Hello || hello.requestId == 0 ||
        captureipc::isZeroNonce(hello.sessionNonce)) return 11;
    captureipc::WireMessage ack;
    ack.type = captureipc::MessageType::HelloAck;
    ack.requestId = hello.requestId;
    ack.sessionNonce = hello.sessionNonce;
    if (!pipe.send(ack, MaximumPayloadBytes, std::chrono::seconds(5), error)) return 12;
    if (mode == L"disconnect") return 0;
    captureipc::WireMessage request;
    if (!pipe.receive(request, MaximumPayloadBytes, std::chrono::seconds(5), error)) return 13;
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

#include "WindowsNamedPipe.h"

#ifdef _WIN32

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <iostream>
#include <string>
#include <vector>

namespace
{
constexpr std::size_t MaximumControlPayloadBytes = 1024U * 1024U;
constexpr auto IoDeadline = std::chrono::seconds(10);
constexpr std::uint32_t BackendNotAvailableErrorCode = 1;
constexpr std::uint32_t SessionMismatchErrorCode = 3;

void appendUint32(std::vector<std::byte>& payload, std::uint32_t value)
{
    for (unsigned int index = 0; index < 4; ++index)
        payload.push_back(static_cast<std::byte>((value >> (index * 8U)) & 0xFFU));
}

bool sendError(captureipc::WindowsNamedPipe& pipe,
               const captureipc::WireMessage& request,
               std::uint32_t code,
               const char* message,
               std::string& error)
{
    captureipc::WireMessage response;
    response.type = captureipc::MessageType::Error;
    response.requestId = request.requestId;
    response.sessionNonce = request.sessionNonce;
    appendUint32(response.payload, code);
    for (const unsigned char character : std::string(message))
        response.payload.push_back(static_cast<std::byte>(character));

    return pipe.send(response, MaximumControlPayloadBytes, IoDeadline, error);
}

int runWorker(const std::wstring& pipeName)
{
    captureipc::WindowsNamedPipe pipe;
    std::string error;
    if (!pipe.connectClient(pipeName, error))
    {
        std::cerr << "InputSourceWorker: pipe connection failed: " << error << '\n';
        return 10;
    }

    captureipc::WireMessage hello;
    if (!pipe.receive(hello, MaximumControlPayloadBytes, IoDeadline, error))
    {
        std::cerr << "InputSourceWorker: handshake receive failed: " << error << '\n';
        return 11;
    }

    if (hello.type != captureipc::MessageType::Hello || !hello.payload.empty() ||
        hello.requestId == 0 || captureipc::isZeroNonce(hello.sessionNonce))
    {
        std::cerr << "InputSourceWorker: invalid Hello message.\n";
        return 12;
    }

    captureipc::WireMessage acknowledgement;
    acknowledgement.type = captureipc::MessageType::HelloAck;
    acknowledgement.requestId = hello.requestId;
    acknowledgement.sessionNonce = hello.sessionNonce;
    if (!pipe.send(acknowledgement, MaximumControlPayloadBytes, IoDeadline, error))
    {
        std::cerr << "InputSourceWorker: handshake response failed: " << error << '\n';
        return 13;
    }

    for (;;)
    {
        captureipc::WireMessage request;
        if (!pipe.receive(request, MaximumControlPayloadBytes, IoDeadline, error))
        {
            std::cerr << "InputSourceWorker: control receive failed: " << error << '\n';
            return 14;
        }

        if (request.sessionNonce != hello.sessionNonce)
        {
            if (!sendError(pipe, request, SessionMismatchErrorCode,
                           "Request belongs to a different worker session.", error))
            {
                std::cerr << "InputSourceWorker: session error response failed: " << error << '\n';
                return 15;
            }
            return 16;
        }

        if (request.type == captureipc::MessageType::Shutdown)
        {
            if (!request.payload.empty())
            {
                std::cerr << "InputSourceWorker: Shutdown payload must be empty.\n";
                return 17;
            }
            return 0;
        }

        if (request.type == captureipc::MessageType::Hello ||
            request.type == captureipc::MessageType::HelloAck)
        {
            std::cerr << "InputSourceWorker: duplicate handshake message.\n";
            return 18;
        }

        if (!sendError(pipe, request, BackendNotAvailableErrorCode,
                       "Capture backend factory is not connected in this worker build.", error))
        {
            std::cerr << "InputSourceWorker: command error response failed: " << error << '\n';
            return 19;
        }
    }
}
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 3 || std::wcscmp(argv[1], L"--pipe") != 0 ||
        argv[2] == nullptr || argv[2][0] == L'\0')
    {
        std::wcerr << L"Usage: InputSourceWorker.exe --pipe <local-pipe-name>\n";
        return 2;
    }

    return runWorker(argv[2]);
}

#endif // _WIN32

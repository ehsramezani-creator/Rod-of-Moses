#include <Windows.h>
#include "WindowsNamedPipe.h"

#include <chrono>
#include <cwchar>
#include <cstdlib>
#include <string>

int wmain(int argc, wchar_t** argv)
{
    if (argc == 3 && std::wcscmp(argv[1], L"--exit") == 0)
        return static_cast<int>(std::wcstol(argv[2], nullptr, 10));

    if (argc == 3 && std::wcscmp(argv[1], L"--sleep") == 0)
    {
        const auto milliseconds = std::wcstoul(argv[2], nullptr, 10);
        Sleep(milliseconds);
        return 0;
    }

    if (argc == 3 && std::wcscmp(argv[1], L"--hang") == 0)
    {
        for (;;)
            Sleep(1000);
    }

    if (argc == 3 && std::wcscmp(argv[1], L"--pipe-stall-client") == 0)
    {
        captureipc::WindowsNamedPipe pipe;
        std::string error;
        if (!pipe.connectClient(argv[2], error))
            return 20;

        captureipc::WireMessage hello;
        if (!pipe.receive(hello, 256U * 1024U, std::chrono::seconds(5), error) ||
            hello.type != captureipc::MessageType::Hello)
            return 21;

        captureipc::WireMessage acknowledgement;
        acknowledgement.type = captureipc::MessageType::HelloAck;
        acknowledgement.requestId = hello.requestId;
        acknowledgement.sessionNonce = hello.sessionNonce;
        acknowledgement.payload = hello.payload;
        if (!pipe.send(acknowledgement, 256U * 1024U, std::chrono::seconds(5), error))
            return 22;

        Sleep(INFINITE);
        return 0;
    }

    if (argc == 4 && std::wcscmp(argv[1], L"--pipe-client") == 0)
    {
        captureipc::WindowsNamedPipe pipe;
        std::string error;
        if (!pipe.connectClient(argv[2], error))
            return 10;

        captureipc::WireMessage hello;
        if (!pipe.receive(hello, 256U * 1024U, std::chrono::seconds(5), error) ||
            hello.type != captureipc::MessageType::Hello)
            return 11;

        const auto payloadSize = std::wcstoul(argv[3], nullptr, 10);
        captureipc::WireMessage acknowledgement;
        acknowledgement.type = captureipc::MessageType::HelloAck;
        acknowledgement.requestId = hello.requestId;
        acknowledgement.sessionNonce = hello.sessionNonce;
        acknowledgement.payload.resize(payloadSize);
        for (std::size_t index = 0; index < acknowledgement.payload.size(); ++index)
            acknowledgement.payload[index] = static_cast<std::byte>(index & 0xFFU);

        if (!pipe.send(acknowledgement, 256U * 1024U, std::chrono::seconds(5), error))
            return 12;

        captureipc::WireMessage shutdown;
        if (!pipe.receive(shutdown, 256U * 1024U, std::chrono::seconds(5), error) ||
            shutdown.type != captureipc::MessageType::Shutdown)
            return 13;

        return 0;
    }

    return 2;
}

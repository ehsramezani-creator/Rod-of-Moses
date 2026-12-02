#include <Windows.h>
#include <cwchar>
#include <cstdlib>

int wmain(int argc, wchar_t** argv)
{
    if (argc != 3)
        return 2;

    if (std::wcscmp(argv[1], L"--exit") == 0)
        return static_cast<int>(std::wcstol(argv[2], nullptr, 10));

    if (std::wcscmp(argv[1], L"--sleep") == 0)
    {
        const auto milliseconds = std::wcstoul(argv[2], nullptr, 10);
        Sleep(milliseconds);
        return 0;
    }

    if (std::wcscmp(argv[1], L"--hang") == 0)
    {
        for (;;)
            Sleep(1000);
    }

    return 3;
}

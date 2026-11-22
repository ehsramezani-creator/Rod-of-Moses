#include "DirectFrameSource.h"

#ifdef _WIN32

#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Graphics.Capture.h>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <utility>

namespace
{

constexpr int kSkip = 77;

LRESULT CALLBACK testWindowProcedure(
    HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(window, message, wParam, lParam);
}

HWND createTestWindow()
{
    constexpr wchar_t className[] = L"RodOfMosesDirectCaptureIntegrationWindow";
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = testWindowProcedure;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = className;

    if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return nullptr;

    HWND window = CreateWindowExW(
        0,
        className,
        L"Rod of Moses DirectCapture Integration Test",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        480,
        320,
        nullptr,
        nullptr,
        windowClass.hInstance,
        nullptr);

    if (window)
    {
        ShowWindow(window, SW_SHOWNORMAL);
        UpdateWindow(window);
    }
    return window;
}

bool waitForFrame(
    framecore::DirectFrameSource& source,
    cv::Size requiredDifferentFrom,
    cv::Mat& result,
    std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline)
    {
        framecore::RawFrame frame;
        if (source.read(frame) && !frame.image.empty())
        {
            if (requiredDifferentFrom == cv::Size() ||
                frame.image.size() != requiredDifferentFrom)
            {
                result = std::move(frame.image);
                return true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    return false;
}

} // namespace

int main()
{
    try
    {
        winrt::init_apartment(winrt::apartment_type::single_threaded);

        if (!winrt::Windows::Graphics::Capture::GraphicsCaptureSession::IsSupported())
        {
            std::cout << "SKIP: Windows Graphics Capture is not supported on this host.\n";
            return kSkip;
        }

        HWND window = createTestWindow();
        if (!window)
        {
            std::cerr << "FAILED: could not create the controlled capture window.\n";
            return EXIT_FAILURE;
        }

        int exitCode = EXIT_SUCCESS;
        {
            framecore::DirectFrameSource source(window);
            framecore::RawFrame unavailableFrame;
            unavailableFrame.mediaTimestamp = framecore::MediaTimestamp{
                std::chrono::milliseconds(500),
                framecore::MediaTimestampClockDomain::MediaTimeline};
            if (source.read(unavailableFrame) || unavailableFrame.mediaTimestamp.has_value())
            {
                std::cerr << "FAILED: unavailable Direct source retained stale media timestamp metadata.\n";
                exitCode = EXIT_FAILURE;
            }

            if (exitCode == EXIT_SUCCESS && !source.open())
            {
                std::cerr << "FAILED: DirectFrameSource could not open the test window.\n";
                exitCode = EXIT_FAILURE;
            }
            else
            {
                const auto descriptor = source.descriptor();
                if (descriptor.sourceId.empty() || descriptor.identityStable)
                {
                    std::cerr << "FAILED: Direct source descriptor identity is invalid.\n";
                    exitCode = EXIT_FAILURE;
                }

                cv::Mat firstFrame;
                if (exitCode == EXIT_SUCCESS &&
                    !waitForFrame(source, cv::Size(), firstFrame, std::chrono::seconds(5)))
                {
                    std::cerr << "FAILED: no initial DirectCapture frame arrived within 5 seconds.\n";
                    exitCode = EXIT_FAILURE;
                }

                if (exitCode == EXIT_SUCCESS)
                {
                    const cv::Size initialSize = firstFrame.size();
                    if (!SetWindowPos(
                        window, nullptr, 0, 0, 760, 520,
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
                    {
                        std::cerr << "FAILED: could not resize the controlled capture window.\n";
                        exitCode = EXIT_FAILURE;
                    }
                    else
                    {
                        cv::Mat resizedFrame;
                        if (!waitForFrame(
                            source, initialSize, resizedFrame, std::chrono::seconds(8)))
                        {
                            std::cerr << "FAILED: capture did not deliver a frame with changed dimensions after resize.\n";
                            exitCode = EXIT_FAILURE;
                        }
                    }
                }
            }

            const std::string firstSessionId = source.descriptor().sourceId;
            source.close();
            if (source.isOpened())
            {
                std::cerr << "FAILED: DirectCapture remained open after close().\n";
                exitCode = EXIT_FAILURE;
            }

            if (exitCode == EXIT_SUCCESS)
            {
                if (!source.open())
                {
                    std::cerr << "FAILED: DirectCapture could not reopen the same window.\n";
                    exitCode = EXIT_FAILURE;
                }
                else if (source.descriptor().sourceId.empty() ||
                         source.descriptor().sourceId == firstSessionId)
                {
                    std::cerr << "FAILED: reopening the same window did not create a new capture-session identity.\n";
                    exitCode = EXIT_FAILURE;
                }
                source.close();
            }
        }

        DestroyWindow(window);
        winrt::uninit_apartment();

        if (exitCode == EXIT_SUCCESS)
            std::cout << "DirectCapture open/read/resize/close integration test passed.\n";
        return exitCode;
    }
    catch (const winrt::hresult_error& error)
    {
        std::cerr << "FAILED: WinRT error 0x" << std::hex
                  << static_cast<unsigned long>(error.code())
                  << ": " << winrt::to_string(error.message()) << '\n';
        return EXIT_FAILURE;
    }
    catch (...)
    {
        std::cerr << "FAILED: unexpected exception in DirectCapture integration test.\n";
        return EXIT_FAILURE;
    }
}

#else

int main()
{
    return 77;
}

#endif

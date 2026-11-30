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
constexpr wchar_t kSameTitle[] = L"Rod of Moses DirectCapture Same Title";
constexpr wchar_t kDifferentTitle[] = L"Rod of Moses DirectCapture Different Title";

LRESULT CALLBACK testWindowProcedure(
    HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(window, message, wParam, lParam);
}

HWND createTestWindow(const wchar_t* title, int width = 480, int height = 320)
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
        title,
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        width,
        height,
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

bool resizeTestWindow(HWND window, int width, int height)
{
    return SetWindowPos(
        window, nullptr, 0, 0, width, height,
        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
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
        // Pump the Win32 message queue for the STA capture thread.
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
                return false;

            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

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

        HWND firstWindow = createTestWindow(kSameTitle);
        if (!firstWindow)
        {
            std::cerr << "FAILED: could not create the first controlled capture window.\n";
            winrt::uninit_apartment();
            return EXIT_FAILURE;
        }

        int exitCode = EXIT_SUCCESS;
        std::string firstSessionId;
        std::string reopenedSessionId;
        std::string sameTitleSessionId;
        std::string differentTitleSessionId;
        std::string firstDisplayName;

        {
            framecore::DirectFrameSource source(firstWindow);
            framecore::RawFrame unavailableFrame;
            unavailableFrame.mediaTimestamp = framecore::MediaTimestamp{
                std::chrono::milliseconds(500),
                framecore::MediaTimestampClockDomain::MediaTimeline};
            if (source.read(unavailableFrame) || unavailableFrame.mediaTimestamp.has_value())
            {
                std::cerr << "FAILED: unavailable Direct source retained stale media timestamp metadata.\n";
                exitCode = EXIT_FAILURE;
            }

            if (!source.open())
            {
                std::cerr << "FAILED: DirectFrameSource could not open the first test window.\n";
                exitCode = EXIT_FAILURE;
            }
            else
            {
                const auto descriptor = source.descriptor();
                firstSessionId = descriptor.sourceId;
                firstDisplayName = descriptor.displayName;
                if (firstSessionId.empty() || descriptor.identityStable ||
                    firstDisplayName.empty())
                {
                    std::cerr << "FAILED: first Direct source descriptor identity is invalid.\n";
                    exitCode = EXIT_FAILURE;
                }

                cv::Mat firstFrame;
                if (exitCode == EXIT_SUCCESS &&
                    !waitForFrame(source, cv::Size(), firstFrame, std::chrono::seconds(5)))
                {
                    std::cerr << "FAILED: no initial DirectCapture frame arrived within 5 seconds. "
                              << source.diagnosticSummary() << '\n';
                    exitCode = EXIT_FAILURE;
                }

                if (exitCode == EXIT_SUCCESS)
                {
                    const cv::Size initialSize = firstFrame.size();

                    ShowWindow(firstWindow, SW_MINIMIZE);
                    std::this_thread::sleep_for(std::chrono::milliseconds(300));
                    ShowWindow(firstWindow, SW_RESTORE);
                    UpdateWindow(firstWindow);

                    cv::Mat restoredFrame;
                    if (!waitForFrame(source, cv::Size(), restoredFrame, std::chrono::seconds(5)))
                    {
                        std::cerr << "FAILED: DirectCapture did not deliver a frame after minimize/restore.\n";
                        exitCode = EXIT_FAILURE;
                    }

                    if (exitCode == EXIT_SUCCESS)
                    {
                        // Rapid intermediate geometry changes; require delivery after the final resize
                        // without assuming every transient intermediate size must be observed.
                        if (!resizeTestWindow(firstWindow, 640, 400) ||
                            !resizeTestWindow(firstWindow, 700, 460) ||
                            !resizeTestWindow(firstWindow, 760, 520))
                        {
                            std::cerr << "FAILED: rapid resize sequence could not be applied.\n";
                            exitCode = EXIT_FAILURE;
                        }
                        else
                        {
                            cv::Mat resizedFrame;
                            if (!waitForFrame(
                                source, initialSize, resizedFrame, std::chrono::seconds(8)))
                            {
                                std::cerr << "FAILED: capture did not deliver a frame with changed dimensions after rapid resize.\n";
                                exitCode = EXIT_FAILURE;
                            }
                        }
                    }
                }
            }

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
                else
                {
                    reopenedSessionId = source.descriptor().sourceId;
                    if (reopenedSessionId.empty() || reopenedSessionId == firstSessionId)
                    {
                        std::cerr << "FAILED: reopening the same window did not create a new capture-session identity.\n";
                        exitCode = EXIT_FAILURE;
                    }

                    cv::Mat reopenedFrame;
                    if (exitCode == EXIT_SUCCESS &&
                        !waitForFrame(source, cv::Size(), reopenedFrame, std::chrono::seconds(5)))
                    {
                        std::cerr << "FAILED: reopened DirectCapture session did not deliver a frame.\n";
                        exitCode = EXIT_FAILURE;
                    }
                }
                source.close();
            }
            std::cout << "DirectCapture timing (first/reopen): "
                      << source.diagnosticSummary() << '\n';
        }

        // Sequentially switch to another HWND with the same title. The title is
        // intentionally not treated as a unique physical-window identity.
        HWND sameTitleWindow = createTestWindow(kSameTitle);
        if (!sameTitleWindow)
        {
            std::cerr << "FAILED: could not create the second same-title window.\n";
            exitCode = EXIT_FAILURE;
        }
        else
        {
            framecore::DirectFrameSource sameTitleSource(sameTitleWindow);
            if (!sameTitleSource.open())
            {
                std::cerr << "FAILED: DirectCapture could not switch to the second same-title window.\n";
                exitCode = EXIT_FAILURE;
            }
            else
            {
                const auto descriptor = sameTitleSource.descriptor();
                sameTitleSessionId = descriptor.sourceId;
                if (descriptor.displayName != firstDisplayName ||
                    sameTitleSessionId.empty() ||
                    sameTitleSessionId == firstSessionId ||
                    sameTitleSessionId == reopenedSessionId ||
                    descriptor.identityStable)
                {
                    std::cerr << "FAILED: same-title window descriptor/session identity semantics are invalid.\n";
                    exitCode = EXIT_FAILURE;
                }

                cv::Mat frame;
                if (!waitForFrame(sameTitleSource, cv::Size(), frame, std::chrono::seconds(5)))
                {
                    std::cerr << "FAILED: second same-title window did not deliver a frame. "
                              << sameTitleSource.diagnosticSummary() << '\n';
                    exitCode = EXIT_FAILURE;
                }
            }
            sameTitleSource.close();
            std::cout << "DirectCapture timing (same-title): "
                      << sameTitleSource.diagnosticSummary() << '\n';
            DestroyWindow(sameTitleWindow);
        }

        HWND differentTitleWindow = createTestWindow(kDifferentTitle);
        if (!differentTitleWindow)
        {
            std::cerr << "FAILED: could not create the distinct-title window.\n";
            exitCode = EXIT_FAILURE;
        }
        else
        {
            framecore::DirectFrameSource differentTitleSource(differentTitleWindow);
            if (!differentTitleSource.open())
            {
                std::cerr << "FAILED: DirectCapture could not switch to the distinct-title window.\n";
                exitCode = EXIT_FAILURE;
            }
            else
            {
                const auto descriptor = differentTitleSource.descriptor();
                differentTitleSessionId = descriptor.sourceId;
                if (descriptor.displayName.empty() ||
                    descriptor.displayName == firstDisplayName ||
                    differentTitleSessionId.empty() ||
                    differentTitleSessionId == firstSessionId ||
                    differentTitleSessionId == reopenedSessionId ||
                    differentTitleSessionId == sameTitleSessionId ||
                    descriptor.identityStable)
                {
                    std::cerr << "FAILED: distinct-title window descriptor/session identity semantics are invalid.\n";
                    exitCode = EXIT_FAILURE;
                }

                cv::Mat frame;
                if (!waitForFrame(differentTitleSource, cv::Size(), frame, std::chrono::seconds(5)))
                {
                    std::cerr << "FAILED: distinct-title window did not deliver a frame. "
                              << differentTitleSource.diagnosticSummary() << '\n';
                    exitCode = EXIT_FAILURE;
                }
            }
            differentTitleSource.close();
            std::cout << "DirectCapture timing (different-title): "
                      << differentTitleSource.diagnosticSummary() << '\n';
            DestroyWindow(differentTitleWindow);
        }

        // Verify that destroying the selected HWND invalidates further reads
        // and that cleanup remains safe after the native window disappears.
        if (exitCode == EXIT_SUCCESS)
        {
            framecore::DirectFrameSource invalidatedSource(firstWindow);
            if (!invalidatedSource.open())
            {
                std::cerr << "FAILED: could not reopen the first window for HWND invalidation coverage.\n";
                exitCode = EXIT_FAILURE;
            }
            else
            {
                cv::Mat frame;
                if (!waitForFrame(invalidatedSource, cv::Size(), frame, std::chrono::seconds(5)))
                {
                    std::cerr << "FAILED: invalidation setup did not receive an initial frame.\n";
                    exitCode = EXIT_FAILURE;
                }

                DestroyWindow(firstWindow);
                firstWindow = nullptr;

                framecore::RawFrame invalidatedFrame;
                if (invalidatedSource.read(invalidatedFrame) ||
                    invalidatedSource.descriptor().available)
                {
                    std::cerr << "FAILED: DirectCapture remained available after HWND destruction.\n";
                    exitCode = EXIT_FAILURE;
                }
                invalidatedSource.close();
                std::cout << "DirectCapture timing (HWND invalidation): "
                          << invalidatedSource.diagnosticSummary() << '\n';
            }
        }

        if (firstWindow)
            DestroyWindow(firstWindow);
        winrt::uninit_apartment();

        if (exitCode == EXIT_SUCCESS)
            std::cout << "DirectCapture lifecycle/restore/rapid-resize/window-switch/identity integration matrix passed.\n";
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
        std::cerr << "FAILED: unexpected exception in DirectCapture integration matrix.\n";
        return EXIT_FAILURE;
    }
}

#else

int main()
{
    return 77;
}

#endif

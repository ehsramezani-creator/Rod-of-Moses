#include "DirectFrameSource.h"
#include "Diagnostics.h"

#ifdef _WIN32

#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Graphics.Capture.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <utility>

namespace
{

std::string gLastStage = "process entry";
std::uint64_t gPaintSequence = 0;

void logStage(const std::string& stage)
{
    gLastStage = stage;
    std::cerr << "[DirectCaptureTest] " << stage << '\n' << std::flush;
}

constexpr int kSkip = 77;
constexpr wchar_t kSameTitle[] = L"Rod of Moses DirectCapture Same Title";
constexpr wchar_t kDifferentTitle[] = L"Rod of Moses DirectCapture Different Title";

LRESULT CALLBACK testWindowProcedure(
    HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT paint{};
        HDC deviceContext = BeginPaint(window, &paint);
        RECT client{};
        if (GetClientRect(window, &client))
        {
            const int width = client.right - client.left;
            const int height = client.bottom - client.top;

            // Keep the client image changing while the test waits for capture.
            // Newer Windows builds may suppress unchanged Graphics Capture frames;
            // a timer-driven repaint ensures a fresh frame can arrive after Recreate.
            const std::uint64_t paintSequence = ++gPaintSequence;
            const COLORREF color = RGB(
                static_cast<BYTE>((static_cast<std::uint64_t>(width) * 3U + paintSequence * 53U) % 200U + 30U),
                static_cast<BYTE>((static_cast<std::uint64_t>(height) * 5U + paintSequence * 97U) % 200U + 30U),
                static_cast<BYTE>((static_cast<std::uint64_t>(width + height) * 7U + paintSequence * 139U) % 200U + 30U));
            HBRUSH brush = CreateSolidBrush(color);
            if (brush)
            {
                FillRect(deviceContext, &client, brush);
                DeleteObject(brush);
            }
        }
        EndPaint(window, &paint);
        return 0;
    }
    case WM_TIMER:
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_SIZE:
        InvalidateRect(window, nullptr, FALSE);
        break;
    case WM_DESTROY:
        KillTimer(window, 1);
        break;
    default:
        break;
    }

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
        if (!SetTimer(window, 1, 100, nullptr))
        {
            DestroyWindow(window);
            return nullptr;
        }
        ShowWindow(window, SW_SHOWNORMAL);
        UpdateWindow(window);
    }
    return window;
}

bool resizeTestWindow(HWND window, int width, int height)
{
    if (!SetWindowPos(
            window, nullptr, 0, 0, width, height,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
    {
        return false;
    }

    // Force the geometry-dependent WM_PAINT to complete before the next
    // resize, while keeping the rapid-resize sequence deterministic.
    InvalidateRect(window, nullptr, FALSE);
    UpdateWindow(window);
    return true;
}

bool waitForFrame(
    framecore::DirectFrameSource& source,
    cv::Size requiredDifferentFrom,
    cv::Mat& result,
    std::chrono::milliseconds timeout)
{
    logStage("waitForFrame ENTER timeout=" + std::to_string(timeout.count()) + "ms");
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    std::uint64_t readAttempt = 0;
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
        ++readAttempt;
        logStage("DirectFrameSource::read ENTER attempt=" + std::to_string(readAttempt));
        const bool readSucceeded = source.read(frame);
        logStage("DirectFrameSource::read EXIT attempt=" + std::to_string(readAttempt) +
                 " success=" + (readSucceeded ? "true" : "false") +
                 " empty=" + (frame.image.empty() ? "true" : "false"));
        if (readSucceeded && !frame.image.empty())
        {
            if (requiredDifferentFrom == cv::Size() ||
                frame.image.size() != requiredDifferentFrom)
            {
                result = std::move(frame.image);
                logStage("waitForFrame EXIT frame received");
                return true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    logStage("waitForFrame EXIT timeout");
    return false;
}

} // namespace

int main()
{
    try
    {
        logStage("WinRT init_apartment ENTER");
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        logStage("WinRT init_apartment EXIT");

        logStage("GraphicsCaptureSession::IsSupported ENTER");
        const bool captureSupported =
            winrt::Windows::Graphics::Capture::GraphicsCaptureSession::IsSupported();
        logStage("GraphicsCaptureSession::IsSupported EXIT supported=" +
                 std::string(captureSupported ? "true" : "false"));
        if (!captureSupported)
        {
            std::cout << "SKIP: Windows Graphics Capture is not supported on this host.\n";
            return kSkip;
        }

        logStage("create first test window ENTER");
        HWND firstWindow = createTestWindow(kSameTitle);
        logStage(std::string("create first test window EXIT success=") +
                 (firstWindow ? "true" : "false"));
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
            framecore::diagnostics::Collector diagnostics;
            framecore::DirectFrameSource source(firstWindow);
            source.setDiagnosticsContext(&diagnostics, 500, 1);
            framecore::RawFrame unavailableFrame;
            logStage("initial unavailable read ENTER");
            unavailableFrame.mediaTimestamp = framecore::MediaTimestamp{
                std::chrono::milliseconds(500),
                framecore::MediaTimestampClockDomain::MediaTimeline};
            const bool unavailableRead = source.read(unavailableFrame);
            logStage("initial unavailable read EXIT");
            if (unavailableRead || unavailableFrame.mediaTimestamp.has_value())
            {
                std::cerr << "FAILED: unavailable Direct source retained stale media timestamp metadata.\n";
                exitCode = EXIT_FAILURE;
            }

            logStage("first DirectFrameSource::open ENTER");
            const bool firstOpenSucceeded = source.open();
            logStage(std::string("first DirectFrameSource::open EXIT success=") +
                     (firstOpenSucceeded ? "true" : "false"));
            if (!firstOpenSucceeded)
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

            logStage("first DirectFrameSource::close ENTER");
            source.close();
            logStage("first DirectFrameSource::close EXIT");
            logStage("first DirectFrameSource::isOpened ENTER");
            const bool stillOpenedAfterClose = source.isOpened();
            logStage(std::string("first DirectFrameSource::isOpened EXIT value=") +
                     (stillOpenedAfterClose ? "true" : "false"));
            if (stillOpenedAfterClose)
            {
                std::cerr << "FAILED: DirectCapture remained open after close().\n";
                exitCode = EXIT_FAILURE;
            }

            if (exitCode == EXIT_SUCCESS)
            {
                logStage("reopen first DirectFrameSource::open ENTER");
                const bool reopenSucceeded = source.open();
                logStage(std::string("reopen first DirectFrameSource::open EXIT success=") +
                         (reopenSucceeded ? "true" : "false"));
                if (!reopenSucceeded)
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
                logStage("reopened first DirectFrameSource::close ENTER");
                source.close();
            const auto diagnosticsSnapshot = diagnostics.snapshot();
            if (diagnosticsSnapshot.stageAggregates[static_cast<std::size_t>(framecore::diagnostics::Stage::TryGetNextFrame)].count == 0 ||
                diagnosticsSnapshot.stageAggregates[static_cast<std::size_t>(framecore::diagnostics::Stage::CaptureSessionClose)].count == 0 ||
                diagnosticsSnapshot.stageAggregates[static_cast<std::size_t>(framecore::diagnostics::Stage::FramePoolClose)].count == 0)
            {
                std::cerr << "FAILED: Direct/WGC internal diagnostics stages were not captured.\\n";
                exitCode = EXIT_FAILURE;
            }
                logStage("reopened first DirectFrameSource::close EXIT");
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
            logStage("same-title DirectFrameSource::open ENTER");
            const bool sameTitleOpenSucceeded = sameTitleSource.open();
            logStage(std::string("same-title DirectFrameSource::open EXIT success=") +
                     (sameTitleOpenSucceeded ? "true" : "false"));
            if (!sameTitleOpenSucceeded)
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
            logStage("same-title DirectFrameSource::close ENTER");
            sameTitleSource.close();
            logStage("same-title DirectFrameSource::close EXIT");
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
            logStage("different-title DirectFrameSource::open ENTER");
            const bool differentTitleOpenSucceeded = differentTitleSource.open();
            logStage(std::string("different-title DirectFrameSource::open EXIT success=") +
                     (differentTitleOpenSucceeded ? "true" : "false"));
            if (!differentTitleOpenSucceeded)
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
            logStage("different-title DirectFrameSource::close ENTER");
            differentTitleSource.close();
            logStage("different-title DirectFrameSource::close EXIT");
            std::cout << "DirectCapture timing (different-title): "
                      << differentTitleSource.diagnosticSummary() << '\n';
            DestroyWindow(differentTitleWindow);
        }

        // Verify that destroying the selected HWND invalidates further reads
        // and that cleanup remains safe after the native window disappears.
        if (exitCode == EXIT_SUCCESS)
        {
            framecore::DirectFrameSource invalidatedSource(firstWindow);
            logStage("HWND invalidation DirectFrameSource::open ENTER");
            const bool invalidationOpenSucceeded = invalidatedSource.open();
            logStage(std::string("HWND invalidation DirectFrameSource::open EXIT success=") +
                     (invalidationOpenSucceeded ? "true" : "false"));
            if (!invalidationOpenSucceeded)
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

                logStage("DestroyWindow(firstWindow) ENTER");
                DestroyWindow(firstWindow);
                firstWindow = nullptr;
                logStage("DestroyWindow(firstWindow) EXIT");

                framecore::RawFrame invalidatedFrame;
                logStage("invalidated DirectFrameSource::read ENTER");
                const bool invalidatedReadSucceeded = invalidatedSource.read(invalidatedFrame);
                logStage(std::string("invalidated DirectFrameSource::read EXIT success=") +
                         (invalidatedReadSucceeded ? "true" : "false"));
                if (invalidatedReadSucceeded ||
                    invalidatedSource.descriptor().available)
                {
                    std::cerr << "FAILED: DirectCapture remained available after HWND destruction.\n";
                    exitCode = EXIT_FAILURE;
                }
                logStage("HWND invalidation DirectFrameSource::close ENTER");
                invalidatedSource.close();
                logStage("HWND invalidation DirectFrameSource::close EXIT");
                std::cout << "DirectCapture timing (HWND invalidation): "
                          << invalidatedSource.diagnosticSummary() << '\n';
            }
        }

        if (firstWindow)
        {
            logStage("final DestroyWindow(firstWindow) ENTER");
            DestroyWindow(firstWindow);
            logStage("final DestroyWindow(firstWindow) EXIT");
        }
        logStage("WinRT uninit_apartment ENTER");
        winrt::uninit_apartment();
        logStage("WinRT uninit_apartment EXIT");

        if (exitCode == EXIT_SUCCESS)
            std::cout << "DirectCapture lifecycle/restore/rapid-resize/window-switch/identity integration matrix passed.\n";
        return exitCode;
    }
    catch (const winrt::hresult_error& error)
    {
        std::cerr << "FAILED at stage [" << gLastStage << "]: WinRT error 0x" << std::hex
                  << static_cast<unsigned long>(error.code())
                  << ": " << winrt::to_string(error.message()) << '\n';
        return EXIT_FAILURE;
    }
    catch (...)
    {
        std::cerr << "FAILED at stage [" << gLastStage
                  << "]: unexpected exception in DirectCapture integration matrix.\n";
        return EXIT_FAILURE;
    }
}

#else

int main()
{
    return 77;
}

#endif

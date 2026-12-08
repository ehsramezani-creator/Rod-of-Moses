#include "WebcamFrameSource.h"
#include "FrameManager.h"

#include <opencv2/highgui.hpp>

#include <cstdint>
#include <exception>
#include <iostream>
#include <vector>

int main()
{
    std::cout << "Discovering webcams...\n";

    const std::vector<WebcamCapture::CameraInfo> cameras =
        WebcamCapture::discover(10);

    if (cameras.empty())
    {
        std::cerr << "ERROR: No usable webcam was found.\n";
        return 1;
    }

    std::cout << "\nAvailable cameras:\n";

    for (std::size_t i = 0; i < cameras.size(); ++i)
    {
        const auto& camera = cameras[i];

        std::cout
            << "  [" << i << "] "
            << "Camera index: " << camera.index
            << ", backend: " << camera.backendName
            << ", resolution: " << camera.width
            << "x" << camera.height
            << '\n';
    }

    std::cout << "\nSelect camera number: ";

    std::size_t selected = 0;

    if (!(std::cin >> selected) || selected >= cameras.size())
    {
        std::cerr << "ERROR: Invalid camera selection.\n";
        return 1;
    }

    framecore::WebcamFrameSource source(cameras[selected]);

    if (!source.open())
    {
        std::cerr << "ERROR: Could not open the selected webcam.\n";
        return 1;
    }

    try
    {
        framecore::FrameManager manager;

        std::uint64_t sequence = 0;
        std::uint64_t displayedFrames = 0;

        const std::string windowName =
            "WEBCam - Live FrameCore Preview";

        cv::namedWindow(windowName, cv::WINDOW_NORMAL);

        std::cout
            << "\nLive video started.\n"
            << "Press Q or ESC in the preview window to exit.\n";

        while (true)
        {
            framecore::RawFrame rawFrame;

            if (!source.read(rawFrame))
            {
                std::cerr
                    << "WARNING: Failed to capture a frame. "
                    << "Retrying...\n";

                // Keep the application responsive if capture temporarily fails.
                const int key = cv::waitKey(10);

                if (key == 'q' || key == 'Q' || key == 27)
                    break;

                continue;
            }

            ++sequence;

            const framecore::StandardFrame standardFrame =
                manager.process(rawFrame, source.name(), sequence);

            if (!standardFrame.isValid())
            {
                std::cerr
                    << "WARNING: Invalid standardized frame.\n";
                continue;
            }

            cv::imshow(windowName, standardFrame.image);
            ++displayedFrames;

            // Process window events and allow the user to quit.
            const int key = cv::waitKey(1);

            if (key == 'q' || key == 'Q' || key == 27)
                break;

            if (displayedFrames == 1)
            {
                std::cout
                    << "First frame displayed: "
                    << standardFrame.image.cols << "x"
                    << standardFrame.image.rows
                    << ", type=" << standardFrame.image.type()
                    << '\n';
            }
        }

        cv::destroyAllWindows();
        source.close();

        std::cout
            << "\nLive preview stopped.\n"
            << "Frames displayed: " << displayedFrames << '\n'
            << "Integration test: "
            << (displayedFrames > 0 ? "PASSED" : "FAILED")
            << '\n';

        return displayedFrames > 0 ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "ERROR while processing video: "
            << error.what() << '\n';

        cv::destroyAllWindows();
        source.close();

        return 1;
    }
}

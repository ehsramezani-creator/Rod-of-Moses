#include "WebcamCapture.h"

#include <opencv2/highgui.hpp>

#include <iostream>
#include <limits>
#include <string>
#include <vector>

int main()
{
    std::cout << "=== Rod-of-Moses Webcam Test ===\n";
    std::cout << "Discovering available cameras...\n\n";

    const std::vector<WebcamCapture::CameraInfo> cameras =
        WebcamCapture::discover();

    if (cameras.empty())
    {
        std::cerr << "No working cameras were found.\n";
        return 1;
    }

    for (std::size_t i = 0; i < cameras.size(); ++i)
    {
        const auto& camera = cameras[i];

        std::cout
            << i
            << ": Camera index " << camera.index
            << " | Backend: " << camera.backendName
            << " | Resolution: "
            << camera.width << "x" << camera.height
            << '\n';
    }

    std::cout << "\nSelect a camera entry: ";

    std::size_t selection = 0;

    if (!(std::cin >> selection) || selection >= cameras.size())
    {
        std::cerr << "Invalid selection.\n";
        return 1;
    }

    WebcamCapture camera;

    if (!camera.open(cameras[selection]))
    {
        std::cerr << "Failed to open the selected camera.\n";
        return 1;
    }

    std::cout
        << "\nCamera opened successfully.\n"
        << "Camera index: " << camera.getCameraIndex() << '\n'
        << "Press ESC to exit.\n";

    const std::string windowName = "Rod-of-Moses - Webcam Test";

    cv::namedWindow(windowName, cv::WINDOW_NORMAL);

    while (true)
    {
        cv::Mat frame;

        if (!camera.read(frame))
        {
            std::cerr << "Failed to receive a camera frame.\n";
            break;
        }

        cv::imshow(windowName, frame);

        const int key = cv::waitKey(1);

        if (key == 27)
        {
            break;
        }

        if (cv::getWindowProperty(
                windowName, cv::WND_PROP_VISIBLE) < 1)
        {
            break;
        }
    }

    camera.release();
    cv::destroyAllWindows();

    std::cout << "Webcam test finished.\n";

    return 0;
}

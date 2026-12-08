#include <opencv2/opencv.hpp>

#include <iostream>
#include <vector>

struct CameraInfo
{
    int index;
    int backend;
    const char* backendName;
};

int main()
{
    std::cout << "=== Rod-of-Moses Webcam Module ===\n";
    std::cout << "Scanning available cameras...\n\n";

    std::vector<CameraInfo> cameras;

    const int maxCameraIndex = 10;

    const CameraInfo backends[] = {
        {-1, cv::CAP_DSHOW, "DirectShow"},
        {-1, cv::CAP_MSMF, "Media Foundation"}
    };

    for (int index = 0; index < maxCameraIndex; ++index)
    {
        for (const auto& backend : backends)
        {
            cv::VideoCapture camera;
            camera.open(index, backend.backend);

            if (camera.isOpened())
            {
                cv::Mat frame;

                if (camera.read(frame) && !frame.empty())
                {
                    std::cout
                        << "Camera index: " << index
                        << " | Backend: " << backend.backendName
                        << " | Resolution: "
                        << frame.cols << "x" << frame.rows
                        << '\n';

                    cameras.push_back({
                        index,
                        backend.backend,
                        backend.backendName
                    });
                }

                camera.release();
            }
        }
    }

    if (cameras.empty())
    {
        std::cerr
            << "\nNo working camera was found.\n"
            << "Check that DroidCam is running and its virtual "
            << "camera is available.\n";

        return 1;
    }

    std::cout << "\nAvailable camera entries:\n";

    for (std::size_t i = 0; i < cameras.size(); ++i)
    {
        std::cout
            << i << ": Camera index " << cameras[i].index
            << " (" << cameras[i].backendName << ")\n";
    }

    std::cout << "\nSelect an entry number: ";

    std::size_t selection = 0;

    if (!(std::cin >> selection) || selection >= cameras.size())
    {
        std::cerr << "Invalid selection.\n";
        return 1;
    }

    const CameraInfo selected = cameras[selection];

    cv::VideoCapture camera;
    camera.open(selected.index, selected.backend);

    if (!camera.isOpened())
    {
        std::cerr << "Failed to reopen the selected camera.\n";
        return 1;
    }

    std::cout
        << "\nStreaming camera index " << selected.index
        << " using " << selected.backendName
        << ". Press ESC to exit.\n";

    const std::string windowName = "Rod-of-Moses - Webcam";

    cv::namedWindow(windowName, cv::WINDOW_NORMAL);

    while (true)
    {
        cv::Mat frame;

        if (!camera.read(frame) || frame.empty())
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

    std::cout << "Webcam module stopped.\n";

    return 0;
}

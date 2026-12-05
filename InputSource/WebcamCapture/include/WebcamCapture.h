#pragma once

#include <opencv2/core/mat.hpp>
#include <opencv2/videoio.hpp>

#include <chrono>
#include <memory>
#include <string>
#include <vector>

class WebcamCapture
{
public:
    enum class BackendKind { Unknown, MediaFoundationAsync, OpenCv };
    struct CameraInfo
    {
        int index = -1;
        int backend = cv::CAP_ANY;
        std::string backendName;
        std::string displayName;
        // Stable, provider-issued identifier. On Windows this is the Media
        // Foundation symbolic link; it is not an OpenCV camera index.
        std::string symbolicLink;
        int width = 0;
        int height = 0;
    };

    WebcamCapture();
    ~WebcamCapture();

    WebcamCapture(const WebcamCapture&) = delete;
    WebcamCapture& operator=(const WebcamCapture&) = delete;

    WebcamCapture(WebcamCapture&&) = delete;
    WebcamCapture& operator=(WebcamCapture&&) = delete;

    static std::vector<CameraInfo> discover(int maxIndex = 10);

    bool open(const CameraInfo& camera);
    bool open(int index, int backend = cv::CAP_ANY);

    bool isOpened() const;
    bool read(cv::Mat& frame);

    int getWidth() const;
    int getHeight() const;
    int getBackend() const;
    BackendKind getBackendKind() const noexcept;
    int getCameraIndex() const;
    std::chrono::steady_clock::time_point getLastFrameCapturedAt() const;

    void release();

private:
    struct WindowsCapture;

    cv::VideoCapture capture_;
    std::unique_ptr<WindowsCapture> windowsCapture_;
    int cameraIndex_ = -1;
    int backend_ = cv::CAP_ANY;
    int width_ = 0;
    int height_ = 0;
    std::chrono::steady_clock::time_point lastFrameCapturedAt_{};
};

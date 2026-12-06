#pragma once

#include <opencv2/core/mat.hpp>
#include <opencv2/videoio.hpp>

#include <chrono>
#include <memory>
#include <string>

#include <vector>

// WebcamCapture is not thread-safe. On Windows, open/read/release and
// destruction of an opened capture must occur on the same thread because
// Media Foundation COM interfaces are apartment/thread-affine.

class WebcamCapture
{
public:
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

    [[nodiscard]] static std::vector<CameraInfo> discover(int maxIndex = 10);

    [[nodiscard]] bool open(const CameraInfo& camera);
    [[nodiscard]] bool open(int index, int backend = cv::CAP_ANY);

    [[nodiscard]] bool isOpened() const;
    [[nodiscard]] bool read(cv::Mat& frame);

    [[nodiscard]] int getWidth() const;
    [[nodiscard]] int getHeight() const;
    [[nodiscard]] int getBackend() const;
    [[nodiscard]] int getCameraIndex() const;
    [[nodiscard]] std::chrono::steady_clock::time_point getLastFrameCapturedAt() const;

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

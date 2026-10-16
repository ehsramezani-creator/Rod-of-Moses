#pragma once

#include <opencv2/core/mat.hpp>
#include <opencv2/videoio.hpp>

#include <string>
#include <vector>

class WebcamCapture
{
public:
    struct CameraInfo
    {
        int index = -1;
        int backend = cv::CAP_ANY;
        std::string backendName;
        int width = 0;
        int height = 0;
    };

    WebcamCapture() = default;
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
    int getCameraIndex() const;

    void release();

private:
    cv::VideoCapture capture_;
    int cameraIndex_ = -1;
    int backend_ = cv::CAP_ANY;
};

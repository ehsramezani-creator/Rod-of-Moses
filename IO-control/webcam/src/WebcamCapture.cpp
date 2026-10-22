#include "WebcamCapture.h"

#include <opencv2/videoio/registry.hpp>

#include <algorithm>
#include <utility>

WebcamCapture::~WebcamCapture()
{
    release();
}

std::vector<WebcamCapture::CameraInfo>
WebcamCapture::discover(int maxIndex)
{
    std::vector<CameraInfo> cameras;

    if (maxIndex <= 0)
    {
        return cameras;
    }

    const auto backends =
        cv::videoio_registry::getCameraBackends();

    for (const auto backend : backends)
    {
        const int backendId = static_cast<int>(backend);

        for (int index = 0; index < maxIndex; ++index)
        {
            // OpenCV does not expose a portable physical-device ID for every
            // backend. Within this scan, treat a successful camera index as
            // one list entry even if another backend can open that same index.
            const auto existingIndex = std::find_if(
                cameras.begin(),
                cameras.end(),
                [index](const CameraInfo& existing)
                {
                    return existing.index == index;
                });

            if (existingIndex != cameras.end())
            {
                continue;
            }

            cv::VideoCapture probe;

            if (!probe.open(index, backendId))
            {
                continue;
            }

            cv::Mat frame;

            if (probe.read(frame) && !frame.empty())
            {
                CameraInfo info;
                info.index = index;
                info.backend = backendId;
                info.backendName = probe.getBackendName();
                info.width = frame.cols;
                info.height = frame.rows;

                cameras.push_back(std::move(info));
            }

            probe.release();
        }
    }

    return cameras;
}

bool WebcamCapture::open(const CameraInfo& camera)
{
    return open(camera.index, camera.backend);
}

bool WebcamCapture::open(int index, int backend)
{
    release();

    if (index < 0)
    {
        return false;
    }

    if (!capture_.open(index, backend))
    {
        release();
        return false;
    }

    cameraIndex_ = index;
    backend_ = backend;

    return true;
}

bool WebcamCapture::isOpened() const
{
    return capture_.isOpened();
}

bool WebcamCapture::read(cv::Mat& frame)
{
    if (!capture_.isOpened())
    {
        frame.release();
        return false;
    }

    if (!capture_.read(frame) || frame.empty())
    {
        frame.release();
        return false;
    }

    return true;
}

int WebcamCapture::getWidth() const
{
    return capture_.isOpened()
        ? static_cast<int>(
            capture_.get(cv::CAP_PROP_FRAME_WIDTH))
        : 0;
}

int WebcamCapture::getHeight() const
{
    return capture_.isOpened()
        ? static_cast<int>(
            capture_.get(cv::CAP_PROP_FRAME_HEIGHT))
        : 0;
}

int WebcamCapture::getBackend() const
{
    return backend_;
}

int WebcamCapture::getCameraIndex() const
{
    return cameraIndex_;
}

void WebcamCapture::release()
{
    capture_.release();

    cameraIndex_ = -1;
    backend_ = cv::CAP_ANY;
}

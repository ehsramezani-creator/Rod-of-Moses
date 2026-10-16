#include "WebcamFrameSource.h"

#include <chrono>
#include <utility>

namespace framecore
{

WebcamFrameSource::WebcamFrameSource(
    WebcamCapture::CameraInfo camera)
    : cameraInfo_(std::move(camera))
{
}

WebcamFrameSource::~WebcamFrameSource()
{
    close();
}

bool WebcamFrameSource::open()
{
    return capture_.open(cameraInfo_);
}

bool WebcamFrameSource::read(RawFrame& frame)
{
    cv::Mat capturedImage;

    if (!capture_.read(capturedImage) || capturedImage.empty())
    {
        frame.image.release();
        return false;
    }

    // Ensure the raw frame owns its pixels independently of the capture.
    frame.image = capturedImage.clone();

    if (frame.image.empty())
        return false;

    frame.capturedAt = std::chrono::steady_clock::now();

    return true;
}

bool WebcamFrameSource::isOpened() const
{
    return capture_.isOpened();
}

void WebcamFrameSource::close() noexcept
{
    capture_.release();
}

std::string WebcamFrameSource::name() const
{
    return "WEBCam";
}

} // namespace framecore

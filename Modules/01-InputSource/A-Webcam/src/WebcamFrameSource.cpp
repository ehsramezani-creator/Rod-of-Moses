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
    frame.image.release();
    frame.mediaTimestamp.reset();
    frame.capturedAt = {};
    cv::Mat capturedImage;

    if (!capture_.read(capturedImage) || capturedImage.empty())
    {
        frame.image.release();
        return false;
    }

    frame.image = std::move(capturedImage);
    if (frame.image.empty())
        return false;

    frame.capturedAt = capture_.getLastFrameCapturedAt();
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
    return "Webcam";
}

SourceDescriptor WebcamFrameSource::descriptor() const
{
    SourceDescriptor result;
    result.displayName = cameraInfo_.displayName.empty()
        ? name()
        : cameraInfo_.displayName;
    result.sourceKind = SourceKind::Camera;
    result.backendId = cameraInfo_.backendName;

    // Only provider-issued identifiers are stable. OpenCV indices are not.
    if (!cameraInfo_.symbolicLink.empty())
    {
        result.sourceId = cameraInfo_.symbolicLink;
        result.identityStable = true;
    }
    else
    {
        result.identityStable = false;
    }

    result.connectionKind = ConnectionKind::LocalDevice;
    result.available = true;
    return result;
}

SourceLifecycleContract WebcamFrameSource::lifecycleContract() const
{
    // Open, Read and Close are not advertised as bounded: the selected camera
    // backend and driver have no verified stop-to-return limits in this module.
    return {};
}

} // namespace framecore

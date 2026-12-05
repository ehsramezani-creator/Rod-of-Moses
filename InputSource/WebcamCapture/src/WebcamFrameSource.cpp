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

void WebcamFrameSource::setDiagnosticsContext(
    diagnostics::Collector* collector, std::uint64_t requestId,
    std::uint64_t sourceGeneration) noexcept
{
    capture_.setDiagnosticsContext(collector, requestId, sourceGeneration);
}

bool WebcamFrameSource::open()
{
    return capture_.open(cameraInfo_);
}

bool WebcamFrameSource::read(RawFrame& frame)
{
    frame.mediaTimestamp.reset();
    cv::Mat capturedImage;

    if (!capture_.read(capturedImage) || capturedImage.empty())
    {
        frame.image.release();
        return false;
    }

    frame.image = capturedImage.clone();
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
    return "WEBCam";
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

} // namespace framecore

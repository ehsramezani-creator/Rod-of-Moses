#include "WebcamFrameSource.h"

#include <chrono>
#include <limits>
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
    frame.mediaTimestamp.reset();
    frame.geometry.reset();
    cv::Mat capturedImage;

    if (!capture_.read(capturedImage) || capturedImage.empty())
    {
        frame.image.release();
        return false;
    }

    frame.image = capturedImage.clone();
    if (frame.image.empty())
        return false;

    const auto width = static_cast<std::uint32_t>(frame.image.cols);
    const auto height = static_cast<std::uint32_t>(frame.image.rows);
    if (width != geometryWidth_ || height != geometryHeight_)
    {
        if (geometryRevision_ == std::numeric_limits<std::uint64_t>::max())
        {
            frame.image.release();
            return false;
        }
        ++geometryRevision_;
        geometryWidth_ = width;
        geometryHeight_ = height;
    }
    SourceGeometryV1 geometry;
    geometry.revision = geometryRevision_;
    geometry.sourceWidth = width;
    geometry.sourceHeight = height;
    geometry.space = SourceGeometrySpace::CameraSensorPixels;
    frame.geometry = geometry;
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

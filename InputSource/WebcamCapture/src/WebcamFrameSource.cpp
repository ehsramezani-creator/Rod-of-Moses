#include "WebcamFrameSource.h"

#include <chrono>
#include <limits>
#include <stdexcept>
#include <utility>


namespace framecore
{

WebcamFrameSource::WebcamFrameSource(
    WebcamCapture::CameraInfo camera,
    std::optional<WebcamPerspectiveCalibrationV1> calibration)
    : cameraInfo_(std::move(camera)), calibration_(std::move(calibration))
{
}

WebcamFrameSource::~WebcamFrameSource()
{
    close();
}

bool WebcamFrameSource::open()
{
    rectifier_.reset();
    if (calibration_ && !calibration_->isValid())
        return false;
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
    if (calibration_)
    {
        if (width != calibration_->sourceWidth || height != calibration_->sourceHeight)
            throw std::runtime_error("Webcam resolution no longer matches the saved four-corner calibration; clear the calibration and capture again.");
        if (!rectifier_)
        {
            rectifier_ = std::make_unique<WebcamPerspectiveRectifier>(*calibration_);
            if (!rectifier_->prepare(width, height))
                throw std::runtime_error("Webcam four-corner calibration could not produce a valid perspective transform.");
        }
        cv::Mat rectified;
        if (!rectifier_->rectify(frame.image, rectified))
            throw std::runtime_error("Webcam perspective correction returned an invalid image.");
        frame.image = std::move(rectified);
    }

    const bool rectifiedFrame = calibration_.has_value();
    const std::uint64_t calibrationRevision = calibration_ ? calibration_->revision : 0;
    if (width != geometryWidth_ || height != geometryHeight_ ||
        rectifiedFrame != geometryRectified_ ||
        calibrationRevision != geometryCalibrationRevision_)
    {
        if (geometryRevision_ == std::numeric_limits<std::uint64_t>::max())
        {
            frame.image.release();
            return false;
        }
        ++geometryRevision_;
        geometryWidth_ = width;
        geometryHeight_ = height;
        geometryRectified_ = rectifiedFrame;
        geometryCalibrationRevision_ = calibrationRevision;
    }
    SourceGeometryV1 geometry;
    geometry.revision = geometryRevision_;
    geometry.sourceWidth = width;
    geometry.sourceHeight = height;
    geometry.space = rectifiedFrame
        ? SourceGeometrySpace::RectifiedFramePixels
        : SourceGeometrySpace::CameraSensorPixels;
    if (rectifiedFrame)
    {
        geometry.rectifiedToSourceAvailable = true;
        geometry.calibrationRevision = calibrationRevision;
        geometry.rectifiedToSource = rectifier_->rectifiedToSource();
    }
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
    rectifier_.reset();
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

#include "WebcamFrameSource.h"

#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

#include <opencv2/imgproc.hpp>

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
    calibrationPrepared_ = false;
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
        if (!calibrationPrepared_ && !prepareCalibration(width, height))
            throw std::runtime_error("Webcam four-corner calibration could not produce a valid perspective transform.");
        cv::Mat rectified;
        cv::warpPerspective(frame.image, rectified, sourceToRectified_,
            cv::Size(static_cast<int>(width), static_cast<int>(height)),
            cv::INTER_LINEAR, cv::BORDER_CONSTANT);
        if (rectified.empty() || rectified.size() != frame.image.size())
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
        geometry.rectifiedToSource = rectifiedToSource_;
    }
    frame.geometry = geometry;
    frame.capturedAt = capture_.getLastFrameCapturedAt();
    return true;
}

bool WebcamFrameSource::prepareCalibration(std::uint32_t width, std::uint32_t height)
{
    if (!calibration_ || !calibration_->isValid() ||
        calibration_->sourceWidth != width || calibration_->sourceHeight != height)
        return false;

    cv::Point2f sourcePoints[4];
    cv::Point2f destinationPoints[4] = {
        {0.0F, 0.0F},
        {static_cast<float>(width - 1), 0.0F},
        {static_cast<float>(width - 1), static_cast<float>(height - 1)},
        {0.0F, static_cast<float>(height - 1)}
    };
    for (std::size_t i = 0; i < 4; ++i)
    {
        sourcePoints[i] = {
            static_cast<float>(calibration_->corners[i * 2] - 0.5),
            static_cast<float>(calibration_->corners[i * 2 + 1] - 0.5)
        };
    }

    const cv::Mat forward = cv::getPerspectiveTransform(sourcePoints, destinationPoints);
    const cv::Mat inverse = cv::getPerspectiveTransform(destinationPoints, sourcePoints);
    if (forward.empty() || inverse.empty() || forward.type() != CV_64F ||
        inverse.type() != CV_64F)
        return false;

    cv::Matx33d centerInverse;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            centerInverse(row, column) = inverse.at<double>(row, column);

    const cv::Matx33d edgeToCenter(
        1.0, 0.0, -0.5,
        0.0, 1.0, -0.5,
        0.0, 0.0, 1.0);
    const cv::Matx33d centerToEdge(
        1.0, 0.0, 0.5,
        0.0, 1.0, 0.5,
        0.0, 0.0, 1.0);
    cv::Matx33d edgeInverse = centerToEdge * centerInverse * edgeToCenter;
    if (!std::isfinite(edgeInverse(2, 2)) || std::abs(edgeInverse(2, 2)) < 1.0e-12)
        return false;
    edgeInverse *= 1.0 / edgeInverse(2, 2);

    SourceGeometryV1 validation;
    validation.revision = 1;
    validation.sourceWidth = width;
    validation.sourceHeight = height;
    validation.space = SourceGeometrySpace::RectifiedFramePixels;
    validation.rectifiedToSourceAvailable = true;
    validation.calibrationRevision = calibration_->revision;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            validation.rectifiedToSource[static_cast<std::size_t>(row * 3 + column)] =
                edgeInverse(row, column);
    if (!validation.isValid())
        return false;

    sourceToRectified_ = forward.clone();
    rectifiedToSource_ = validation.rectifiedToSource;
    calibrationPrepared_ = true;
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

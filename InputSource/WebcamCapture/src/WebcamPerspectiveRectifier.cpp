#include "WebcamPerspectiveRectifier.h"

#include <cmath>
#include <utility>

#include <opencv2/imgproc.hpp>

namespace framecore
{
WebcamPerspectiveRectifier::WebcamPerspectiveRectifier(
    WebcamPerspectiveCalibrationV1 calibration)
    : calibration_(std::move(calibration))
{
}

bool WebcamPerspectiveRectifier::prepare(std::uint32_t width, std::uint32_t height)
{
    prepared_ = false;
    sourceToRectified_.release();
    rectifiedToSource_.fill(0.0);

    if (!calibration_.isValid() || calibration_.sourceWidth != width ||
        calibration_.sourceHeight != height)
        return false;

    cv::Point2f sourcePoints[4];
    cv::Point2f destinationPoints[4] = {
        {-0.5F, -0.5F},
        {static_cast<float>(width) - 0.5F, -0.5F},
        {static_cast<float>(width) - 0.5F, static_cast<float>(height) - 0.5F},
        {-0.5F, static_cast<float>(height) - 0.5F}
    };
    for (std::size_t i = 0; i < 4; ++i)
    {
        sourcePoints[i] = {
            static_cast<float>(calibration_.corners[i * 2] - 0.5),
            static_cast<float>(calibration_.corners[i * 2 + 1] - 0.5)
        };
    }

    const cv::Mat forward = cv::getPerspectiveTransform(sourcePoints, destinationPoints);
    const cv::Mat inverse = cv::getPerspectiveTransform(destinationPoints, sourcePoints);
    if (forward.empty() || inverse.empty() || forward.type() != CV_64F ||
        inverse.type() != CV_64F || !cv::checkRange(forward) || !cv::checkRange(inverse))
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
    if (!std::isfinite(edgeInverse(2, 2)) ||
        std::abs(edgeInverse(2, 2)) < 1.0e-12)
        return false;
    edgeInverse *= 1.0 / edgeInverse(2, 2);

    SourceGeometryV1 validation;
    validation.revision = 1;
    validation.sourceWidth = width;
    validation.sourceHeight = height;
    validation.space = SourceGeometrySpace::RectifiedFramePixels;
    validation.rectifiedToSourceAvailable = true;
    validation.calibrationRevision = calibration_.revision;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            validation.rectifiedToSource[static_cast<std::size_t>(row * 3 + column)] =
                edgeInverse(row, column);
    if (!validation.isValid())
        return false;

    sourceToRectified_ = forward.clone();
    rectifiedToSource_ = validation.rectifiedToSource;
    prepared_ = true;
    return true;
}

bool WebcamPerspectiveRectifier::rectify(const cv::Mat& source, cv::Mat& output) const
{
    output.release();
    if (!prepared_ || source.empty() ||
        source.cols != static_cast<int>(calibration_.sourceWidth) ||
        source.rows != static_cast<int>(calibration_.sourceHeight))
        return false;

    cv::warpPerspective(source, output, sourceToRectified_,
        cv::Size(static_cast<int>(calibration_.sourceWidth),
                 static_cast<int>(calibration_.sourceHeight)),
        cv::INTER_LINEAR, cv::BORDER_CONSTANT);
    return !output.empty() && output.size() == source.size() &&
        output.type() == source.type();
}
} // namespace framecore

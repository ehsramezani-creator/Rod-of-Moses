#include "Adaptor/FrameNormalizer.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <exception>

namespace adaptor
{
namespace
{

int toOpenCvInterpolation(InterpolationMethod method)
{
    switch (method)
    {
    case InterpolationMethod::Nearest: return cv::INTER_NEAREST;
    case InterpolationMethod::Linear: return cv::INTER_LINEAR;
    case InterpolationMethod::Cubic: return cv::INTER_CUBIC;
    case InterpolationMethod::Area: return cv::INTER_AREA;
    case InterpolationMethod::Lanczos4: return cv::INTER_LANCZOS4;
    }

    throw cv::Exception(cv::Error::StsBadArg, "Unsupported interpolation method",
                        "toOpenCvInterpolation", __FILE__, __LINE__);
}

cv::Mat resizeSpatially(
    const cv::Mat& source,
    int targetWidth,
    int targetHeight,
    AspectRatioPolicy policy,
    int interpolation)
{
    if (source.cols == targetWidth && source.rows == targetHeight)
        return source.clone();

    if (policy == AspectRatioPolicy::Stretch)
    {
        cv::Mat resized;
        cv::resize(source, resized, cv::Size(targetWidth, targetHeight), 0.0, 0.0, interpolation);
        return resized;
    }

    const double scaleX = static_cast<double>(targetWidth) / source.cols;
    const double scaleY = static_cast<double>(targetHeight) / source.rows;
    const double scale = policy == AspectRatioPolicy::Crop
        ? std::max(scaleX, scaleY)
        : std::min(scaleX, scaleY);

    const int scaledWidth = std::max(1, static_cast<int>(std::lround(source.cols * scale)));
    const int scaledHeight = std::max(1, static_cast<int>(std::lround(source.rows * scale)));

    cv::Mat resized;
    cv::resize(source, resized, cv::Size(scaledWidth, scaledHeight), 0.0, 0.0, interpolation);

    if (policy == AspectRatioPolicy::Crop)
    {
        const int left = (scaledWidth - targetWidth) / 2;
        const int top = (scaledHeight - targetHeight) / 2;
        return resized(cv::Rect(left, top, targetWidth, targetHeight)).clone();
    }

    // Preserve means fit the complete image inside the target canvas and pad
    // the remaining area with black pixels. Padding is applied in source BGR
    // space before any requested output color conversion.
    cv::Mat canvas(targetHeight, targetWidth, CV_8UC3, cv::Scalar(0, 0, 0));
    const int left = (targetWidth - scaledWidth) / 2;
    const int top = (targetHeight - scaledHeight) / 2;
    resized.copyTo(canvas(cv::Rect(left, top, scaledWidth, scaledHeight)));
    return canvas;
}

CoordinateTransformV1 makeCoordinateTransform(
    const framecore::StandardFrame& source,
    const framecore::SourceDescriptor& descriptor,
    int targetWidth,
    int targetHeight,
    AspectRatioPolicy policy)
{
    CoordinateTransformV1 transform;
    transform.inputWidth = targetWidth;
    transform.toSpace = source.geometry && source.geometry->space ==
        framecore::SourceGeometrySpace::RectifiedFramePixels
        ? CoordinateSpace::RectifiedFramePixels : CoordinateSpace::StandardFramePixels;
    transform.inputHeight = targetHeight;
    transform.outputWidth = source.image.cols;
    transform.outputHeight = source.image.rows;
    transform.sourceName = source.sourceName;
    transform.sourceId = descriptor.sourceId;
    transform.frameSequence = source.sequence;
    transform.sourceGeneration = descriptor.sourceGeneration;
    transform.sourceSessionId = descriptor.sourceSessionId;
    if (source.geometry)
        transform.sourceGeometryRevision = source.geometry->revision;

    if (source.image.cols == targetWidth && source.image.rows == targetHeight)
    {
        transform.operation = CoordinateTransformOperation::Identity;
        transform.validInputRegion = {
            0.0, 0.0, static_cast<double>(targetWidth), static_cast<double>(targetHeight)};
        return transform;
    }

    if (policy == AspectRatioPolicy::Stretch)
    {
        transform.operation = CoordinateTransformOperation::Stretch;
        transform.matrix = {
            static_cast<double>(source.image.cols) / targetWidth, 0.0, 0.0,
            0.0, static_cast<double>(source.image.rows) / targetHeight, 0.0
        };
        transform.validInputRegion = {
            0.0, 0.0, static_cast<double>(targetWidth), static_cast<double>(targetHeight)};
        return transform;
    }

    const double scaleX = static_cast<double>(targetWidth) / source.image.cols;
    const double scaleY = static_cast<double>(targetHeight) / source.image.rows;
    const double scale = policy == AspectRatioPolicy::Crop
        ? std::max(scaleX, scaleY)
        : std::min(scaleX, scaleY);
    const int scaledWidth = std::max(
        1, static_cast<int>(std::lround(source.image.cols * scale)));
    const int scaledHeight = std::max(
        1, static_cast<int>(std::lround(source.image.rows * scale)));
    const double actualScaleX =
        static_cast<double>(scaledWidth) / source.image.cols;
    const double actualScaleY =
        static_cast<double>(scaledHeight) / source.image.rows;

    if (policy == AspectRatioPolicy::Crop)
    {
        const int left = (scaledWidth - targetWidth) / 2;
        const int top = (scaledHeight - targetHeight) / 2;
        transform.operation = CoordinateTransformOperation::Crop;
        transform.matrix = {
            1.0 / actualScaleX, 0.0, left / actualScaleX,
            0.0, 1.0 / actualScaleY, top / actualScaleY
        };
        transform.validInputRegion = {
            0.0, 0.0, static_cast<double>(targetWidth), static_cast<double>(targetHeight)};
        return transform;
    }

    const int left = (targetWidth - scaledWidth) / 2;
    const int top = (targetHeight - scaledHeight) / 2;
    transform.operation = CoordinateTransformOperation::Preserve;
    transform.matrix = {
        1.0 / actualScaleX, 0.0, -left / actualScaleX,
        0.0, 1.0 / actualScaleY, -top / actualScaleY
    };
    transform.validInputRegion = {
        static_cast<double>(left), static_cast<double>(top),
        static_cast<double>(scaledWidth), static_cast<double>(scaledHeight)
    };
    return transform;
}

cv::Mat convertOutput(const cv::Mat& bgr, PixelFormat format)
{
    cv::Mat output;

    switch (format)
    {
    case PixelFormat::BGR8:
        return bgr.clone();
    case PixelFormat::RGB8:
        cv::cvtColor(bgr, output, cv::COLOR_BGR2RGB);
        return output;
    case PixelFormat::GRAY8:
        cv::cvtColor(bgr, output, cv::COLOR_BGR2GRAY);
        return output;
    case PixelFormat::BGRA8:
        cv::cvtColor(bgr, output, cv::COLOR_BGR2BGRA);
        return output;
    case PixelFormat::HSV8:
        cv::cvtColor(bgr, output, cv::COLOR_BGR2HSV);
        return output;
    }

    throw cv::Exception(cv::Error::StsBadArg, "Unsupported output pixel format",
                        "convertOutput", __FILE__, __LINE__);
}

} // namespace

FrameNormalizationResult FrameNormalizer::normalize(
    const framecore::StandardFrame& source,
    const ProcessingProfile& profile,
    const framecore::SourceDescriptor& sourceDescriptor)
{
    FrameNormalizationResult result;

    const auto profileErrors = profile.validate();
    result.errors.insert(result.errors.end(), profileErrors.begin(), profileErrors.end());

    if (!source.isValid())
        result.errors.emplace_back("Source frame is invalid; expected a non-empty CV_8UC3 BGR frame and source name.");

    if (!result.errors.empty())
        return result;

    const int targetWidth = profile.targetWidth() == 0
        ? source.image.cols : profile.targetWidth();
    const int targetHeight = profile.targetHeight() == 0
        ? source.image.rows : profile.targetHeight();

    try
    {
        const cv::Mat spatiallyNormalized = resizeSpatially(
            source.image,
            targetWidth,
            targetHeight,
            profile.aspectRatioPolicy(),
            toOpenCvInterpolation(profile.interpolationMethod()));

        result.frame.image = convertOutput(spatiallyNormalized, profile.pixelFormat());
        result.frame.pixelFormat = profile.pixelFormat();
        result.frame.colorSpace = profile.colorSpace();
        result.frame.mediaTimestamp = source.mediaTimestamp;
        result.frame.sourceGeometry = source.geometry;
        result.frame.capturedAt = source.capturedAt;
        result.frame.normalizedAt = std::chrono::steady_clock::now();
        result.frame.sourceName = source.sourceName;
        result.frame.sourceDescriptor = sourceDescriptor;
        result.frame.sequence = source.sequence;
        result.frame.coordinateTransform = makeCoordinateTransform(
            source, sourceDescriptor, targetWidth, targetHeight,
            profile.aspectRatioPolicy());

        if (source.geometry &&
            source.geometry->space == framecore::SourceGeometrySpace::RectifiedFramePixels)
        {
            const double width = static_cast<double>(source.geometry->sourceWidth);
            const double height = static_cast<double>(source.geometry->sourceHeight);
            CoordinateTransformV2 projective;
            projective.fromSpace = CoordinateSpace::RectifiedFramePixels;
            projective.toSpace = CoordinateSpace::CameraSensorPixels;
            projective.inputBounds = {0.0, 0.0, width, height};
            projective.outputBounds = {0.0, 0.0, width, height};
            projective.matrix = source.geometry->rectifiedToSource;
            projective.validInputRegion.points = {
                CoordinatePoint{0.0, 0.0}, CoordinatePoint{width, 0.0},
                CoordinatePoint{width, height}, CoordinatePoint{0.0, height}
            };
            projective.sourceId = sourceDescriptor.sourceId;
            projective.sourceSessionId = sourceDescriptor.sourceSessionId;
            projective.sourceGeneration = sourceDescriptor.sourceGeneration.value_or(0);
            projective.frameSequence = source.sequence;
            projective.sourceGeometryRevision = source.geometry->revision;
            projective.calibrationId = sourceDescriptor.sourceId;
            projective.calibrationRevision = source.geometry->calibrationRevision;
            projective.provenance = CoordinateTransformProvenance::UserCalibrated;
            result.frame.projectiveTransform = std::move(projective);
        }

        if (!result.frame.isValid() ||
            !result.frame.coordinateTransform->isValid())
        {
            result.frame = NormalizedFrame{};
            result.errors.emplace_back(
                "Normalization produced an output that violates the NormalizedFrame or coordinate-transform contract.");
        }
    }
    catch (const cv::Exception& exception)
    {
        result.frame = NormalizedFrame{};
        result.errors.emplace_back(std::string("OpenCV normalization failed: ") + exception.what());
    }
    catch (const std::exception& exception)
    {
        result.frame = NormalizedFrame{};
        result.errors.emplace_back(std::string("Frame normalization failed: ") + exception.what());
    }

    return result;
}

} // namespace adaptor

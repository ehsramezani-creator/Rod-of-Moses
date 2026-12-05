#include "Adaptor/FrameNormalizer.h"

#include <opencv2/core.hpp>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

namespace
{

void expect(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

framecore::StandardFrame makeSource(int width = 4, int height = 2)
{
    framecore::StandardFrame frame;
    frame.image = cv::Mat(height, width, CV_8UC3, cv::Scalar(10, 20, 30));
    frame.sourceName = "UnitTestSource";
    frame.sequence = 42;
    frame.mediaTimestamp = framecore::MediaTimestamp{std::chrono::milliseconds(345),
        framecore::MediaTimestampClockDomain::MediaTimeline};
    frame.capturedAt = std::chrono::steady_clock::now();
    frame.standardizedAt = frame.capturedAt;
    return frame;
}

void testDefaultProfilePreservesBgrFrame()
{
    const auto source = makeSource();
    const auto result = adaptor::FrameNormalizer::normalize(
        source, adaptor::ProcessingProfile{});

    expect(result.succeeded(), "default profile normalizes a valid source");
    expect(result.frame.image.cols == 4 && result.frame.image.rows == 2,
           "zero target dimensions preserve source dimensions");
    expect(result.frame.image.type() == CV_8UC3, "BGR8 output is CV_8UC3");
    expect(result.frame.pixelFormat == adaptor::PixelFormat::BGR8,
           "output pixel format is recorded");
    expect(result.frame.colorSpace == adaptor::ColorSpace::BGR,
           "output color space is recorded");
    expect(result.frame.sequence == 42 && result.frame.sourceName == "UnitTestSource",
           "source identity metadata is preserved");
    expect(result.frame.mediaTimestamp == source.mediaTimestamp,
           "media timestamp survives frame normalization independently of capturedAt");
    expect(result.frame.coordinateTransform.has_value() &&
           result.frame.coordinateTransform->isValid(),
           "normalization emits a valid versioned coordinate transform");
    expect(result.frame.coordinateTransform->fromSpace ==
               adaptor::CoordinateSpace::NormalizedFramePixels &&
           result.frame.coordinateTransform->toSpace ==
               adaptor::CoordinateSpace::StandardFramePixels,
           "coordinate transform names its source and destination spaces");
}

void testSourceDescriptorIsPreserved()
{
    auto descriptor = framecore::SourceDescriptor{};
    descriptor.sourceId = "camera://device-42";
    descriptor.displayName = "Test Camera";
    descriptor.sourceKind = framecore::SourceKind::Camera;
    descriptor.connectionKind = framecore::ConnectionKind::USB;
    descriptor.backendId = "MediaFoundation";
    descriptor.available = true;
    descriptor.identityStable = true;
    descriptor.sourceGeneration = 17;
    descriptor.sourceSessionId = "capture-pipeline:4:17";

    const auto result = adaptor::FrameNormalizer::normalize(
        makeSource(), adaptor::ProcessingProfile{}, descriptor);
    expect(result.succeeded(), "normalization with source descriptor succeeds");
    expect(result.frame.sourceDescriptor.sourceId == descriptor.sourceId &&
           result.frame.sourceDescriptor.displayName == descriptor.displayName &&
           result.frame.sourceDescriptor.sourceKind == descriptor.sourceKind &&
           result.frame.sourceDescriptor.connectionKind == descriptor.connectionKind &&
           result.frame.sourceDescriptor.backendId == descriptor.backendId &&
           result.frame.sourceDescriptor.available == descriptor.available &&
           result.frame.sourceDescriptor.identityStable == descriptor.identityStable,
           "all source descriptor fields survive normalization");
    expect(result.frame.coordinateTransform->sourceId == descriptor.sourceId &&
           result.frame.coordinateTransform->sourceName == result.frame.sourceName &&
           result.frame.coordinateTransform->frameSequence == result.frame.sequence &&
           result.frame.coordinateTransform->sourceGeneration == descriptor.sourceGeneration &&
           result.frame.coordinateTransform->sourceSessionId == descriptor.sourceSessionId,
           "coordinate transform records source identity, session, generation, and frame provenance");

    adaptor::NormalizedFrame copy = result.frame;
    expect(copy.sourceDescriptor.sourceId == descriptor.sourceId &&
           copy.sourceDescriptor.backendId == descriptor.backendId,
           "copying NormalizedFrame preserves source descriptor");
    expect(copy.mediaTimestamp == result.frame.mediaTimestamp,
           "copying NormalizedFrame preserves media timestamp metadata");
    expect(copy.coordinateTransform == result.frame.coordinateTransform,
           "copying NormalizedFrame preserves coordinate provenance");
}

void testStretchResizesToExactDimensions()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setTargetDimensions(8, 8), "target dimensions configured");
    expect(profile.setAspectRatioPolicy(adaptor::AspectRatioPolicy::Stretch),
           "stretch policy configured");

    const auto result = adaptor::FrameNormalizer::normalize(makeSource(), profile);
    expect(result.succeeded(), "stretch normalization succeeds");
    expect(result.frame.image.size() == cv::Size(8, 8),
           "stretch produces exact target dimensions");

    const auto mapped = result.frame.coordinateTransform->mapPoint({8.0, 8.0});
    expect(mapped.status == adaptor::CoordinateMappingStatus::OutsideContent,
           "half-open input bounds exclude the right/bottom frame edge");
    const auto point = result.frame.coordinateTransform->mapPoint({4.0, 4.0});
    expect(point.status == adaptor::CoordinateMappingStatus::Valid &&
           std::abs(point.point.x - 2.0) < 1e-9 &&
           std::abs(point.point.y - 1.0) < 1e-9,
           "stretch transform maps normalized pixel-edge coordinates to source pixels");
}

void testPreserveFitsAndPads()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setTargetDimensions(8, 8), "target dimensions configured");
    expect(profile.setAspectRatioPolicy(adaptor::AspectRatioPolicy::Preserve),
           "preserve policy configured");

    const auto result = adaptor::FrameNormalizer::normalize(makeSource(), profile);
    expect(result.succeeded(), "preserve normalization succeeds");
    expect(result.frame.image.size() == cv::Size(8, 8), "preserve output has target dimensions");
    expect(result.frame.image.at<cv::Vec3b>(0, 0) == cv::Vec3b(0, 0, 0),
           "preserve adds black padding outside the fitted image");
    expect(result.frame.image.at<cv::Vec3b>(4, 4) == cv::Vec3b(10, 20, 30),
           "preserve retains source pixels inside the fitted image");

    const auto& transform = *result.frame.coordinateTransform;
    expect(transform.validInputRegion.x == 0.0 &&
           transform.validInputRegion.y == 2.0 &&
           transform.validInputRegion.width == 8.0 &&
           transform.validInputRegion.height == 4.0,
           "preserve transform records the exact non-padding content rectangle");
    expect(transform.mapPoint({4.0, 1.0}).status ==
               adaptor::CoordinateMappingStatus::PaddedRegion,
           "points in preserve padding are explicitly identified");
    expect(transform.mapPoint({4.0, 3.0}).status ==
               adaptor::CoordinateMappingStatus::Valid,
           "points in preserved content are mappable");
    expect(transform.mapRectangle({1.0, 0.0, 2.0, 1.0}).status ==
               adaptor::CoordinateMappingStatus::PaddedRegion,
           "rectangles wholly in padding are explicitly identified");
    expect(transform.mapRectangle({1.0, 1.0, 2.0, 2.0}).status ==
               adaptor::CoordinateMappingStatus::PartiallyClipped,
           "rectangles crossing padding/content boundary are not silently clamped");
}

void testCropFillsTargetWithoutPadding()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setTargetDimensions(8, 8), "target dimensions configured");
    expect(profile.setAspectRatioPolicy(adaptor::AspectRatioPolicy::Crop),
           "crop policy configured");

    const auto result = adaptor::FrameNormalizer::normalize(makeSource(), profile);
    expect(result.succeeded(), "crop normalization succeeds");
    expect(result.frame.image.size() == cv::Size(8, 8), "crop output has target dimensions");
    expect(result.frame.image.at<cv::Vec3b>(0, 0) == cv::Vec3b(10, 20, 30),
           "crop output contains resized source pixels rather than padding");

    const auto& transform = *result.frame.coordinateTransform;
    const auto mapped = transform.mapPoint({0.0, 0.0});
    expect(mapped.status == adaptor::CoordinateMappingStatus::Valid &&
           std::abs(mapped.point.x - 1.0) < 1e-9,
           "crop transform restores the left crop offset");

    const auto inverse = transform.inverse();
    expect(inverse.has_value() &&
           inverse->mapPoint({0.0, 0.0}).status ==
               adaptor::CoordinateMappingStatus::OutsideContent,
           "inverse crop mapping marks source pixels removed by cropping as outside content");
}

void testAffineInverseRoundTrip()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setTargetDimensions(8, 8), "target dimensions configured");
    expect(profile.setAspectRatioPolicy(adaptor::AspectRatioPolicy::Stretch),
           "stretch policy configured");

    const auto result = adaptor::FrameNormalizer::normalize(makeSource(), profile);
    const auto inverse = result.frame.coordinateTransform->inverse();
    expect(inverse.has_value() && inverse->isValid(),
           "invertible affine transform exposes a valid inverse");

    const adaptor::CoordinatePoint original{3.25, 4.5};
    const auto mapped = result.frame.coordinateTransform->mapPoint(original);
    const auto restored = inverse->mapPoint(mapped.point);
    expect(mapped.hasValue && restored.hasValue &&
           std::abs(restored.point.x - original.x) < 1e-9 &&
           std::abs(restored.point.y - original.y) < 1e-9,
           "forward/inverse affine mapping round-trips pixel-edge coordinates");
}

void testRectangleMapsAllCornersAndRejectsInvalidInput()
{
    adaptor::CoordinateTransformV1 transform;
    transform.inputWidth = 10;
    transform.inputHeight = 10;
    transform.outputWidth = 20;
    transform.outputHeight = 20;
    transform.matrix = {2.0, 0.0, 0.0, 0.0, 2.0, 0.0};
    transform.validInputRegion = {0.0, 0.0, 10.0, 10.0};

    const auto rectangle = transform.mapRectangle({1.0, 2.0, 3.0, 4.0});
    expect(rectangle.status == adaptor::CoordinateMappingStatus::Valid &&
           rectangle.hasValue &&
           rectangle.rectangle.x == 2.0 &&
           rectangle.rectangle.y == 4.0 &&
           rectangle.rectangle.width == 6.0 &&
           rectangle.rectangle.height == 8.0,
           "rectangle mapping transforms all four corners");

    const auto nan = transform.mapPoint({
        std::numeric_limits<double>::quiet_NaN(), 1.0});
    expect(nan.status == adaptor::CoordinateMappingStatus::InvalidInput,
           "NaN point coordinates are rejected");

    const auto infiniteRect = transform.mapRectangle({
        0.0, 0.0, std::numeric_limits<double>::infinity(), 1.0});
    expect(infiniteRect.status == adaptor::CoordinateMappingStatus::InvalidInput,
           "infinite rectangle dimensions are rejected");

    transform.matrix[0] = std::numeric_limits<double>::infinity();
    expect(!transform.isValid() &&
           transform.mapPoint({1.0, 1.0}).status ==
               adaptor::CoordinateMappingStatus::InvalidTransform,
           "non-finite affine coefficients invalidate the transform");

    transform.matrix = {1.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    expect(!transform.isValid(),
           "singular affine transforms are rejected");

    transform.matrix = {1.0, 0.25, 0.0, 0.0, 1.0, 0.0};
    transform.validInputRegion = {0.0, 0.0, 10.0, 10.0};
    expect(transform.isValid() && !transform.inverse().has_value(),
           "inverse mapping is withheld when a rectangular valid region cannot represent an affine shear");

    transform.matrix = {1.0e308, 0.0, 0.0, 0.0, 1.0, 0.0};
    transform.inputWidth = 10;
    transform.inputHeight = 10;
    transform.outputWidth = 10;
    transform.outputHeight = 10;
    transform.validInputRegion = {0.0, 0.0, 1.0e-308, 10.0};
    expect(transform.isValid() &&
           transform.mapPoint({2.0, 1.0}).status ==
               adaptor::CoordinateMappingStatus::InvalidTransform,
           "finite coefficients that overflow during mapping are rejected");
}

void testNormalizedFrameRejectsMismatchedCoordinateProvenance()
{
    framecore::SourceDescriptor descriptor;
    descriptor.sourceId = "source://camera";
    descriptor.sourceGeneration = 17;
    descriptor.sourceSessionId = "capture-pipeline:4:17";
    const auto result = adaptor::FrameNormalizer::normalize(
        makeSource(), adaptor::ProcessingProfile{}, descriptor);
    expect(result.succeeded(), "normalization succeeds before provenance mismatch test");

    auto frame = result.frame;
    frame.coordinateTransform->frameSequence += 1;
    expect(!frame.isValid(),
           "NormalizedFrame rejects a transform from a different frame sequence");

    frame = result.frame;
    frame.sourceDescriptor.sourceGeneration = 18;
    expect(!frame.isValid(),
           "NormalizedFrame rejects source-generation provenance mismatch");

    frame = result.frame;
    frame.sourceDescriptor.sourceSessionId = "capture-pipeline:5:17";
    expect(!frame.isValid(),
           "NormalizedFrame rejects source-session identity mismatch");
}

void testSourceGeometryRevisionFlowsIntoAdaptorProvenance()
{
    auto source = makeSource();
    framecore::SourceGeometryV1 geometry;
    geometry.revision = 29;
    geometry.sourceWidth = static_cast<std::uint32_t>(source.image.cols);
    geometry.sourceHeight = static_cast<std::uint32_t>(source.image.rows);
    geometry.space = framecore::SourceGeometrySpace::CameraSensorPixels;
    source.geometry = geometry;

    const auto result = adaptor::FrameNormalizer::normalize(
        source, adaptor::ProcessingProfile{});
    expect(result.succeeded(), "source geometry is accepted by normalization");
    expect(result.frame.sourceGeometry == source.geometry,
           "NormalizedFrame retains the immutable source geometry snapshot");
    expect(result.frame.coordinateTransform->sourceGeometryRevision == 29,
           "coordinate transform is tied to the exact source geometry revision");

    auto stale = result.frame;
    stale.sourceGeometry->revision = 30;
    expect(!stale.isValid(),
           "NormalizedFrame rejects geometry changed after the transform was generated");

    auto invalid = source;
    invalid.geometry->sourceWidth += 1;
    const auto rejected = adaptor::FrameNormalizer::normalize(
        invalid, adaptor::ProcessingProfile{});
    expect(!rejected.succeeded(),
           "normalization rejects source geometry whose dimensions do not match the source frame");
}

void testRectifiedWebcamFrameRetainsProjectiveSourceMapping()
{
    auto source = makeSource();
    framecore::SourceGeometryV1 geometry;
    geometry.revision = 31;
    geometry.sourceWidth = static_cast<std::uint32_t>(source.image.cols);
    geometry.sourceHeight = static_cast<std::uint32_t>(source.image.rows);
    geometry.space = framecore::SourceGeometrySpace::RectifiedFramePixels;
    geometry.rectifiedToSourceAvailable = true;
    geometry.calibrationRevision = 7;
    geometry.rectifiedToSource = {1.0, 0.0, 0.0,
                                  0.0, 1.0, 0.0,
                                  0.0, 0.0, 1.0};
    source.geometry = geometry;

    framecore::SourceDescriptor descriptor;
    descriptor.sourceId = "camera://calibrated-device";
    descriptor.sourceGeneration = 17;
    descriptor.sourceSessionId = "capture-pipeline:17";

    const auto result = adaptor::FrameNormalizer::normalize(
        source, adaptor::ProcessingProfile{}, descriptor);
    expect(result.succeeded(), "rectified webcam frame normalizes with its projective stage");
    expect(result.frame.coordinateTransform->toSpace ==
               adaptor::CoordinateSpace::RectifiedFramePixels,
           "affine normalization terminates in the rectified frame coordinate space");
    expect(result.frame.projectiveTransform.has_value() &&
           result.frame.projectiveTransform->isValid() &&
           result.frame.projectiveTransform->fromSpace ==
               adaptor::CoordinateSpace::RectifiedFramePixels &&
           result.frame.projectiveTransform->toSpace ==
               adaptor::CoordinateSpace::CameraSensorPixels,
           "projective stage maps rectified pixels back to camera sensor pixels");
    expect(result.frame.projectiveTransform->calibrationId == descriptor.sourceId &&
           result.frame.projectiveTransform->calibrationRevision == 7 &&
           result.frame.projectiveTransform->sourceGeometryRevision == 31,
           "projective mapping retains calibration and geometry provenance");

    auto stale = result.frame;
    stale.sourceGeometry->calibrationRevision = 8;
    expect(!stale.isValid(),
           "NormalizedFrame rejects a projective mapping from an older calibration revision");

    auto copied = result.frame;
    expect(copied.projectiveTransform.has_value() &&
           copied.projectiveTransform->matrix == result.frame.projectiveTransform->matrix &&
           copied.projectiveTransform->calibrationRevision == 7,
           "copying NormalizedFrame preserves the projective transform");
}

void testInvalidSourceIsRejected()
{
    framecore::StandardFrame invalid;
    const auto result = adaptor::FrameNormalizer::normalize(
        invalid, adaptor::ProcessingProfile{});
    expect(!result.succeeded(), "empty source is rejected");
    expect(!result.errors.empty(), "invalid source returns an explanatory error");
}

void testNormalizedFrameCopyOwnsIndependentPixels()
{
    const auto result = adaptor::FrameNormalizer::normalize(
        makeSource(), adaptor::ProcessingProfile{});
    expect(result.succeeded(), "source frame normalized before copy test");

    adaptor::NormalizedFrame copy = result.frame;
    copy.image.at<cv::Vec3b>(0, 0) = cv::Vec3b(1, 2, 3);

    expect(result.frame.image.at<cv::Vec3b>(0, 0) == cv::Vec3b(10, 20, 30),
           "copying NormalizedFrame creates independent pixel storage");
}

} // namespace

int main()
{
    testDefaultProfilePreservesBgrFrame();
    testSourceDescriptorIsPreserved();
    testStretchResizesToExactDimensions();
    testPreserveFitsAndPads();
    testCropFillsTargetWithoutPadding();
    testAffineInverseRoundTrip();
    testRectangleMapsAllCornersAndRejectsInvalidInput();
    testNormalizedFrameRejectsMismatchedCoordinateProvenance();
    testSourceGeometryRevisionFlowsIntoAdaptorProvenance();
    testRectifiedWebcamFrameRetainsProjectiveSourceMapping();
    testInvalidSourceIsRejected();
    testNormalizedFrameCopyOwnsIndependentPixels();

    std::cout << "All FrameNormalizer tests passed.\n";
    return EXIT_SUCCESS;
}

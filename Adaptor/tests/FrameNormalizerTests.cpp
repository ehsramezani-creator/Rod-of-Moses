#include "Adaptor/FrameNormalizer.h"

#include <opencv2/core.hpp>

#include <cstdlib>
#include <iostream>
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

    adaptor::NormalizedFrame copy = result.frame;
    expect(copy.sourceDescriptor.sourceId == descriptor.sourceId &&
           copy.sourceDescriptor.backendId == descriptor.backendId,
           "copying NormalizedFrame preserves source descriptor");
    expect(copy.mediaTimestamp == result.frame.mediaTimestamp,
           "copying NormalizedFrame preserves media timestamp metadata");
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
}

void testRgbConversion()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setPixelFormat(adaptor::PixelFormat::RGB8), "RGB format configured");
    expect(profile.setColorSpace(adaptor::ColorSpace::RGB), "RGB color space configured");

    const auto result = adaptor::FrameNormalizer::normalize(makeSource(), profile);
    expect(result.succeeded(), "RGB conversion succeeds");
    expect(result.frame.image.type() == CV_8UC3, "RGB output has three channels");
    expect(result.frame.image.at<cv::Vec3b>(0, 0) == cv::Vec3b(30, 20, 10),
           "RGB conversion swaps red and blue channels");
}

void testGrayConversion()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setPixelFormat(adaptor::PixelFormat::GRAY8), "gray format configured");
    expect(profile.setColorSpace(adaptor::ColorSpace::Gray), "gray color space configured");

    const auto result = adaptor::FrameNormalizer::normalize(makeSource(), profile);
    expect(result.succeeded(), "gray conversion succeeds");
    expect(result.frame.image.type() == CV_8UC1, "gray output has one channel");
}

void testBgraConversionAddsOpaqueAlpha()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setPixelFormat(adaptor::PixelFormat::BGRA8), "BGRA format configured");

    const auto result = adaptor::FrameNormalizer::normalize(makeSource(), profile);
    expect(result.succeeded(), "BGRA conversion succeeds");
    expect(result.frame.image.type() == CV_8UC4, "BGRA output has four channels");
    expect(result.frame.image.at<cv::Vec4b>(0, 0) == cv::Vec4b(10, 20, 30, 255),
           "BGRA conversion adds fully opaque alpha");
}

void testHsvConversion()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setPixelFormat(adaptor::PixelFormat::HSV8), "HSV8 format configured");
    expect(profile.setColorSpace(adaptor::ColorSpace::HSV), "HSV color space configured");

    const auto result = adaptor::FrameNormalizer::normalize(makeSource(), profile);
    expect(result.succeeded(), "HSV conversion succeeds");
    expect(result.frame.image.type() == CV_8UC3, "HSV8 output has three channels");
    expect(result.frame.pixelFormat == adaptor::PixelFormat::HSV8,
           "HSV8 storage format is explicit");
}

void testIncompatibleFormatAndColorSpaceIsRejected()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setPixelFormat(adaptor::PixelFormat::RGB8), "RGB format configured");
    expect(!profile.setColorSpace(adaptor::ColorSpace::HSV) || !profile.isValid(),
           "RGB8 and HSV is an invalid combination");
    const auto result = adaptor::FrameNormalizer::normalize(makeSource(), profile);
    expect(!result.succeeded(), "normalizer rejects incompatible profile");
    expect(!result.errors.empty(), "invalid profile returns an explanatory error");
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
    testRgbConversion();
    testGrayConversion();
    testBgraConversionAddsOpaqueAlpha();
    testHsvConversion();
    testIncompatibleFormatAndColorSpaceIsRejected();
    testInvalidSourceIsRejected();
    testNormalizedFrameCopyOwnsIndependentPixels();

    std::cout << "All FrameNormalizer tests passed.\n";
    return EXIT_SUCCESS;
}

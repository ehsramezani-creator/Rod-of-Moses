#include "Adaptor/ProcessingProfile.h"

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

void testDefaultValues()
{
    const adaptor::ProcessingProfile profile;

    expect(profile.targetWidth() == 0, "default target width is zero");
    expect(profile.targetHeight() == 0, "default target height is zero");
    expect(profile.targetFps() == 0.0, "default target FPS is zero");
    expect(
        profile.aspectRatioPolicy() == adaptor::AspectRatioPolicy::Preserve,
        "default aspect ratio policy is Preserve");
    expect(
        profile.frameSelectionPolicy() == adaptor::FrameSelectionPolicy::Latest,
        "default frame selection policy is Latest");
    expect(
        profile.pixelFormat() == adaptor::PixelFormat::BGR8,
        "default pixel format is BGR8");
    expect(
        profile.colorSpace() == adaptor::ColorSpace::BGR,
        "default color space is BGR");
    expect(
        profile.interpolationMethod() == adaptor::InterpolationMethod::Linear,
        "default interpolation method is Linear");
    expect(profile.isValid(), "default profile is valid");
    expect(profile.validate().empty(), "default profile has no validation errors");
}

void testValidTargetDimensions()
{
    adaptor::ProcessingProfile profile;

    expect(profile.setTargetDimensions(0, 0), "0x0 dimensions are accepted");
    expect(profile.targetWidth() == 0, "0x0 width is stored");
    expect(profile.targetHeight() == 0, "0x0 height is stored");

    expect(
        profile.setTargetDimensions(1280, 720),
        "positive fixed dimensions are accepted");
    expect(profile.targetWidth() == 1280, "fixed width is stored");
    expect(profile.targetHeight() == 720, "fixed height is stored");
    expect(profile.isValid(), "profile with fixed dimensions is valid");
}

void testInvalidTargetDimensionsPreservePreviousValues()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setTargetDimensions(1920, 1080), "initial dimensions are accepted");

    expect(!profile.setTargetDimensions(0, 720), "zero width with positive height is rejected");
    expect(!profile.setTargetDimensions(1280, 0), "positive width with zero height is rejected");
    expect(!profile.setTargetDimensions(-1, 720), "negative width is rejected");
    expect(!profile.setTargetDimensions(1280, -1), "negative height is rejected");
    expect(!profile.setTargetDimensions(-1, -1), "two negative dimensions are rejected");

    expect(profile.targetWidth() == 1920, "rejected dimensions preserve previous width");
    expect(profile.targetHeight() == 1080, "rejected dimensions preserve previous height");
    expect(profile.isValid(), "profile remains valid after rejected dimensions");
}

void testTargetFpsValidation()
{
    adaptor::ProcessingProfile profile;

    expect(profile.setTargetFps(0.0), "zero FPS is accepted");
    expect(profile.targetFps() == 0.0, "zero FPS is stored");

    expect(profile.setTargetFps(29.97), "positive fractional FPS is accepted");
    expect(std::abs(profile.targetFps() - 29.97) < 0.000001, "positive FPS is stored");

    expect(!profile.setTargetFps(-1.0), "negative FPS is rejected");
    expect(
        !profile.setTargetFps(std::numeric_limits<double>::quiet_NaN()),
        "NaN FPS is rejected");
    expect(
        !profile.setTargetFps(std::numeric_limits<double>::infinity()),
        "positive infinite FPS is rejected");
    expect(
        !profile.setTargetFps(-std::numeric_limits<double>::infinity()),
        "negative infinite FPS is rejected");

    expect(
        std::abs(profile.targetFps() - 29.97) < 0.000001,
        "rejected FPS values preserve the previous value");
    expect(profile.isValid(), "profile remains valid after rejected FPS values");
}

void testEnumSettersAndInvalidValues()
{
    adaptor::ProcessingProfile profile;

    expect(
        profile.setAspectRatioPolicy(adaptor::AspectRatioPolicy::Crop),
        "Crop aspect policy is accepted");
    expect(
        !profile.setAspectRatioPolicy(static_cast<adaptor::AspectRatioPolicy>(999)),
        "invalid aspect policy is rejected");
    expect(
        profile.aspectRatioPolicy() == adaptor::AspectRatioPolicy::Crop,
        "invalid aspect policy preserves previous value");

    expect(
        profile.setFrameSelectionPolicy(adaptor::FrameSelectionPolicy::FixedInterval),
        "FixedInterval frame policy is accepted");
    expect(
        !profile.setFrameSelectionPolicy(static_cast<adaptor::FrameSelectionPolicy>(999)),
        "invalid frame selection policy is rejected");
    expect(
        profile.frameSelectionPolicy() == adaptor::FrameSelectionPolicy::FixedInterval,
        "invalid frame policy preserves previous value");

    expect(profile.setPixelFormat(adaptor::PixelFormat::RGB8), "RGB8 is accepted");
    expect(
        !profile.setPixelFormat(static_cast<adaptor::PixelFormat>(999)),
        "invalid pixel format is rejected");
    expect(
        profile.pixelFormat() == adaptor::PixelFormat::RGB8,
        "invalid pixel format preserves previous value");

    expect(profile.setColorSpace(adaptor::ColorSpace::RGB), "RGB color space is accepted");
    expect(
        !profile.setColorSpace(static_cast<adaptor::ColorSpace>(999)),
        "invalid color space is rejected");
    expect(
        profile.colorSpace() == adaptor::ColorSpace::RGB,
        "invalid color space preserves previous value");

    expect(
        profile.setInterpolationMethod(adaptor::InterpolationMethod::Lanczos4),
        "Lanczos4 interpolation is accepted");
    expect(
        !profile.setInterpolationMethod(static_cast<adaptor::InterpolationMethod>(999)),
        "invalid interpolation method is rejected");
    expect(
        profile.interpolationMethod() == adaptor::InterpolationMethod::Lanczos4,
        "invalid interpolation method preserves previous value");

    expect(profile.isValid(), "profile remains valid after rejected enum values");
}

void testAllInitialEnumValuesAreAccepted()
{
    adaptor::ProcessingProfile profile;

    expect(profile.setAspectRatioPolicy(adaptor::AspectRatioPolicy::Preserve), "Preserve is accepted");
    expect(profile.setAspectRatioPolicy(adaptor::AspectRatioPolicy::Crop), "Crop is accepted");
    expect(profile.setAspectRatioPolicy(adaptor::AspectRatioPolicy::Stretch), "Stretch is accepted");

    expect(profile.setFrameSelectionPolicy(adaptor::FrameSelectionPolicy::Drop), "Drop is accepted");
    expect(profile.setFrameSelectionPolicy(adaptor::FrameSelectionPolicy::Latest), "Latest is accepted");
    expect(
        profile.setFrameSelectionPolicy(adaptor::FrameSelectionPolicy::FixedInterval),
        "FixedInterval is accepted");

    expect(profile.setPixelFormat(adaptor::PixelFormat::BGR8), "BGR8 is accepted");
    expect(profile.setPixelFormat(adaptor::PixelFormat::RGB8), "RGB8 is accepted");
    expect(profile.setPixelFormat(adaptor::PixelFormat::GRAY8), "GRAY8 is accepted");
    expect(profile.setPixelFormat(adaptor::PixelFormat::BGRA8), "BGRA8 is accepted");

    expect(profile.setColorSpace(adaptor::ColorSpace::BGR), "BGR is accepted");
    expect(profile.setColorSpace(adaptor::ColorSpace::RGB), "RGB is accepted");
    expect(profile.setColorSpace(adaptor::ColorSpace::Gray), "Gray is accepted");
    expect(profile.setColorSpace(adaptor::ColorSpace::HSV), "HSV is accepted");

    expect(
        profile.setInterpolationMethod(adaptor::InterpolationMethod::Nearest),
        "Nearest interpolation is accepted");
    expect(
        profile.setInterpolationMethod(adaptor::InterpolationMethod::Linear),
        "Linear interpolation is accepted");
    expect(
        profile.setInterpolationMethod(adaptor::InterpolationMethod::Cubic),
        "Cubic interpolation is accepted");
    expect(
        profile.setInterpolationMethod(adaptor::InterpolationMethod::Area),
        "Area interpolation is accepted");
    expect(
        profile.setInterpolationMethod(adaptor::InterpolationMethod::Lanczos4),
        "Lanczos4 interpolation is accepted");
}

} // namespace

int main()
{
    testDefaultValues();
    testValidTargetDimensions();
    testInvalidTargetDimensionsPreservePreviousValues();
    testTargetFpsValidation();
    testEnumSettersAndInvalidValues();
    testAllInitialEnumValuesAreAccepted();

    std::cout << "All ProcessingProfile tests passed.\n";
    return EXIT_SUCCESS;
}

#include "Adaptor/ProfileValidator.h"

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

adaptor::SourceFrameInfo makeSource()
{
    adaptor::SourceFrameInfo source;
    source.width = 1920;
    source.height = 1080;
    source.nominalFps = 30.0;
    source.pixelFormat = adaptor::PixelFormat::BGR8;
    source.colorSpace = adaptor::ColorSpace::BGR;
    source.contiguousMemory = true;
    source.frameAvailable = true;
    return source;
}

void testDefaultProfileUsesSourceDimensionsAndFps()
{
    const adaptor::ProcessingProfile profile;
    const adaptor::AlgorithmInputSpec spec;
    const auto result = adaptor::ProfileValidator::validate(profile, spec, makeSource());

    expect(result.isCompatible(), "default profile accepts a valid source");
}

void testPreservedSourceDimensionsAreChecked()
{
    adaptor::AlgorithmInputSpec spec;
    expect(spec.setMinimumDimensions(1280, 720), "minimum dimensions configured");

    auto source = makeSource();
    source.width = 640;
    source.height = 480;

    const auto result = adaptor::ProfileValidator::validate(
        adaptor::ProcessingProfile{}, spec, source);

    expect(!result.isCompatible(), "preserved source dimensions can violate algorithm limits");
}

void testExplicitProfileDimensionsOverrideSourceDimensions()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setTargetDimensions(1280, 720), "target dimensions configured");

    adaptor::AlgorithmInputSpec spec;
    expect(spec.setMinimumDimensions(1280, 720), "minimum dimensions configured");
    expect(spec.setMaximumDimensions(1280, 720), "maximum dimensions configured");

    auto source = makeSource();
    source.width = 640;
    source.height = 480;

    const auto result = adaptor::ProfileValidator::validate(profile, spec, source);
    expect(result.isCompatible(), "explicit target dimensions are used instead of source dimensions");
}

void testRequestedCapCannotExceedSourceCapability()
{
    adaptor::AlgorithmInputSpec spec;
    expect(spec.setMinimumFps(25.0), "minimum FPS configured");

    auto source = makeSource();
    source.nominalFps = 20.0;

    adaptor::ProcessingProfile profile;
    expect(profile.setTargetFps(30.0), "requested delivery cap configured");

    const auto insufficientSource = adaptor::ProfileValidator::validate(profile, spec, source);
    expect(!insufficientSource.isCompatible(),
           "a 30 FPS request cannot make a 20 FPS source satisfy a 25 FPS minimum");

    source.nominalFps = 60.0;
    const auto capableSource = adaptor::ProfileValidator::validate(profile, spec, source);
    expect(capableSource.isCompatible(),
           "a 60 FPS source capped at 30 FPS satisfies a 25 FPS minimum");
}

void testUnknownSourceFpsCannotSatisfyMinimum()
{
    adaptor::AlgorithmInputSpec spec;
    expect(spec.setMinimumFps(15.0), "minimum FPS configured");

    auto source = makeSource();
    source.nominalFps = 0.0;

    const auto result = adaptor::ProfileValidator::validate(
        adaptor::ProcessingProfile{}, spec, source);
    expect(!result.isCompatible(), "unknown source FPS cannot satisfy a minimum FPS requirement");

    adaptor::ProcessingProfile cappedProfile;
    expect(cappedProfile.setTargetFps(30.0), "requested delivery cap configured");
    const auto cappedResult = adaptor::ProfileValidator::validate(
        cappedProfile, spec, source);
    expect(!cappedResult.isCompatible(),
           "a requested cap cannot prove unknown source capability meets a minimum"); 
}

void testUnknownSourceFpsCannotSatisfyMaximumConstraint()
{
    adaptor::AlgorithmInputSpec spec;
    expect(spec.setMaximumFps(60.0), "maximum FPS configured");

    auto source = makeSource();
    source.nominalFps = 0.0;

    const auto result = adaptor::ProfileValidator::validate(
        adaptor::ProcessingProfile{}, spec, source);
    expect(!result.isCompatible(), "unknown preserved FPS cannot be checked against a maximum FPS");
}

void testPixelFormatAndColorSpaceConstraints()
{
    adaptor::AlgorithmInputSpec spec;
    expect(spec.setAcceptedPixelFormats({adaptor::PixelFormat::GRAY8}),
           "accepted format configured");
    expect(spec.setAcceptedColorSpaces({adaptor::ColorSpace::Gray}),
           "accepted color space configured");

    const auto result = adaptor::ProfileValidator::validate(
        adaptor::ProcessingProfile{}, spec, makeSource());

    expect(!result.isCompatible(), "profile output format and color space must be accepted");
}

void testHsvProfileIsAcceptedByDefaultAlgorithmSpec()
{
    adaptor::ProcessingProfile profile;
    expect(profile.setPixelFormat(adaptor::PixelFormat::HSV8), "HSV8 format configured");
    expect(profile.setColorSpace(adaptor::ColorSpace::HSV), "HSV color space configured");

    const auto result = adaptor::ProfileValidator::validate(
        profile, adaptor::AlgorithmInputSpec{}, makeSource());

    expect(result.isCompatible(),
           "default algorithm input specification accepts HSV8/HSV output");
}

void testAspectRatioConstraints()
{
    adaptor::AlgorithmInputSpec spec;
    expect(spec.setMinimumAspectRatio(1.5), "minimum ratio configured");
    expect(spec.setMaximumAspectRatio(1.8), "maximum ratio configured");

    auto source = makeSource();
    source.width = 4;
    source.height = 3;

    const auto result = adaptor::ProfileValidator::validate(
        adaptor::ProcessingProfile{}, spec, source);

    expect(!result.isCompatible(), "effective output aspect ratio is checked");
}

void testContiguousMemoryRequirement()
{
    adaptor::AlgorithmInputSpec spec;
    spec.setRequiresContiguousMemory(true);

    auto source = makeSource();
    source.contiguousMemory = false;

    const auto result = adaptor::ProfileValidator::validate(
        adaptor::ProcessingProfile{}, spec, source);

    expect(!result.isCompatible(), "non-contiguous source is rejected when contiguity is required");
}

void testMissingOrInvalidSourceIsRejected()
{
    auto source = makeSource();
    source.frameAvailable = false;

    const auto result = adaptor::ProfileValidator::validate(
        adaptor::ProcessingProfile{}, adaptor::AlgorithmInputSpec{}, source);

    expect(!result.isCompatible(), "missing source frame is rejected");

    source = makeSource();
    source.width = 0;

    const auto invalidDimensions = adaptor::ProfileValidator::validate(
        adaptor::ProcessingProfile{}, adaptor::AlgorithmInputSpec{}, source);

    expect(!invalidDimensions.isCompatible(), "invalid source dimensions are rejected");
}

} // namespace

int main()
{
    testDefaultProfileUsesSourceDimensionsAndFps();
    testPreservedSourceDimensionsAreChecked();
    testExplicitProfileDimensionsOverrideSourceDimensions();
    testRequestedCapCannotExceedSourceCapability();
    testUnknownSourceFpsCannotSatisfyMinimum();
    testUnknownSourceFpsCannotSatisfyMaximumConstraint();
    testPixelFormatAndColorSpaceConstraints();
    testHsvProfileIsAcceptedByDefaultAlgorithmSpec();
    testAspectRatioConstraints();
    testContiguousMemoryRequirement();
    testMissingOrInvalidSourceIsRejected();

    std::cout << "All ProfileValidator tests passed.\n";
    return EXIT_SUCCESS;
}

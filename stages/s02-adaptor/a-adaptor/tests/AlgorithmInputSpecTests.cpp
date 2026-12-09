#include "Adaptor/AlgorithmInputSpec.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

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

void testDefaults()
{
    const adaptor::AlgorithmInputSpec spec;

    expect(spec.minimumWidth() == 0 && spec.minimumHeight() == 0,
           "minimum dimensions are unbounded by default");
    expect(spec.maximumWidth() == 0 && spec.maximumHeight() == 0,
           "maximum dimensions are unbounded by default");
    expect(spec.minimumAspectRatio() == 0.0 && spec.maximumAspectRatio() == 0.0,
           "aspect ratio bounds are unbounded by default");
    expect(spec.minimumFps() == 0.0 && spec.maximumFps() == 0.0,
           "FPS bounds are unbounded by default");
    expect(spec.acceptedPixelFormats().size() == 5,
           "all supported pixel formats are accepted by default");
    expect(std::find(spec.acceptedPixelFormats().begin(),
                     spec.acceptedPixelFormats().end(),
                     adaptor::PixelFormat::HSV8) != spec.acceptedPixelFormats().end(),
           "HSV8 is accepted by default");
    expect(spec.acceptedColorSpaces().size() == 4,
           "all supported color spaces are accepted by default");
    expect(!spec.requiresContiguousMemory(),
           "contiguous memory is not required by default");
    expect(spec.isValid(), "default specification is valid");
}

void testDimensionConstraints()
{
    adaptor::AlgorithmInputSpec spec;

    expect(spec.setMinimumDimensions(640, 480), "minimum dimensions accepted");
    expect(spec.setMaximumDimensions(1920, 1080), "maximum dimensions accepted");
    expect(spec.minimumWidth() == 640 && spec.minimumHeight() == 480,
           "minimum dimensions stored");
    expect(spec.maximumWidth() == 1920 && spec.maximumHeight() == 1080,
           "maximum dimensions stored");
    expect(spec.isValid(), "ordered dimension bounds are valid");

    expect(!spec.setMinimumDimensions(0, 480), "partial zero minimum rejected");
    expect(!spec.setMaximumDimensions(-1, 1080), "negative maximum rejected");
    expect(spec.minimumWidth() == 640 && spec.minimumHeight() == 480,
           "rejected minimum preserves previous values");
    expect(spec.maximumWidth() == 1920 && spec.maximumHeight() == 1080,
           "rejected maximum preserves previous values");

    expect(spec.setMinimumDimensions(2000, 1200),
           "individually valid but conflicting minimum can be stored");
    expect(!spec.isValid(), "conflicting dimension bounds fail validation");
}

void testAspectRatioConstraints()
{
    adaptor::AlgorithmInputSpec spec;

    expect(spec.setMinimumAspectRatio(4.0 / 3.0), "minimum ratio accepted");
    expect(spec.setMaximumAspectRatio(16.0 / 9.0), "maximum ratio accepted");
    expect(spec.isValid(), "ordered aspect ratio bounds are valid");

    expect(!spec.setMinimumAspectRatio(-1.0), "negative minimum ratio rejected");
    expect(!spec.setMaximumAspectRatio(std::numeric_limits<double>::infinity()),
           "infinite maximum ratio rejected");
    expect(std::abs(spec.minimumAspectRatio() - (4.0 / 3.0)) < 1e-9,
           "rejected ratio preserves previous value");

    expect(spec.setMinimumAspectRatio(2.0), "new minimum ratio accepted");
    expect(!spec.isValid(), "conflicting aspect ratio bounds fail validation");
}

void testAcceptedFormatsAndColorSpaces()
{
    adaptor::AlgorithmInputSpec spec;

    expect(spec.setAcceptedPixelFormats({adaptor::PixelFormat::BGR8,
                                         adaptor::PixelFormat::GRAY8}),
           "supported pixel format subset accepted");
    expect(spec.acceptedPixelFormats().size() == 2,
           "pixel format subset stored");
    expect(!spec.setAcceptedPixelFormats({}),
           "empty pixel format list rejected");
    expect(!spec.setAcceptedPixelFormats(
               {static_cast<adaptor::PixelFormat>(999)}),
           "unsupported pixel format rejected");
    expect(spec.acceptedPixelFormats().size() == 2,
           "rejected pixel format list preserves previous values");

    expect(spec.setAcceptedColorSpaces({adaptor::ColorSpace::RGB,
                                        adaptor::ColorSpace::HSV}),
           "supported color space subset accepted");
    expect(!spec.setAcceptedColorSpaces({}),
           "empty color space list rejected");
    expect(!spec.setAcceptedColorSpaces(
               {static_cast<adaptor::ColorSpace>(999)}),
           "unsupported color space rejected");
    expect(spec.acceptedColorSpaces().size() == 2,
           "rejected color space list preserves previous values");
}

void testFpsConstraints()
{
    adaptor::AlgorithmInputSpec spec;

    expect(spec.setMinimumFps(15.0), "minimum FPS accepted");
    expect(spec.setMaximumFps(60.0), "maximum FPS accepted");
    expect(spec.isValid(), "ordered FPS bounds are valid");

    expect(!spec.setMinimumFps(-1.0), "negative minimum FPS rejected");
    expect(!spec.setMaximumFps(std::numeric_limits<double>::quiet_NaN()),
           "NaN maximum FPS rejected");
    expect(spec.minimumFps() == 15.0 && spec.maximumFps() == 60.0,
           "rejected FPS values preserve previous values");

    expect(spec.setMinimumFps(90.0), "new minimum FPS accepted");
    expect(!spec.isValid(), "conflicting FPS bounds fail validation");
}

void testContiguousMemoryRequirement()
{
    adaptor::AlgorithmInputSpec spec;

    spec.setRequiresContiguousMemory(true);
    expect(spec.requiresContiguousMemory(), "contiguous memory requirement enabled");

    spec.setRequiresContiguousMemory(false);
    expect(!spec.requiresContiguousMemory(), "contiguous memory requirement disabled");
}

} // namespace

int main()
{
    testDefaults();
    testDimensionConstraints();
    testAspectRatioConstraints();
    testAcceptedFormatsAndColorSpaces();
    testFpsConstraints();
    testContiguousMemoryRequirement();

    std::cout << "All AlgorithmInputSpec tests passed.\n";
    return EXIT_SUCCESS;
}

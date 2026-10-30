#pragma once

#include <string>
#include <vector>

namespace adaptor
{

enum class AspectRatioPolicy
{
    Preserve,
    Crop,
    Stretch
};

enum class FrameSelectionPolicy
{
    Drop,
    Latest,
    FixedInterval
};

enum class PixelFormat
{
    BGR8,
    RGB8,
    GRAY8,
    BGRA8,
    HSV8
};

enum class ColorSpace
{
    BGR,
    RGB,
    Gray,
    HSV
};

enum class InterpolationMethod
{
    Nearest,
    Linear,
    Cubic,
    Area,
    Lanczos4
};

// Stores the requested characteristics of frames supplied to a processing
// algorithm. This class validates configuration only; it does not transform
// images or depend on Qt, OpenCV, capture sources, or processing algorithms.
class ProcessingProfile final
{
public:
    ProcessingProfile() = default;

    int targetWidth() const noexcept;
    int targetHeight() const noexcept;
    double targetFps() const noexcept;

    AspectRatioPolicy aspectRatioPolicy() const noexcept;
    FrameSelectionPolicy frameSelectionPolicy() const noexcept;
    PixelFormat pixelFormat() const noexcept;
    ColorSpace colorSpace() const noexcept;
    InterpolationMethod interpolationMethod() const noexcept;

    // Dimensions must be either 0x0 (preserve input dimensions) or both
    // strictly positive. Invalid pairs leave the previous values unchanged.
    bool setTargetDimensions(int width, int height) noexcept;

    // Zero means that this profile does not configure an output FPS limit.
    // Values must be finite and non-negative.
    bool setTargetFps(double fps) noexcept;

    bool setAspectRatioPolicy(AspectRatioPolicy policy) noexcept;
    bool setFrameSelectionPolicy(FrameSelectionPolicy policy) noexcept;
    bool setPixelFormat(PixelFormat format) noexcept;
    bool setColorSpace(ColorSpace colorSpace) noexcept;
    bool setInterpolationMethod(InterpolationMethod method) noexcept;

    bool isValid() const;
    std::vector<std::string> validate() const;

private:
    int targetWidth_ = 0;
    int targetHeight_ = 0;
    double targetFps_ = 0.0;

    AspectRatioPolicy aspectRatioPolicy_ = AspectRatioPolicy::Preserve;
    FrameSelectionPolicy frameSelectionPolicy_ = FrameSelectionPolicy::Latest;
    PixelFormat pixelFormat_ = PixelFormat::BGR8;
    ColorSpace colorSpace_ = ColorSpace::BGR;
    InterpolationMethod interpolationMethod_ = InterpolationMethod::Linear;
};

} // namespace adaptor

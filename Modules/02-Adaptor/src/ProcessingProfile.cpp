#include "Adaptor/ProcessingProfile.h"

#include <cmath>

namespace adaptor
{
namespace
{

bool isSupported(AspectRatioPolicy policy) noexcept
{
    switch (policy)
    {
    case AspectRatioPolicy::Preserve:
    case AspectRatioPolicy::Crop:
    case AspectRatioPolicy::Stretch:
        return true;
    }

    return false;
}

bool isSupported(FrameSelectionPolicy policy) noexcept
{
    switch (policy)
    {
    case FrameSelectionPolicy::Drop:
    case FrameSelectionPolicy::Latest:
    case FrameSelectionPolicy::FixedInterval:
        return true;
    }

    return false;
}

bool isSupported(PixelFormat format) noexcept
{
    switch (format)
    {
    case PixelFormat::BGR8:
    case PixelFormat::RGB8:
    case PixelFormat::GRAY8:
    case PixelFormat::BGRA8:
    case PixelFormat::HSV8:
        return true;
    }

    return false;
}

bool isSupported(ColorSpace colorSpace) noexcept
{
    switch (colorSpace)
    {
    case ColorSpace::BGR:
    case ColorSpace::RGB:
    case ColorSpace::Gray:
    case ColorSpace::HSV:
        return true;
    }

    return false;
}

bool isSupported(InterpolationMethod method) noexcept
{
    switch (method)
    {
    case InterpolationMethod::Nearest:
    case InterpolationMethod::Linear:
    case InterpolationMethod::Cubic:
    case InterpolationMethod::Area:
    case InterpolationMethod::Lanczos4:
        return true;
    }

    return false;
}

} // namespace

int ProcessingProfile::targetWidth() const noexcept
{
    return targetWidth_;
}

int ProcessingProfile::targetHeight() const noexcept
{
    return targetHeight_;
}

double ProcessingProfile::targetFps() const noexcept
{
    return targetFps_;
}

AspectRatioPolicy ProcessingProfile::aspectRatioPolicy() const noexcept
{
    return aspectRatioPolicy_;
}

FrameSelectionPolicy ProcessingProfile::frameSelectionPolicy() const noexcept
{
    return frameSelectionPolicy_;
}

PixelFormat ProcessingProfile::pixelFormat() const noexcept
{
    return pixelFormat_;
}

ColorSpace ProcessingProfile::colorSpace() const noexcept
{
    return colorSpace_;
}

InterpolationMethod ProcessingProfile::interpolationMethod() const noexcept
{
    return interpolationMethod_;
}

bool ProcessingProfile::setTargetDimensions(int width, int height) noexcept
{
    const bool preserveInputDimensions = width == 0 && height == 0;
    const bool fixedDimensions = width > 0 && height > 0;

    if (!preserveInputDimensions && !fixedDimensions)
        return false;

    targetWidth_ = width;
    targetHeight_ = height;
    return true;
}

bool ProcessingProfile::setTargetFps(double fps) noexcept
{
    if (!std::isfinite(fps) || fps < 0.0)
        return false;

    targetFps_ = fps;
    return true;
}

bool ProcessingProfile::setAspectRatioPolicy(AspectRatioPolicy policy) noexcept
{
    if (!isSupported(policy))
        return false;

    aspectRatioPolicy_ = policy;
    return true;
}

bool ProcessingProfile::setFrameSelectionPolicy(FrameSelectionPolicy policy) noexcept
{
    if (!isSupported(policy))
        return false;

    frameSelectionPolicy_ = policy;
    return true;
}

bool ProcessingProfile::setPixelFormat(PixelFormat format) noexcept
{
    if (!isSupported(format))
        return false;

    pixelFormat_ = format;
    return true;
}

bool ProcessingProfile::setColorSpace(ColorSpace colorSpace) noexcept
{
    if (!isSupported(colorSpace))
        return false;

    colorSpace_ = colorSpace;
    return true;
}

bool ProcessingProfile::setInterpolationMethod(InterpolationMethod method) noexcept
{
    if (!isSupported(method))
        return false;

    interpolationMethod_ = method;
    return true;
}

bool ProcessingProfile::isValid() const
{
    return validate().empty();
}

std::vector<std::string> ProcessingProfile::validate() const
{
    std::vector<std::string> errors;

    const bool preserveInputDimensions =
        targetWidth_ == 0 && targetHeight_ == 0;
    const bool fixedDimensions =
        targetWidth_ > 0 && targetHeight_ > 0;

    if (!preserveInputDimensions && !fixedDimensions)
    {
        errors.emplace_back(
            "Target dimensions must be 0x0 or both width and height must be positive.");
    }

    if (!std::isfinite(targetFps_) || targetFps_ < 0.0)
        errors.emplace_back("Target FPS must be finite and non-negative.");

    if (!isSupported(aspectRatioPolicy_))
        errors.emplace_back("Aspect ratio policy has an unsupported value.");

    if (!isSupported(frameSelectionPolicy_))
        errors.emplace_back("Frame selection policy has an unsupported value.");

    if (!isSupported(pixelFormat_))
        errors.emplace_back("Pixel format has an unsupported value.");

    if (!isSupported(colorSpace_))
        errors.emplace_back("Color space has an unsupported value.");

    if (!isSupported(interpolationMethod_))
        errors.emplace_back("Interpolation method has an unsupported value.");

    const bool validFormatColorPair =
        (pixelFormat_ == PixelFormat::BGR8 && colorSpace_ == ColorSpace::BGR) ||
        (pixelFormat_ == PixelFormat::RGB8 && colorSpace_ == ColorSpace::RGB) ||
        (pixelFormat_ == PixelFormat::GRAY8 && colorSpace_ == ColorSpace::Gray) ||
        (pixelFormat_ == PixelFormat::BGRA8 && colorSpace_ == ColorSpace::BGR) ||
        (pixelFormat_ == PixelFormat::HSV8 && colorSpace_ == ColorSpace::HSV);
    if (isSupported(pixelFormat_) && isSupported(colorSpace_) && !validFormatColorPair)
        errors.emplace_back("Pixel format and color space combination is not supported.");

    return errors;
}

} // namespace adaptor

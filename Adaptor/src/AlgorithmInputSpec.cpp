#include "Adaptor/AlgorithmInputSpec.h"

#include <algorithm>
#include <cmath>

namespace adaptor
{
namespace
{

bool isValidDimensions(int width, int height) noexcept
{
    return (width == 0 && height == 0) || (width > 0 && height > 0);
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

template <typename T, typename Predicate>
bool isValidAcceptedValues(const std::vector<T>& values, Predicate predicate)
{
    if (values.empty())
        return false;

    return std::all_of(values.begin(), values.end(), predicate);
}

} // namespace

int AlgorithmInputSpec::minimumWidth() const noexcept
{
    return minimumWidth_;
}

int AlgorithmInputSpec::minimumHeight() const noexcept
{
    return minimumHeight_;
}

int AlgorithmInputSpec::maximumWidth() const noexcept
{
    return maximumWidth_;
}

int AlgorithmInputSpec::maximumHeight() const noexcept
{
    return maximumHeight_;
}

bool AlgorithmInputSpec::setMinimumDimensions(int width, int height) noexcept
{
    if (!isValidDimensions(width, height))
        return false;

    minimumWidth_ = width;
    minimumHeight_ = height;
    return true;
}

bool AlgorithmInputSpec::setMaximumDimensions(int width, int height) noexcept
{
    if (!isValidDimensions(width, height))
        return false;

    maximumWidth_ = width;
    maximumHeight_ = height;
    return true;
}

double AlgorithmInputSpec::minimumAspectRatio() const noexcept
{
    return minimumAspectRatio_;
}

double AlgorithmInputSpec::maximumAspectRatio() const noexcept
{
    return maximumAspectRatio_;
}

bool AlgorithmInputSpec::setMinimumAspectRatio(double ratio) noexcept
{
    if (!std::isfinite(ratio) || ratio < 0.0)
        return false;

    minimumAspectRatio_ = ratio;
    return true;
}

bool AlgorithmInputSpec::setMaximumAspectRatio(double ratio) noexcept
{
    if (!std::isfinite(ratio) || ratio < 0.0)
        return false;

    maximumAspectRatio_ = ratio;
    return true;
}

const std::vector<PixelFormat>& AlgorithmInputSpec::acceptedPixelFormats() const noexcept
{
    return acceptedPixelFormats_;
}

const std::vector<ColorSpace>& AlgorithmInputSpec::acceptedColorSpaces() const noexcept
{
    return acceptedColorSpaces_;
}

bool AlgorithmInputSpec::setAcceptedPixelFormats(const std::vector<PixelFormat>& formats)
{
    if (!isValidAcceptedValues(formats, [](PixelFormat value) { return isSupported(value); }))
        return false;

    acceptedPixelFormats_ = formats;
    return true;
}

bool AlgorithmInputSpec::setAcceptedColorSpaces(const std::vector<ColorSpace>& colorSpaces)
{
    if (!isValidAcceptedValues(colorSpaces, [](ColorSpace value) { return isSupported(value); }))
        return false;

    acceptedColorSpaces_ = colorSpaces;
    return true;
}

double AlgorithmInputSpec::minimumFps() const noexcept
{
    return minimumFps_;
}

double AlgorithmInputSpec::maximumFps() const noexcept
{
    return maximumFps_;
}

bool AlgorithmInputSpec::setMinimumFps(double fps) noexcept
{
    if (!std::isfinite(fps) || fps < 0.0)
        return false;

    minimumFps_ = fps;
    return true;
}

bool AlgorithmInputSpec::setMaximumFps(double fps) noexcept
{
    if (!std::isfinite(fps) || fps < 0.0)
        return false;

    maximumFps_ = fps;
    return true;
}

bool AlgorithmInputSpec::requiresContiguousMemory() const noexcept
{
    return requiresContiguousMemory_;
}

void AlgorithmInputSpec::setRequiresContiguousMemory(bool required) noexcept
{
    requiresContiguousMemory_ = required;
}

bool AlgorithmInputSpec::isValid() const
{
    return validate().empty();
}

std::vector<std::string> AlgorithmInputSpec::validate() const
{
    std::vector<std::string> errors;

    if (!isValidDimensions(minimumWidth_, minimumHeight_))
        errors.emplace_back("Minimum dimensions must be 0x0 or both positive.");

    if (!isValidDimensions(maximumWidth_, maximumHeight_))
        errors.emplace_back("Maximum dimensions must be 0x0 or both positive.");

    if (minimumWidth_ > 0 && maximumWidth_ > 0 &&
        (minimumWidth_ > maximumWidth_ || minimumHeight_ > maximumHeight_))
    {
        errors.emplace_back("Minimum dimensions must not exceed maximum dimensions.");
    }

    if (!std::isfinite(minimumAspectRatio_) || minimumAspectRatio_ < 0.0)
        errors.emplace_back("Minimum aspect ratio must be finite and non-negative.");

    if (!std::isfinite(maximumAspectRatio_) || maximumAspectRatio_ < 0.0)
        errors.emplace_back("Maximum aspect ratio must be finite and non-negative.");

    if (minimumAspectRatio_ > 0.0 && maximumAspectRatio_ > 0.0 &&
        minimumAspectRatio_ > maximumAspectRatio_)
    {
        errors.emplace_back("Minimum aspect ratio must not exceed maximum aspect ratio.");
    }

    if (!isValidAcceptedValues(acceptedPixelFormats_, [](PixelFormat value) { return isSupported(value); }))
        errors.emplace_back("Accepted pixel formats must contain supported values.");

    if (!isValidAcceptedValues(acceptedColorSpaces_, [](ColorSpace value) { return isSupported(value); }))
        errors.emplace_back("Accepted color spaces must contain supported values.");

    if (!std::isfinite(minimumFps_) || minimumFps_ < 0.0)
        errors.emplace_back("Minimum FPS must be finite and non-negative.");

    if (!std::isfinite(maximumFps_) || maximumFps_ < 0.0)
        errors.emplace_back("Maximum FPS must be finite and non-negative.");

    if (minimumFps_ > 0.0 && maximumFps_ > 0.0 && minimumFps_ > maximumFps_)
        errors.emplace_back("Minimum FPS must not exceed maximum FPS.");

    return errors;
}

} // namespace adaptor

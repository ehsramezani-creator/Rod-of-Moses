#pragma once

#include "Adaptor/ProcessingProfile.h"

#include <string>
#include <vector>

namespace adaptor
{

// Describes the input constraints of a processing algorithm.
// It stores requirements only; it does not process or transform frames.
class AlgorithmInputSpec final
{
public:
    AlgorithmInputSpec() = default;

    int minimumWidth() const noexcept;
    int minimumHeight() const noexcept;
    int maximumWidth() const noexcept;
    int maximumHeight() const noexcept;

    // Each dimension pair must be either 0x0 (unbounded) or strictly positive.
    bool setMinimumDimensions(int width, int height) noexcept;
    bool setMaximumDimensions(int width, int height) noexcept;

    // A value of zero means that the corresponding aspect-ratio bound is unset.
    double minimumAspectRatio() const noexcept;
    double maximumAspectRatio() const noexcept;

    bool setMinimumAspectRatio(double ratio) noexcept;
    bool setMaximumAspectRatio(double ratio) noexcept;

    // Empty accepted-value lists are rejected; defaults accept every supported value.
    const std::vector<PixelFormat>& acceptedPixelFormats() const noexcept;
    const std::vector<ColorSpace>& acceptedColorSpaces() const noexcept;

    bool setAcceptedPixelFormats(const std::vector<PixelFormat>& formats);
    bool setAcceptedColorSpaces(const std::vector<ColorSpace>& colorSpaces);

    // A value of zero means that the corresponding FPS bound is unset.
    double minimumFps() const noexcept;
    double maximumFps() const noexcept;

    bool setMinimumFps(double fps) noexcept;
    bool setMaximumFps(double fps) noexcept;

    bool requiresContiguousMemory() const noexcept;
    void setRequiresContiguousMemory(bool required) noexcept;

    bool isValid() const;
    std::vector<std::string> validate() const;

private:
    int minimumWidth_ = 0;
    int minimumHeight_ = 0;
    int maximumWidth_ = 0;
    int maximumHeight_ = 0;

    double minimumAspectRatio_ = 0.0;
    double maximumAspectRatio_ = 0.0;

    std::vector<PixelFormat> acceptedPixelFormats_{
        PixelFormat::BGR8,
        PixelFormat::RGB8,
        PixelFormat::GRAY8,
        PixelFormat::BGRA8,
        PixelFormat::HSV8
    };

    std::vector<ColorSpace> acceptedColorSpaces_{
        ColorSpace::BGR,
        ColorSpace::RGB,
        ColorSpace::Gray,
        ColorSpace::HSV
    };

    double minimumFps_ = 0.0;
    double maximumFps_ = 0.0;
    bool requiresContiguousMemory_ = false;
};

} // namespace adaptor

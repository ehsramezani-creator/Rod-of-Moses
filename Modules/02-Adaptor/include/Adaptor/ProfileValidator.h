#pragma once

#include "Adaptor/AlgorithmInputSpec.h"
#include "Adaptor/ProcessingProfile.h"

#include <string>
#include <vector>

namespace adaptor
{

// Typed description of the actual source frame used when resolving profile
// values that preserve source dimensions or source FPS capability.
struct SourceFrameInfo final
{
    int width = 0;
    int height = 0;
    double nominalFps = 0.0;
    PixelFormat pixelFormat = PixelFormat::BGR8;
    ColorSpace colorSpace = ColorSpace::BGR;
    bool contiguousMemory = false;
    bool frameAvailable = false;
};

struct ProfileValidationResult final
{
    std::vector<std::string> errors;

    bool isCompatible() const noexcept
    {
        return errors.empty();
    }
};

// Checks whether a profile can describe frames satisfying an algorithm's
// declared input contract. This class performs validation only; it does not
// resize, convert, copy, or otherwise modify image data.
class ProfileValidator final
{
public:
    static ProfileValidationResult validate(
        const ProcessingProfile& profile,
        const AlgorithmInputSpec& algorithmSpec,
        const SourceFrameInfo& sourceInfo);
};

} // namespace adaptor

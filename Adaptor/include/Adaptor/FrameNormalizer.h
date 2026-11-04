#pragma once

#include "Adaptor/NormalizedFrame.h"
#include "Adaptor/ProcessingProfile.h"
#include "StandardFrame.h"

#include <string>
#include <vector>

namespace adaptor
{

struct FrameNormalizationResult final
{
    NormalizedFrame frame;
    std::vector<std::string> errors;

    bool succeeded() const noexcept
    {
        return errors.empty() && frame.isValid();
    }
};

// Performs spatial normalization and pixel/color conversion only.
// targetFps and frameSelectionPolicy are intentionally handled by a separate
// temporal controller; this class never drops, duplicates, or schedules frames.
class FrameNormalizer final
{
public:
    static FrameNormalizationResult normalize(
        const framecore::StandardFrame& source,
        const ProcessingProfile& profile,
        const framecore::SourceDescriptor& sourceDescriptor = {});
};

} // namespace adaptor

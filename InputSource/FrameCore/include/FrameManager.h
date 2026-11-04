#pragma once

#include "FrameSource.h"
#include "StandardFrame.h"

#include <opencv2/core.hpp>

#include <cstdint>
#include <string>

namespace framecore
{

class FrameManager
{
public:
    FrameManager();

    // Converts an input frame to owned, 8-bit, three-channel BGR data.
    // Throws std::invalid_argument for empty or unsupported input frames.
    StandardFrame process(
        const RawFrame& input,
        const std::string& sourceName,
        std::uint64_t sequence) const;

private:
    // Preserves native dimensions; spatial normalization belongs to FrameNormalizer.
    static cv::Mat toBgr8(const cv::Mat& input);
};

} // namespace framecore

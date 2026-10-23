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
    enum class ResizeMode
    {
        // Keep the full image visible; pad unused area with a constant color.
        FitWithPadding,
        // Fill the target dimensions; crop excess from the center.
        FillAndCrop,
        // Stretch to target dimensions. May distort the aspect ratio.
        Stretch
    };

    struct Config
    {
        cv::Size targetSize{1280, 720};
        ResizeMode resizeMode = ResizeMode::FitWithPadding;
        cv::Scalar paddingColor{0, 0, 0}; // BGR black
    };

    FrameManager();
    explicit FrameManager(Config config);

    const Config& config() const noexcept;

    // Converts an input frame to owned, 8-bit, three-channel BGR data.
    // Throws std::invalid_argument for empty or unsupported input frames.
    StandardFrame process(
        const RawFrame& input,
        const std::string& sourceName,
        std::uint64_t sequence) const;

private:
    Config config_;

    static cv::Mat toBgr8(const cv::Mat& input);
    cv::Mat resize(const cv::Mat& bgr) const;
};

} // namespace framecore

#include "FrameManager.h"

#include <opencv2/imgproc.hpp>


#include <stdexcept>

namespace framecore
{

FrameManager::FrameManager() = default;

StandardFrame FrameManager::process(
    const RawFrame& input,
    const std::string& sourceName,
    std::uint64_t sequence) const
{
    if (input.image.empty())
    {
        throw std::invalid_argument("Cannot standardize an empty frame.");
    }

    if (sourceName.empty())
    {
        throw std::invalid_argument("Frame source name cannot be empty.");
    }

    if (input.geometry &&
        !input.geometry->isValidFor(
            static_cast<std::uint32_t>(input.image.cols),
            static_cast<std::uint32_t>(input.image.rows)))
    {
        throw std::invalid_argument("Raw-frame source geometry is invalid or does not match the pixel dimensions.");
    }

    cv::Mat bgr = toBgr8(input.image);

    StandardFrame output;
    output.image = std::move(bgr);
    output.mediaTimestamp = input.mediaTimestamp;
    output.geometry = input.geometry;
    output.capturedAt = input.capturedAt;
    output.standardizedAt = std::chrono::steady_clock::now();
    output.sourceName = sourceName;
    output.sequence = sequence;
    output.displayFrameNumber = sequence;
    return output;
}

cv::Mat FrameManager::toBgr8(const cv::Mat& input)
{
    if (input.depth() != CV_8U)
    {
        throw std::invalid_argument(
            "Only 8-bit input frames are supported by this FrameManager.");
    }

    cv::Mat bgr;

    switch (input.channels())
    {
    case 1:
        cv::cvtColor(input, bgr, cv::COLOR_GRAY2BGR);
        break;
    case 3:
        // Clone so the standardized frame owns its memory even if the
        // source reuses its capture buffer on the next read.
        bgr = input.clone();
        break;
    case 4:
        cv::cvtColor(input, bgr, cv::COLOR_BGRA2BGR);
        break;
    default:
        throw std::invalid_argument(
            "Unsupported channel count; expected 1, 3, or 4 channels.");
    }

    return bgr;
}


} // namespace framecore

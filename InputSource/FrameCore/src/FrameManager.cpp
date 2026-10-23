#include "FrameManager.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace framecore
{

FrameManager::FrameManager()
    : FrameManager(Config{})
{
}

FrameManager::FrameManager(Config config)
    : config_(std::move(config))
{
    if (config_.targetSize.width <= 0 || config_.targetSize.height <= 0)
    {
        throw std::invalid_argument(
            "FrameManager target width and height must be positive.");
    }
}

const FrameManager::Config& FrameManager::config() const noexcept
{
    return config_;
}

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

    cv::Mat bgr = toBgr8(input.image);
    cv::Mat standardized = resize(bgr);

    StandardFrame output;
    output.image = std::move(standardized);
    output.capturedAt = input.capturedAt;
    output.standardizedAt = std::chrono::steady_clock::now();
    output.sourceName = sourceName;
    output.sequence = sequence;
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

cv::Mat FrameManager::resize(const cv::Mat& bgr) const
{
    const cv::Size target = config_.targetSize;

    if (config_.resizeMode == ResizeMode::Stretch)
    {
        cv::Mat output;
        cv::resize(bgr, output, target, 0.0, 0.0, cv::INTER_AREA);
        return output;
    }

    const double scaleX =
        static_cast<double>(target.width) / bgr.cols;
    const double scaleY =
        static_cast<double>(target.height) / bgr.rows;

    const double scale = config_.resizeMode == ResizeMode::FitWithPadding
        ? std::min(scaleX, scaleY)
        : std::max(scaleX, scaleY);

    const int width = std::max(
        1, static_cast<int>(std::lround(bgr.cols * scale)));
    const int height = std::max(
        1, static_cast<int>(std::lround(bgr.rows * scale)));

    cv::Mat scaled;
    cv::resize(
        bgr,
        scaled,
        cv::Size(width, height),
        0.0,
        0.0,
        scale < 1.0 ? cv::INTER_AREA : cv::INTER_LINEAR);

    if (config_.resizeMode == ResizeMode::FitWithPadding)
    {
        cv::Mat output(target, CV_8UC3, config_.paddingColor);

        const int x = (target.width - scaled.cols) / 2;
        const int y = (target.height - scaled.rows) / 2;
        scaled.copyTo(output(cv::Rect(x, y, scaled.cols, scaled.rows)));
        return output;
    }

    // FillAndCrop: scaled is at least as large as target in both dimensions.
    const int x = (scaled.cols - target.width) / 2;
    const int y = (scaled.rows - target.height) / 2;
    return scaled(cv::Rect(x, y, target.width, target.height)).clone();
}

} // namespace framecore

#pragma once

#include <opencv2/core/mat.hpp>

#include <chrono>
#include <cstdint>
#include <string>

namespace framecore
{

// Contract passed downstream to FramePipeline and computer-vision consumers:
// CV_8UC3, BGR, configured dimensions, with capture metadata.
struct StandardFrame
{
    cv::Mat image;
    std::chrono::steady_clock::time_point capturedAt{};
    std::chrono::steady_clock::time_point standardizedAt{};
    std::string sourceName;
    std::uint64_t sequence = 0;

    bool isValid() const noexcept
    {
        return !image.empty()
            && image.type() == CV_8UC3
            && !sourceName.empty();
    }
};

} // namespace framecore

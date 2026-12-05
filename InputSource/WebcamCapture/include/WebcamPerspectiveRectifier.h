#pragma once

#include "FrameSource.h"

#include <array>
#include <cstdint>

namespace framecore
{
class WebcamPerspectiveRectifier final
{
public:
    explicit WebcamPerspectiveRectifier(WebcamPerspectiveCalibrationV1 calibration);

    bool prepare(std::uint32_t width, std::uint32_t height);
    bool rectify(const cv::Mat& source, cv::Mat& output) const;

    bool isPrepared() const noexcept { return prepared_; }
    const std::array<double, 9>& rectifiedToSource() const noexcept
    {
        return rectifiedToSource_;
    }

private:
    WebcamPerspectiveCalibrationV1 calibration_;
    cv::Mat sourceToRectified_;
    std::array<double, 9> rectifiedToSource_{};
    bool prepared_ = false;
};
} // namespace framecore

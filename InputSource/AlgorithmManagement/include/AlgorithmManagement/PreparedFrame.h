#pragma once

#include "AlgorithmManagement/BaseFrame.h"
#include "AlgorithmManagement/CoordinateMapping.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace algorithm_management
{

namespace detail { class FramePreparationBatchImpl; }

class PreparedFrame final
{
public:
    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }
    int rowStrideBytes() const noexcept { return rowStrideBytes_; }
    PixelFormat pixelFormat() const noexcept { return pixelFormat_; }
    const std::uint8_t* data() const noexcept { return pixels_ ? pixels_->data() : nullptr; }
    const std::shared_ptr<const BaseFrame>& baseFrame() const noexcept { return baseFrame_; }
    const CoordinateMapping& coordinateMapping() const noexcept { return mapping_; }
    std::chrono::steady_clock::time_point preparationCompletedAt() const noexcept { return completedAt_; }

private:
    friend class detail::FramePreparationBatchImpl;
    PreparedFrame(std::shared_ptr<const BaseFrame> baseFrame,
                  std::shared_ptr<const std::vector<std::uint8_t>> pixels,
                  int width, int height, int rowStrideBytes, PixelFormat pixelFormat,
                  CoordinateMapping mapping,
                  std::chrono::steady_clock::time_point completedAt)
        : baseFrame_(std::move(baseFrame)), pixels_(std::move(pixels)),
          width_(width), height_(height), rowStrideBytes_(rowStrideBytes),
          pixelFormat_(pixelFormat), mapping_(std::move(mapping)), completedAt_(completedAt)
    {
    }

    std::shared_ptr<const BaseFrame> baseFrame_;
    std::shared_ptr<const std::vector<std::uint8_t>> pixels_;
    int width_ = 0;
    int height_ = 0;
    int rowStrideBytes_ = 0;
    PixelFormat pixelFormat_ = PixelFormat::BGR8;
    CoordinateMapping mapping_;
    std::chrono::steady_clock::time_point completedAt_{};
};

} // namespace algorithm_management

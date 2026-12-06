#pragma once

#include "AlgorithmManagement/FramePreparationTypes.h"
#include "FrameSource.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace algorithm_management
{

class BaseFrameFactory;

class BaseFrame final
{
public:
    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }
    int rowStrideBytes() const noexcept { return rowStrideBytes_; }
    PixelFormat pixelFormat() const noexcept { return PixelFormat::BGR8; }
    const std::uint8_t* data() const noexcept { return pixels_ ? pixels_->data() : nullptr; }
    std::uint64_t generation() const noexcept { return generation_; }
    std::uint64_t sequence() const noexcept { return sequence_; }
    std::chrono::steady_clock::time_point capturedAt() const noexcept { return capturedAt_; }
    std::chrono::steady_clock::time_point standardizedAt() const noexcept { return standardizedAt_; }
    const std::string& sourceName() const noexcept { return sourceName_; }
    const framecore::SourceDescriptor& sourceDescriptor() const noexcept { return sourceDescriptor_; }

private:
    friend class BaseFrameFactory;

    BaseFrame(std::shared_ptr<const std::vector<std::uint8_t>> pixels,
              int width, int height, int rowStrideBytes,
              std::uint64_t generation, std::uint64_t sequence,
              std::chrono::steady_clock::time_point capturedAt,
              std::chrono::steady_clock::time_point standardizedAt,
              std::string sourceName, framecore::SourceDescriptor sourceDescriptor)
        : pixels_(std::move(pixels)), width_(width), height_(height),
          rowStrideBytes_(rowStrideBytes), generation_(generation), sequence_(sequence),
          capturedAt_(capturedAt), standardizedAt_(standardizedAt),
          sourceName_(std::move(sourceName)), sourceDescriptor_(std::move(sourceDescriptor))
    {
    }

    std::shared_ptr<const std::vector<std::uint8_t>> pixels_;
    int width_ = 0;
    int height_ = 0;
    int rowStrideBytes_ = 0;
    std::uint64_t generation_ = 0;
    std::uint64_t sequence_ = 0;
    std::chrono::steady_clock::time_point capturedAt_{};
    std::chrono::steady_clock::time_point standardizedAt_{};
    std::string sourceName_;
    framecore::SourceDescriptor sourceDescriptor_;
};

} // namespace algorithm_management

#pragma once

#include "AlgorithmManagement/FramePreparationTypes.h"

#include <memory>
#include <optional>

namespace algorithm_management
{

class PreparedFrame;

struct FramePreparationRequest
{
    PixelFormat outputFormat = PixelFormat::BGR8;
    std::optional<RectI> roi;
    std::optional<SizeI> targetSize;
    ResizePolicy resizePolicy = ResizePolicy::Unspecified;
    Interpolation interpolation = Interpolation::Unspecified;
};

struct FramePreparationResult
{
    std::shared_ptr<const PreparedFrame> frame;
    FramePreparationError error;
    bool isSuccess() const noexcept { return static_cast<bool>(frame) && error.code == FramePreparationErrorCode::None; }
};

class IFramePreparationBatch
{
public:
    virtual ~IFramePreparationBatch() = default;
    virtual FramePreparationResult prepare(const FramePreparationRequest& request) = 0;
    virtual FramePreparationMetrics metrics() const = 0;
};

} // namespace algorithm_management

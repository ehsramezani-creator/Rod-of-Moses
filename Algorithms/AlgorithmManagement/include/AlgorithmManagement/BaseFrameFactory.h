#pragma once

#include "AlgorithmManagement/BaseFrame.h"
#include "StandardFrame.h"

#include <cstddef>
#include <memory>
#include <string>

namespace algorithm_management
{

struct BaseFrameCreationLimits final
{
    int maxDimension = 16384;
    std::size_t maxBytes = 512U * 1024U * 1024U;
};

enum class BaseFrameCreationErrorCode
{
    None, InvalidStandardFrame, InvalidDimensions, ResourceLimitExceeded, AllocationFailure
};

struct BaseFrameCreationResult
{
    std::shared_ptr<const BaseFrame> frame;
    BaseFrameCreationErrorCode error = BaseFrameCreationErrorCode::None;
    std::string message;
    bool isSuccess() const noexcept { return static_cast<bool>(frame) && error == BaseFrameCreationErrorCode::None; }
};

class BaseFrameFactory final
{
public:
    static BaseFrameCreationResult create(
        const framecore::StandardFrame& frame,
        const framecore::SourceDescriptor& sourceDescriptor,
        std::uint64_t generation,
        BaseFrameCreationLimits limits = {});
};

} // namespace algorithm_management

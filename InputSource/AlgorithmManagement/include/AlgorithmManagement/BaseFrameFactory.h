#pragma once

#include "AlgorithmManagement/BaseFrame.h"
#include "StandardFrame.h"

#include <memory>
#include <string>

namespace algorithm_management
{

enum class BaseFrameCreationErrorCode { None, InvalidStandardFrame, InvalidDimensions, AllocationFailure };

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
        std::uint64_t generation);
};

} // namespace algorithm_management

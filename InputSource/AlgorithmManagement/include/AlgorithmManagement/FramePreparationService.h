#pragma once

#include "AlgorithmManagement/IFramePreparationService.h"

namespace algorithm_management
{

class FramePreparationService final : public IFramePreparationService
{
public:
    std::shared_ptr<IFramePreparationBatch> beginBatch(
        std::shared_ptr<const BaseFrame> baseFrame) const override;
};

} // namespace algorithm_management

#pragma once

#include <memory>

namespace algorithm_management
{

class BaseFrame;
class IFramePreparationBatch;

class IFramePreparationService
{
public:
    virtual ~IFramePreparationService() = default;
    virtual std::shared_ptr<IFramePreparationBatch> beginBatch(
        std::shared_ptr<const BaseFrame> baseFrame) const = 0;
};

} // namespace algorithm_management

#pragma once

#include "AlgorithmManagement/IFramePreparationService.h"

#include <cstddef>
#include <cstdint>

namespace algorithm_management
{

// Per-batch resource ceilings. Limits are checked before resize/allocation.
struct FramePreparationLimits final
{
    int maxInputDimension = 16384;
    std::uint64_t maxInputPixels = 67108864;
    int maxOutputDimension = 8192;
    std::uint64_t maxOutputPixels = 33554432;
    std::size_t maxPreparedBytes = 128U * 1024U * 1024U;
    std::size_t maxCacheEntries = 64;
    std::size_t maxCacheBytes = 256U * 1024U * 1024U;
};

class FramePreparationService final : public IFramePreparationService
{
public:
    explicit FramePreparationService(FramePreparationLimits limits = {}) noexcept
        : limits_(limits) {}

    std::shared_ptr<IFramePreparationBatch> beginBatch(
        std::shared_ptr<const BaseFrame> baseFrame) const override;

private:
    FramePreparationLimits limits_;
};

} // namespace algorithm_management

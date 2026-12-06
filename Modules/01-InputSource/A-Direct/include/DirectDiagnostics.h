#pragma once

#include "OperationTiming.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace framecore
{

// Owns Direct-specific counters and timing measurements.
// The shared instance may be captured by the FrameArrived callback.
struct DirectDiagnostics final
{
    std::atomic<std::uint64_t> framesArrived{0};
    std::atomic<std::int32_t> lastOpenError{0};
    std::atomic<std::int32_t> lastError{0};
    std::atomic<std::int32_t> lastCleanupError{0};
    std::atomic<int> lastReadStage{0};

    detail::OperationTiming open;
    detail::OperationTiming read;
    detail::OperationTiming tryGetNextFrame;
    detail::OperationTiming readbackMap;
    detail::OperationTiming unmap;
    detail::OperationTiming copyResource;
    detail::OperationTiming framePoolRecreate;
    detail::OperationTiming frameArrivedUnregister;
    detail::OperationTiming sessionClose;
    detail::OperationTiming framePoolClose;
    detail::OperationTiming close;

    std::string summary() const;
};

} // namespace framecore

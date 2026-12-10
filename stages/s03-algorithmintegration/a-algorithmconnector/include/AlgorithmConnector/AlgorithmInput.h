#pragma once

#include "RodOfMoses/Contracts/S02ToS03/FrameV1.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

namespace algorithm_connector
{

// Keeps the dispatcher's aggregate frame-byte reservation alive while any
// queued or executing worker still references this submitted frame.
class FrameMemoryLease final
{
public:
    FrameMemoryLease(
        std::shared_ptr<const rod::contracts::s02s03::FrameV1> frameOwner,
        std::shared_ptr<std::atomic<std::size_t>> usage,
        std::size_t bytes) noexcept
        : frameOwner_(std::move(frameOwner)),
          usage_(std::move(usage)), bytes_(bytes) {}
    ~FrameMemoryLease()
    {
        frameOwner_.reset();
        if (usage_)
            usage_->fetch_sub(bytes_, std::memory_order_acq_rel);
    }

    FrameMemoryLease(const FrameMemoryLease&) = delete;
    FrameMemoryLease& operator=(const FrameMemoryLease&) = delete;

private:
    std::shared_ptr<const rod::contracts::s02s03::FrameV1> frameOwner_;
    std::shared_ptr<std::atomic<std::size_t>> usage_;
    std::size_t bytes_ = 0;
};

// A connector receives shared ownership of a normalized frame.
// The pointed-to frame is const and is shared by contract as read-only data.
// Connectors must not modify the frame or its image storage.
struct AlgorithmInput final
{
    std::shared_ptr<const rod::contracts::s02s03::FrameV1> frame;
    std::shared_ptr<const FrameMemoryLease> memoryLease;
    // Media time, when present on frame, is independent of deliveredAt and the
    // frame's steady_clock capture/processing timestamps. Temporal connectors
    // must explicitly choose the clock domain appropriate to their algorithm.
    std::chrono::steady_clock::time_point deliveredAt{};
    std::uint64_t generation = 0;
    // Captured at enqueue time; independent from the source-session generation.
    std::uint64_t configurationEpoch = 0;

    bool isValid() const noexcept
    {
        return frame && frame->isValid();
    }
};

} // namespace algorithm_connector

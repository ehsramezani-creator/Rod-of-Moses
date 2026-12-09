#pragma once

#include "StandardFrame.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

namespace framecore
{

// Thread-safe bounded queue. When full, push() drops the oldest frame so
// downstream processing can favor recent images instead of building latency.
class FramePipeline
{
public:
    struct Stats
    {
        std::uint64_t pushed = 0;
        std::uint64_t popped = 0;
        std::uint64_t droppedOldest = 0;
        std::size_t queued = 0;
        std::size_t capacity = 0;
        bool closed = false;
    };

    explicit FramePipeline(std::size_t capacity = 2);

    FramePipeline(const FramePipeline&) = delete;
    FramePipeline& operator=(const FramePipeline&) = delete;

    bool push(StandardFrame frame);
    bool tryPop(StandardFrame& frame);
    bool waitPop(
        StandardFrame& frame,
        std::chrono::milliseconds timeout);

    void clear();
    void close() noexcept;
    Stats stats() const;

private:
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::condition_variable available_;
    std::deque<StandardFrame> queue_;
    std::uint64_t pushed_ = 0;
    std::uint64_t popped_ = 0;
    std::uint64_t droppedOldest_ = 0;
    bool closed_ = false;
};

} // namespace framecore

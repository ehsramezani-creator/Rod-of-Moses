#pragma once

#include "AlgorithmConnector/AlgorithmInput.h"

#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <stdexcept>
#include <stop_token>
#include <utility>
#include <vector>

namespace algorithm_connector
{

// Queue policy is independent of Adaptor's upstream frame-selection policy.
// FixedInterval eligibility is decided by the per-connector scheduler before
// enqueue; when eligible input reaches a full queue, it is rejected like FIFO.
enum class AlgorithmQueuePolicy
{
    Latest,
    FIFO,
    FixedInterval
};

enum class QueuePushResult
{
    Enqueued,
    ReplacedOldest,
    RejectedFull,
    Closed
};

// Fixed-capacity, thread-safe ring buffer for one connector.
// Storage is allocated once at construction. Queue operations move only
// AlgorithmInput handles; image pixels remain shared and are never cloned.
class BoundedFrameQueue final
{
public:
    static constexpr std::size_t DefaultCapacity = 3;

    explicit BoundedFrameQueue(std::size_t capacity = DefaultCapacity)
        : slots_(capacity)
    {
        if (capacity == 0)
            throw std::invalid_argument("Queue capacity must be greater than zero");
    }

    BoundedFrameQueue(const BoundedFrameQueue&) = delete;
    BoundedFrameQueue& operator=(const BoundedFrameQueue&) = delete;

    QueuePushResult push(AlgorithmInput input, AlgorithmQueuePolicy policy)
    {
        std::lock_guard lock(mutex_);

        if (closed_)
            return QueuePushResult::Closed;

        if (size_ == slots_.size())
        {
            if (policy != AlgorithmQueuePolicy::Latest)
                return QueuePushResult::RejectedFull;

            // Replace the oldest queued item and advance the logical head.
            slots_[head_] = std::move(input);
            head_ = (head_ + 1) % slots_.size();
            notEmpty_.notify_one();
            return QueuePushResult::ReplacedOldest;
        }

        const std::size_t tail = (head_ + size_) % slots_.size();
        slots_[tail] = std::move(input);
        ++size_;
        if (size_ > highWaterMark_)
            highWaterMark_ = size_;
        notEmpty_.notify_one();
        return QueuePushResult::Enqueued;
    }

    bool tryPop(AlgorithmInput& output)
    {
        std::lock_guard lock(mutex_);
        return popLocked(output);
    }

    // Waits without polling. Returns false after close or stop when no item
    // can be delivered. A pending item is delivered before a closed queue
    // reports completion.
    bool waitPop(std::stop_token stopToken, AlgorithmInput& output)
    {
        std::unique_lock lock(mutex_);
        notEmpty_.wait(lock, stopToken, [this]
        {
            return size_ > 0 || closed_;
        });

        if (size_ == 0)
            return false;

        return popLocked(output);
    }

    // Discard pending items without changing the queue's open/closed state.
    // A source transition uses this to remove frames from the previous session.
    std::size_t clear() noexcept
    {
        std::lock_guard lock(mutex_);
        const std::size_t discarded = size_;
        for (auto& slot : slots_)
            slot = AlgorithmInput{};
        head_ = 0;
        size_ = 0;
        return discarded;
    }

    void close() noexcept
    {
        {
            std::lock_guard lock(mutex_);
            closed_ = true;
        }
        notEmpty_.notify_all();
    }

    // Reopen the queue for a new dispatcher run, discarding stale pending work.
    void reopen() noexcept
    {
        std::lock_guard lock(mutex_);
        for (auto& slot : slots_)
            slot = AlgorithmInput{};
        head_ = 0;
        size_ = 0;
        closed_ = false;
    }

    std::size_t size() const noexcept
    {
        std::lock_guard lock(mutex_);
        return size_;
    }

    std::size_t highWaterMark() const noexcept
    {
        std::lock_guard lock(mutex_);
        return highWaterMark_;
    }


    std::size_t capacity() const noexcept
    {
        return slots_.size();
    }

    bool isClosed() const noexcept
    {
        std::lock_guard lock(mutex_);
        return closed_;
    }

private:
    bool popLocked(AlgorithmInput& output)
    {
        if (size_ == 0)
            return false;

        output = std::move(slots_[head_]);
        slots_[head_] = AlgorithmInput{};
        head_ = (head_ + 1) % slots_.size();
        --size_;
        return true;
    }

    mutable std::mutex mutex_;
    std::condition_variable_any notEmpty_;
    std::vector<AlgorithmInput> slots_;
    std::size_t head_ = 0;
    std::size_t size_ = 0;
    std::size_t highWaterMark_ = 0;
    bool closed_ = false;
};

} // namespace algorithm_connector

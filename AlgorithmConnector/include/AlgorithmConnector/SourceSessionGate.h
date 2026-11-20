#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>

namespace algorithm_connector
{

class SourceSessionGate final
{
public:
    using TransitionAction = std::function<void()>;

    SourceSessionGate() = default;
    SourceSessionGate(const SourceSessionGate&) = delete;
    SourceSessionGate& operator=(const SourceSessionGate&) = delete;

    std::uint64_t transition(const TransitionAction& action)
    {
        return transition({}, action);
    }

    // Requests cooperative cancellation before waiting for in-flight work.
    std::uint64_t transition(const TransitionAction& beforeWait,
                             const TransitionAction& action)
    {
        std::lock_guard transitionLock(transitionMutex_);
        transitionPending_.store(true, std::memory_order_release);
        PendingReset reset(transitionPending_);

        if (beforeWait)
            beforeWait();

        std::unique_lock generationLock(processingGate_);
        const auto current = generation_.load(std::memory_order_relaxed);
        if (current == std::numeric_limits<std::uint64_t>::max())
            throw std::overflow_error("Source generation counter exhausted");

        const auto next = current + 1;
        generation_.store(next, std::memory_order_release);
        if (action)
            action();
        return next;
    }

    std::shared_mutex& processingMutex() noexcept
    {
        return processingGate_;
    }

    const std::atomic<std::uint64_t>& generation() const noexcept
    {
        return generation_;
    }

    const std::atomic<bool>& transitionPending() const noexcept
    {
        return transitionPending_;
    }

private:
    class PendingReset final
    {
    public:
        explicit PendingReset(std::atomic<bool>& pending) noexcept
            : pending_(pending)
        {
        }

        ~PendingReset()
        {
            pending_.store(false, std::memory_order_release);
            pending_.notify_all();
        }

        PendingReset(const PendingReset&) = delete;
        PendingReset& operator=(const PendingReset&) = delete;

    private:
        std::atomic<bool>& pending_;
    };

    mutable std::shared_mutex processingGate_;
    std::mutex transitionMutex_;
    std::atomic<bool> transitionPending_{false};
    std::atomic<std::uint64_t> generation_{0};
};

} // namespace algorithm_connector

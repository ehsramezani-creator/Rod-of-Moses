#pragma once

#include "AlgorithmConnector/AlgorithmMetrics.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace algorithm_connector
{

// Owns the thread-safe counters and timing aggregates for one worker.
class AlgorithmWorkerMetricsState final
{
public:
    void recordSubmitted() noexcept { submitted_.fetch_add(1, relaxed); }
    void recordEnqueued() noexcept { enqueued_.fetch_add(1, relaxed); }
    void recordReplaced() noexcept { replaced_.fetch_add(1, relaxed); }
    void recordRejected() noexcept { rejected_.fetch_add(1, relaxed); }

    void recordProcessed(bool succeeded) noexcept
    {
        (succeeded ? processed_ : failed_).fetch_add(1, relaxed);
    }

    void recordException() noexcept { exceptions_.fetch_add(1, relaxed); }
    void recordCancelled() noexcept { cancelled_.fetch_add(1, relaxed); }
    void recordTimedOut() noexcept { timedOut_.fetch_add(1, relaxed); }

    void recordStaleDiscarded(std::uint64_t count = 1) noexcept
    {
        staleDiscarded_.fetch_add(count, relaxed);
    }

    void recordProcessingAttempt(std::uint64_t queueWaitNanoseconds) noexcept
    {
        processingAttempts_.fetch_add(1, relaxed);
        totalQueueWaitNanoseconds_.fetch_add(queueWaitNanoseconds, relaxed);
        updateMaximum(maxQueueWaitNanoseconds_, queueWaitNanoseconds);
    }

    void recordProcessingDuration(std::uint64_t nanoseconds) noexcept
    {
        totalProcessingNanoseconds_.fetch_add(nanoseconds, relaxed);
        updateMaximum(maxProcessingNanoseconds_, nanoseconds);
    }

    AlgorithmMetrics snapshot(std::size_t queueHighWaterMark,
                              std::size_t queueDepth,
                              std::size_t queueCapacity) const noexcept
    {
        return {
            submitted_.load(relaxed), enqueued_.load(relaxed),
            replaced_.load(relaxed), rejected_.load(relaxed),
            processed_.load(relaxed), failed_.load(relaxed),
            exceptions_.load(relaxed), staleDiscarded_.load(relaxed),
            static_cast<std::uint64_t>(queueHighWaterMark),
            static_cast<std::uint64_t>(queueDepth),
            static_cast<std::uint64_t>(queueCapacity),
            processingAttempts_.load(relaxed),
            totalQueueWaitNanoseconds_.load(relaxed),
            maxQueueWaitNanoseconds_.load(relaxed),
            totalProcessingNanoseconds_.load(relaxed),
            maxProcessingNanoseconds_.load(relaxed),
            cancelled_.load(relaxed), timedOut_.load(relaxed)
        };
    }

private:
    static constexpr auto relaxed = std::memory_order_relaxed;

    static void updateMaximum(std::atomic<std::uint64_t>& target,
                              std::uint64_t value) noexcept
    {
        auto current = target.load(relaxed);
        while (current < value &&
               !target.compare_exchange_weak(current, value, relaxed))
        {
        }
    }

    std::atomic<std::uint64_t> submitted_{0};
    std::atomic<std::uint64_t> enqueued_{0};
    std::atomic<std::uint64_t> replaced_{0};
    std::atomic<std::uint64_t> rejected_{0};
    std::atomic<std::uint64_t> processed_{0};
    std::atomic<std::uint64_t> failed_{0};
    std::atomic<std::uint64_t> exceptions_{0};
    std::atomic<std::uint64_t> staleDiscarded_{0};
    std::atomic<std::uint64_t> cancelled_{0};
    std::atomic<std::uint64_t> timedOut_{0};
    std::atomic<std::uint64_t> processingAttempts_{0};
    std::atomic<std::uint64_t> totalQueueWaitNanoseconds_{0};
    std::atomic<std::uint64_t> maxQueueWaitNanoseconds_{0};
    std::atomic<std::uint64_t> totalProcessingNanoseconds_{0};
    std::atomic<std::uint64_t> maxProcessingNanoseconds_{0};
};

} // namespace algorithm_connector

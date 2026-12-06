#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace framecore::detail
{

struct OperationTiming
{
    std::atomic<std::uint64_t> calls{0};
    std::atomic<std::uint64_t> maxDurationNanoseconds{0};
};

inline void recordOperationDuration(
    OperationTiming& timing,
    std::uint64_t durationNanoseconds) noexcept
{
    // The previous call count is intentionally unused; only the increment matters.
    (void)timing.calls.fetch_add(1, std::memory_order_relaxed);

    auto observed = timing.maxDurationNanoseconds.load(std::memory_order_relaxed);

    // Keep telemetry work bounded. Under sustained contention, a peak update
    // may be missed; this counter is diagnostic telemetry, not control state.
    constexpr int MaxCompareExchangeAttempts = 4;
    for (int attempt = 0;
         attempt < MaxCompareExchangeAttempts && observed < durationNanoseconds;
         ++attempt)
    {
        if (timing.maxDurationNanoseconds.compare_exchange_weak(
                observed,
                durationNanoseconds,
                std::memory_order_relaxed,
                std::memory_order_relaxed))
        {
            return;
        }
    }
}

class ScopedOperationTimer final
{
public:
    explicit ScopedOperationTimer(OperationTiming& timing) noexcept
        : timing_(timing),
          startedAt_(Clock::now())
    {
    }

    ~ScopedOperationTimer() noexcept
    {
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now() - startedAt_).count();
        recordOperationDuration(
            timing_,
            elapsed > 0 ? static_cast<std::uint64_t>(elapsed) : 0);
    }

    ScopedOperationTimer(const ScopedOperationTimer&) = delete;
    ScopedOperationTimer& operator=(const ScopedOperationTimer&) = delete;

private:
    using Clock = std::chrono::steady_clock;
    OperationTiming& timing_;
    Clock::time_point startedAt_;
};

} // namespace framecore::detail

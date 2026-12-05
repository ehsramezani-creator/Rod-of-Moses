#pragma once

// Bounded, privacy-safe diagnostics primitives shared by capture modules.
// Recording is best-effort and never waits for the snapshot consumer.

#include <array>
#include <atomic>
#include <cstddef>
#include <chrono>
#include <cstdint>
#include <mutex>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace framecore::diagnostics
{
inline constexpr std::uint32_t SchemaVersion = 1;
inline constexpr std::size_t LifecycleCapacity = 256;
inline constexpr std::size_t MaximumSnapshotBytes = 64U * 1024U;

enum class Backend : std::uint8_t
{
    Unknown, WindowsGraphicsCapture, OpenCvVideoCapture, MediaFoundationSourceReader
};
enum class Operation : std::uint8_t
{
    Unknown, Start, Open, Read, Seek, Close, Shutdown, Flush,
    ReadSampleCallback, FlushCallback, ResourceRelease
};
enum class Outcome : std::uint8_t
{
    Unknown, Completed, NoFrameYet, EndOfStream, SourceLost, BackendError,
    RequestTimeout, ForcedTermination, Unreaped, NotObservable
};
enum class Cancellation : std::uint8_t
{
    NotRequested, CooperativeRequested, CooperativeAcknowledged,
    BackendInterruptAcknowledged, NotSupported, SupervisorTimeout,
    ForcedTermination, Unconfirmed
};
enum class Stage : std::uint8_t
{
    Unknown, TryGetNextFrame, StagingMap, StagingUnmap, CopyResource,
    FramePoolRecreate, FrameArrivedUnregister, CaptureSessionClose,
    FramePoolClose, OpenCvOpen, OpenCvRead, OpenCvSeek, OpenCvRelease,
    SourceReaderCreate, MediaTypeNegotiation, ReadSampleSubmit,
    OnReadSampleEnter, OnReadSampleExit, FlushCall, OnFlush,
    PendingReadComplete, CallbackQuiescence, ComRelease,
    ParentPipeSend, ParentPipeReceive, RequestDeadline, WorkerTermination,
    WorkerReap, PipeCompletion, GracefulShutdown
};

struct ClockSample final
{
    std::uint64_t ticks = 0;
    std::uint64_t frequency = 0;
    std::uint32_t domain = 0;
};

inline ClockSample sampleClock() noexcept
{
#ifdef _WIN32
    LARGE_INTEGER ticks{}, frequency{};
    if (!::QueryPerformanceCounter(&ticks) ||
        !::QueryPerformanceFrequency(&frequency) ||
        ticks.QuadPart < 0 || frequency.QuadPart <= 0)
        return {};
    return {static_cast<std::uint64_t>(ticks.QuadPart),
            static_cast<std::uint64_t>(frequency.QuadPart), 1U};
#else
    // Non-Windows unit-test fallback; production Windows reports QPC domain 1.
    using Clock = std::chrono::steady_clock;
    const auto ticks = std::chrono::duration_cast<std::chrono::nanoseconds>(
        Clock::now().time_since_epoch()).count();
    return {ticks > 0 ? static_cast<std::uint64_t>(ticks) : 0U,
            1000000000ULL, 2U};
#endif
}

struct LifecycleRecord final
{
    std::uint64_t cursor = 0;
    std::uint64_t operationId = 0;
    std::uint64_t requestId = 0;
    std::uint64_t sourceGeneration = 0;
    std::uint64_t startTicks = 0;
    std::uint64_t endTicks = 0;
    std::uint64_t qpcFrequency = 0;
    Backend backend = Backend::Unknown;
    Operation operation = Operation::Unknown;
    Stage stage = Stage::Unknown;
    Outcome outcome = Outcome::Unknown;
    Cancellation cancellation = Cancellation::NotRequested;
    std::int64_t nativeStatus = 0;
    std::uint32_t clockDomain = 0;
};

struct OperationAggregate final
{
    std::uint64_t count = 0;
    std::uint64_t lastDurationTicks = 0;
    std::uint64_t maximumDurationTicks = 0;
    std::array<std::uint64_t, 10> outcomes{};
};

struct Snapshot final
{
    std::array<LifecycleRecord, LifecycleCapacity> records{};
    std::size_t recordCount = 0;
    std::uint64_t nextCursor = 0;
    std::uint64_t droppedRecordCount = 0;
    std::array<OperationAggregate, 11> aggregates{};
    bool complete = true;
};

class Collector final
{
public:
    Collector() = default;
    Collector(const Collector&) = delete;
    Collector& operator=(const Collector&) = delete;

    // Returns false instead of waiting when another recorder/snapshot owns the
    // short critical section. A dropped record is always counted.
    bool record(LifecycleRecord record) noexcept
    {
        const auto operationId = nextOperationId_.fetch_add(1, std::memory_order_relaxed) + 1U;
        const auto operationIndex = static_cast<std::size_t>(record.operation);
        if (operationIndex < aggregates_.size())
        {
            auto& aggregate = aggregates_[operationIndex];
            aggregate.count.fetch_add(1, std::memory_order_relaxed);
            if (record.endTicks >= record.startTicks && record.clockDomain != 0)
            {
                const auto duration = record.endTicks - record.startTicks;
                aggregate.lastDurationTicks.store(duration, std::memory_order_relaxed);
                auto maximum = aggregate.maximumDurationTicks.load(std::memory_order_relaxed);
                while (maximum < duration && !aggregate.maximumDurationTicks.compare_exchange_weak(
                    maximum, duration, std::memory_order_relaxed, std::memory_order_relaxed)) {}
            }
            const auto outcomeIndex = static_cast<std::size_t>(record.outcome);
            if (outcomeIndex < aggregate.outcomes.size())
                aggregate.outcomes[outcomeIndex].fetch_add(1, std::memory_order_relaxed);
        }
        // High-frequency Read operations contribute only to aggregates; do not
        // consume lifecycle-ring slots or emit one verbose event per frame.
        if (record.operation == Operation::Read && record.stage == Stage::Unknown)
            return true;
        if (!recordsMutex_.try_lock())
        {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        const auto cursor = nextCursor_.fetch_add(1, std::memory_order_relaxed) + 1U;
        record.cursor = cursor;
        record.operationId = operationId;
        records_[static_cast<std::size_t>((cursor - 1U) % LifecycleCapacity)] = record;
        if (cursor > LifecycleCapacity)
            dropped_.fetch_add(1, std::memory_order_relaxed);
        recordsMutex_.unlock();
        return true;
    }

    Snapshot snapshot(std::uint64_t afterCursor = 0) const noexcept
    {
        Snapshot result;
        std::lock_guard<std::mutex> lock(recordsMutex_);
        result.nextCursor = nextCursor_.load(std::memory_order_relaxed);
        result.droppedRecordCount = dropped_.load(std::memory_order_relaxed);
        for (std::size_t i = 0; i < aggregates_.size(); ++i)
        {
            result.aggregates[i].count = aggregates_[i].count.load(std::memory_order_relaxed);
            result.aggregates[i].lastDurationTicks = aggregates_[i].lastDurationTicks.load(std::memory_order_relaxed);
            result.aggregates[i].maximumDurationTicks = aggregates_[i].maximumDurationTicks.load(std::memory_order_relaxed);
            for (std::size_t j = 0; j < result.aggregates[i].outcomes.size(); ++j)
                result.aggregates[i].outcomes[j] = aggregates_[i].outcomes[j].load(std::memory_order_relaxed);
        }
        const auto oldest = result.nextCursor > LifecycleCapacity
            ? result.nextCursor - LifecycleCapacity + 1U : 1U;
        if (afterCursor > result.nextCursor)
        {
            result.complete = false;
            return result;
        }
        result.complete = dropped_.load(std::memory_order_relaxed) == 0 && afterCursor >= oldest - 1U;
        const auto first = afterCursor >= oldest ? afterCursor + 1U : oldest;
        for (auto cursor = first; cursor <= result.nextCursor; ++cursor)
        {
            if (result.recordCount == LifecycleCapacity)
            {
                result.complete = false;
                break;
            }
            const auto& record = records_[static_cast<std::size_t>((cursor - 1U) % LifecycleCapacity)];
            if (record.cursor != cursor)
            {
                result.complete = false;
                continue;
            }
            result.records[result.recordCount++] = record;
        }
        return result;
    }

private:
    struct AtomicAggregate final
    {
        std::atomic<std::uint64_t> count{0};
        std::atomic<std::uint64_t> lastDurationTicks{0};
        std::atomic<std::uint64_t> maximumDurationTicks{0};
        std::array<std::atomic<std::uint64_t>, 10> outcomes{};
        AtomicAggregate() noexcept
        {
            for (auto& outcome : outcomes)
                outcome.store(0, std::memory_order_relaxed);
        }
    };
    std::array<AtomicAggregate, 11> aggregates_{};
    mutable std::mutex recordsMutex_;
    std::array<LifecycleRecord, LifecycleCapacity> records_{};
    std::atomic<std::uint64_t> nextCursor_{0};
    std::atomic<std::uint64_t> nextOperationId_{0};
    std::atomic<std::uint64_t> dropped_{0};
};
} // namespace framecore::diagnostics

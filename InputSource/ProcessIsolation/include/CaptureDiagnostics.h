#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <mutex>

namespace captureipc
{

inline constexpr std::uint32_t DiagnosticsSchemaVersion = 1;
inline constexpr std::size_t DiagnosticsOperationCount = 9;
inline constexpr std::size_t DiagnosticsOutcomeCount = 12;
inline constexpr std::size_t DiagnosticsCancellationCount = 8;
inline constexpr std::size_t DiagnosticsRingCapacity = 256;
inline constexpr std::size_t MaximumDiagnosticsPayloadBytes = 64U * 1024U;

enum class DiagnosticOperation : std::uint16_t
{
    Start, Open, Read, Seek, Close, Shutdown, Flush, Callback, ResourceRelease, Count
};

enum class DiagnosticOutcome : std::uint16_t
{
    Completed, NoFrameYet, EndOfStream, SourceLost, BackendError, InvalidRequest,
    TransportError, RequestTimeout, ForcedProcessTermination, Unreaped,
    TestHarnessFailure, NotObservable, Count
};

enum class DiagnosticCancellation : std::uint16_t
{
    NotRequested, CooperativeRequested, CooperativeAcknowledged,
    BackendInterruptAcknowledged, NotSupported, SupervisorTimeout,
    ForcedTermination, Unconfirmed, Count
};

enum class DiagnosticBackend : std::uint16_t
{
    Unknown, DirectWgc, RecordedOpenCv, WebcamMediaFoundation, WebcamOpenCvFallback, Count
};

struct DiagnosticRecord final
{
    std::uint64_t cursor = 0;
    std::uint64_t operationId = 0;
    std::uint64_t requestId = 0;
    std::uint64_t sourceGeneration = 0;
    std::uint64_t startQpcTicks = 0;
    std::uint64_t endQpcTicks = 0;
    std::uint64_t qpcFrequency = 0;
    DiagnosticOperation operation = DiagnosticOperation::Start;
    DiagnosticOutcome outcome = DiagnosticOutcome::NotObservable;
    DiagnosticCancellation cancellation = DiagnosticCancellation::NotRequested;
    std::uint32_t nativeStatus = 0;
};

struct DiagnosticAggregate final
{
    std::uint64_t count = 0;
    std::uint64_t totalDurationNanoseconds = 0;
    std::uint64_t maximumDurationNanoseconds = 0;
    std::uint64_t lastDurationNanoseconds = 0;
    std::array<std::uint64_t, DiagnosticsOutcomeCount> outcomeCounts{};
};

struct DiagnosticSnapshot final
{
    std::uint32_t schemaVersion = DiagnosticsSchemaVersion;
    std::uint16_t sourceType = 0;
    DiagnosticBackend backend = DiagnosticBackend::Unknown;
    std::uint64_t sourceGeneration = 0;
    std::uint64_t nextCursor = 0;
    std::uint64_t droppedRecordCount = 0;
    std::uint64_t qpcFrequency = 0;
    std::uint32_t flags = 0;
    std::uint32_t recordCount = 0;
    std::array<DiagnosticAggregate, DiagnosticsOperationCount> aggregates{};
    std::array<DiagnosticRecord, DiagnosticsRingCapacity> records{};
};

class CaptureDiagnosticsCollector final
{
public:
    explicit CaptureDiagnosticsCollector(std::uint64_t qpcFrequency = 0) noexcept
        : qpcFrequency_(qpcFrequency)
    {
    }

    void setEnabled(bool enabled) noexcept
    {
        enabled_.store(enabled, std::memory_order_release);
    }

    bool enabled() const noexcept
    {
        return enabled_.load(std::memory_order_acquire);
    }

    void setContext(std::uint16_t sourceType, DiagnosticBackend backend,
                    std::uint64_t sourceGeneration) noexcept
    {
        sourceType_.store(sourceType, std::memory_order_relaxed);
        backend_.store(static_cast<std::uint16_t>(backend), std::memory_order_relaxed);
        sourceGeneration_.store(sourceGeneration, std::memory_order_release);
    }

    std::uint64_t nextOperationId() noexcept
    {
        return nextOperationId_.fetch_add(1, std::memory_order_relaxed) + 1;
    }

    // retainInRing=false is intended for high-frequency Read aggregates.
    // The operation aggregate is always updated; callback callers never wait
    // for the ring lock and increment droppedRecordCount if it is contended.
    void record(DiagnosticRecord record, bool retainInRing = true) noexcept
    {
        if (!enabled())
            return;

        const auto operationIndex = static_cast<std::size_t>(record.operation);
        const auto outcomeIndex = static_cast<std::size_t>(record.outcome);
        if (operationIndex >= DiagnosticsOperationCount ||
            outcomeIndex >= DiagnosticsOutcomeCount)
            return;

        const std::uint64_t duration = durationNanoseconds(record);
        auto& aggregate = aggregates_[operationIndex];
        aggregate.count.fetch_add(1, std::memory_order_relaxed);
        aggregate.totalDurationNanoseconds.fetch_add(duration, std::memory_order_relaxed);
        aggregate.lastDurationNanoseconds.store(duration, std::memory_order_relaxed);
        auto maximum = aggregate.maximumDurationNanoseconds.load(std::memory_order_relaxed);
        while (maximum < duration &&
               !aggregate.maximumDurationNanoseconds.compare_exchange_weak(
                   maximum, duration, std::memory_order_relaxed,
                   std::memory_order_relaxed))
        {
        }
        aggregate.outcomeCounts[outcomeIndex].fetch_add(1, std::memory_order_relaxed);

        if (!retainInRing)
            return;

        const std::uint64_t cursor = nextCursor_.fetch_add(1, std::memory_order_relaxed) + 1;
        if (!ringMutex_.try_lock())
        {
            droppedRecordCount_.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        if (cursor > DiagnosticsRingCapacity)
            droppedRecordCount_.fetch_add(1, std::memory_order_relaxed);
        record.cursor = cursor;
        ring_[static_cast<std::size_t>((cursor - 1) % DiagnosticsRingCapacity)] = record;
        ringMutex_.unlock();
    }

    DiagnosticSnapshot snapshot(std::uint64_t afterCursor = 0) const noexcept
    {
        DiagnosticSnapshot result;
        result.sourceType = sourceType_.load(std::memory_order_relaxed);
        result.backend = static_cast<DiagnosticBackend>(
            backend_.load(std::memory_order_relaxed));
        result.sourceGeneration = sourceGeneration_.load(std::memory_order_acquire);
        result.nextCursor = nextCursor_.load(std::memory_order_acquire);
        result.droppedRecordCount = droppedRecordCount_.load(std::memory_order_relaxed);
        result.qpcFrequency = qpcFrequency_;
        if (result.droppedRecordCount != 0)
            result.flags |= 1U;

        for (std::size_t i = 0; i < DiagnosticsOperationCount; ++i)
        {
            auto& destination = result.aggregates[i];
            const auto& source = aggregates_[i];
            destination.count = source.count.load(std::memory_order_relaxed);
            destination.totalDurationNanoseconds =
                source.totalDurationNanoseconds.load(std::memory_order_relaxed);
            destination.maximumDurationNanoseconds =
                source.maximumDurationNanoseconds.load(std::memory_order_relaxed);
            destination.lastDurationNanoseconds =
                source.lastDurationNanoseconds.load(std::memory_order_relaxed);
            for (std::size_t j = 0; j < DiagnosticsOutcomeCount; ++j)
                destination.outcomeCounts[j] =
                    source.outcomeCounts[j].load(std::memory_order_relaxed);
        }

        std::lock_guard<std::mutex> lock(ringMutex_);
        for (const auto& record : ring_)
        {
            if (record.cursor > afterCursor && record.cursor <= result.nextCursor &&
                result.recordCount < DiagnosticsRingCapacity)
                result.records[result.recordCount++] = record;
        }
        std::sort(result.records.begin(),
                  result.records.begin() + result.recordCount,
                  [](const DiagnosticRecord& left, const DiagnosticRecord& right)
                  {
                      return left.cursor < right.cursor;
                  });
        return result;
    }

private:
    struct AtomicAggregate final
    {
        std::atomic<std::uint64_t> count{0};
        std::atomic<std::uint64_t> totalDurationNanoseconds{0};
        std::atomic<std::uint64_t> maximumDurationNanoseconds{0};
        std::atomic<std::uint64_t> lastDurationNanoseconds{0};
        std::array<std::atomic<std::uint64_t>, DiagnosticsOutcomeCount> outcomeCounts{};
    };

    static std::uint64_t durationNanoseconds(const DiagnosticRecord& record) noexcept
    {
        if (record.qpcFrequency == 0 || record.endQpcTicks < record.startQpcTicks)
            return 0;
        const long double duration =
            static_cast<long double>(record.endQpcTicks - record.startQpcTicks) *
            1.0e9L / static_cast<long double>(record.qpcFrequency);
        if (!std::isfinite(duration) || duration <= 0.0L)
            return 0;
        if (duration >= static_cast<long double>(
                std::numeric_limits<std::uint64_t>::max()))
            return std::numeric_limits<std::uint64_t>::max();
        return static_cast<std::uint64_t>(duration);
    }

    std::atomic<bool> enabled_{false};
    std::atomic<std::uint16_t> sourceType_{0};
    std::atomic<std::uint16_t> backend_{0};
    std::atomic<std::uint64_t> sourceGeneration_{0};
    std::atomic<std::uint64_t> nextOperationId_{0};
    std::atomic<std::uint64_t> nextCursor_{0};
    std::atomic<std::uint64_t> droppedRecordCount_{0};
    const std::uint64_t qpcFrequency_ = 0;
    mutable std::mutex ringMutex_;
    std::array<DiagnosticRecord, DiagnosticsRingCapacity> ring_{};
    std::array<AtomicAggregate, DiagnosticsOperationCount> aggregates_{};
};

} // namespace captureipc

#pragma once

#include "Adaptor/NormalizedFrame.h"
#include "Adaptor/ProcessingProfile.h"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

namespace adaptor
{

// Pull-driven temporal gate for normalized frames. submit() is called by the
// producer; tryGetNext() is called by the downstream consumer. The controller
// owns at most one pending frame and never creates a thread or timer.
class TemporalController final
{
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    struct Stats final
    {
        std::uint64_t submitted = 0;
        std::uint64_t accepted = 0;
        std::uint64_t delivered = 0;
        std::uint64_t droppedInvalid = 0;
        std::uint64_t droppedRateLimit = 0;
        std::uint64_t replacedPending = 0;
        std::uint64_t droppedOutOfOrder = 0;
        bool hasPendingFrame = false;
        double targetFps = 0.0;
        double measuredInputFps = 0.0;
        double actualOutputFps = 0.0;
        bool streamActive = false;
    };

    explicit TemporalController(ProcessingProfile profile);

    TemporalController(const TemporalController&) = delete;
    TemporalController& operator=(const TemporalController&) = delete;

    // Takes ownership of a valid normalized frame. A source-name change starts
    // a new temporal stream and clears pending/cadence state automatically.
    bool submit(NormalizedFrame frame);

    // Delivers at most one fresh frame. 'now' is injectable for deterministic
    // tests; production callers can use the default steady-clock timestamp.
    bool tryGetNext(
        NormalizedFrame& output,
        TimePoint now = Clock::now());

    // Clears stream state (pending frame, source identity, sequence and timing)
    // while retaining cumulative statistics.
    void reset();

    Stats stats() const;

private:
    std::chrono::duration<double> frameInterval() const noexcept;
    void resetStreamStateLocked();

    const ProcessingProfile profile_;
    mutable std::mutex mutex_;
    std::optional<NormalizedFrame> pending_;
    Stats stats_;

    std::string sourceName_;
    std::optional<std::uint64_t> lastSubmittedSequence_;
    std::optional<TimePoint> lastSubmittedCaptureTime_;
    std::optional<TimePoint> lastInputMeasurementAt_;
    std::optional<TimePoint> lastOutputMeasurementAt_;
    std::optional<TimePoint> lastAcceptedCaptureTime_;
    std::optional<TimePoint> lastDeliveredAt_;
    std::optional<TimePoint> nextFixedIntervalAt_;
};

} // namespace adaptor

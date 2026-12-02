#include "Adaptor/TemporalController.h"

#include <iostream>
#include <stdexcept>
#include <utility>

namespace adaptor
{

TemporalController::TemporalController(ProcessingProfile profile)
    : profile_(std::move(profile))
{
    const auto errors = profile_.validate();
    if (!errors.empty())
        throw std::invalid_argument("TemporalController requires a valid ProcessingProfile.");
}

std::chrono::duration<double> TemporalController::frameInterval() const noexcept
{
    const double fps = profile_.targetFps();
    return fps > 0.0
        ? std::chrono::duration<double>(1.0 / fps)
        : std::chrono::duration<double>::zero();
}

void TemporalController::resetStreamStateLocked()
{
    pending_.reset();
    sourceName_.clear();
    lastSubmittedSequence_.reset();
    lastSubmittedCaptureTime_.reset();
    lastInputMeasurementAt_.reset();
    lastOutputMeasurementAt_.reset();
    lastAcceptedCaptureTime_.reset();
    lastDeliveredAt_.reset();
    nextFixedIntervalAt_.reset();
    stats_.hasPendingFrame = false;
    stats_.streamActive = false;
    stats_.measuredInputFps = 0.0;
    stats_.actualOutputFps = 0.0;
}

bool TemporalController::submit(NormalizedFrame frame)
{
    std::lock_guard<std::mutex> lock(mutex_);
    ++stats_.submitted;

    if (!frame.isValid())
    {
        ++stats_.droppedInvalid;
        return false;
    }

    if (frame.capturedAt == TimePoint{})
    {
        if (frame.normalizedAt != TimePoint{})
            frame.capturedAt = frame.normalizedAt;
        else
            frame.capturedAt = Clock::now();
    }

    if (!sourceName_.empty() && sourceName_ != frame.sourceName)
        resetStreamStateLocked();

    if (lastSubmittedSequence_ && frame.sequence <= *lastSubmittedSequence_)
    {
        ++stats_.droppedOutOfOrder;
        return false;
    }

    if (lastSubmittedCaptureTime_ && frame.capturedAt < *lastSubmittedCaptureTime_)
    {
        ++stats_.droppedOutOfOrder;
        return false;
    }

    if (lastInputMeasurementAt_ && frame.capturedAt > *lastInputMeasurementAt_)
    {
        const std::chrono::duration<double> elapsed = frame.capturedAt - *lastInputMeasurementAt_;
        stats_.measuredInputFps = elapsed.count() > 0.0 ? 1.0 / elapsed.count() : 0.0;
    }
    lastInputMeasurementAt_ = frame.capturedAt;

    const auto interval = frameInterval();
    if (profile_.frameSelectionPolicy() == FrameSelectionPolicy::Drop
        && interval.count() > 0.0
        && lastAcceptedCaptureTime_)
    {
        const auto elapsed = frame.capturedAt - *lastAcceptedCaptureTime_;
        if (elapsed < std::chrono::duration_cast<Clock::duration>(interval))
        {
            ++stats_.droppedRateLimit;
            lastSubmittedSequence_ = frame.sequence;
            lastSubmittedCaptureTime_ = frame.capturedAt;
            return false;
        }
    }

    if (pending_)
        ++stats_.replacedPending;

    if (profile_.frameSelectionPolicy() == FrameSelectionPolicy::Drop)
        lastAcceptedCaptureTime_ = frame.capturedAt;

    if (profile_.frameSelectionPolicy() == FrameSelectionPolicy::FixedInterval
        && !nextFixedIntervalAt_)
    {
        // The first available frame establishes the fixed schedule origin.
        nextFixedIntervalAt_ = frame.capturedAt;
    }

    sourceName_ = frame.sourceName;
    lastSubmittedSequence_ = frame.sequence;
    lastSubmittedCaptureTime_ = frame.capturedAt;
    pending_ = std::move(frame);

    ++stats_.accepted;
    stats_.hasPendingFrame = true;
    stats_.streamActive = true;
    return true;
}

bool TemporalController::tryGetNext(NormalizedFrame& output, TimePoint now)
{
    std::cerr << "[ TEMPORAL TRACE ] tryGetNext: entered" << std::endl;
    std::lock_guard<std::mutex> lock(mutex_);
    std::cerr << "[ TEMPORAL TRACE ] tryGetNext: mutex acquired" << std::endl;

    if (!pending_)
    {
        std::cerr << "[ TEMPORAL TRACE ] tryGetNext: no pending frame" << std::endl;
        return false;
    }
    std::cerr << "[ TEMPORAL TRACE ] tryGetNext: pending frame exists" << std::endl;

    if (pending_->capturedAt > now)
    {
        std::cerr << "[ TEMPORAL TRACE ] tryGetNext: pending frame is newer than requested time" << std::endl;
        return false;
    }

    const auto interval = frameInterval();
    const auto intervalClock = std::chrono::duration_cast<Clock::duration>(interval);
    std::cerr << "[ TEMPORAL TRACE ] tryGetNext: frame interval computed" << std::endl;

    switch (profile_.frameSelectionPolicy())
    {
    case FrameSelectionPolicy::Drop:
        // Drop throttles at ingress. An accepted frame is immediately eligible.
        break;

    case FrameSelectionPolicy::Latest:
        // Keep replacing the pending frame, but limit delivery cadence.
        if (intervalClock > Clock::duration::zero()
            && lastDeliveredAt_
            && now - *lastDeliveredAt_ < intervalClock)
        {
            std::cerr << "[ TEMPORAL TRACE ] tryGetNext: Latest cadence gate rejected delivery" << std::endl;
            return false;
        }
        break;

    case FrameSelectionPolicy::FixedInterval:
        if (intervalClock > Clock::duration::zero())
        {
            if (!nextFixedIntervalAt_ || now < *nextFixedIntervalAt_)
            {
                std::cerr << "[ TEMPORAL TRACE ] tryGetNext: FixedInterval schedule gate rejected delivery" << std::endl;
                return false;
            }
        }
        break;
    }
    std::cerr << "[ TEMPORAL TRACE ] tryGetNext: policy gate complete" << std::endl;

    std::cerr << "[ TEMPORAL TRACE ] tryGetNext: output move assignment begin" << std::endl;
    output = std::move(*pending_);
    std::cerr << "[ TEMPORAL TRACE ] tryGetNext: output move assignment complete" << std::endl;

    pending_.reset();
    std::cerr << "[ TEMPORAL TRACE ] tryGetNext: pending frame reset" << std::endl;
    ++stats_.delivered;
    stats_.hasPendingFrame = false;
    if (lastOutputMeasurementAt_ && now > *lastOutputMeasurementAt_)
    {
        const std::chrono::duration<double> elapsed = now - *lastOutputMeasurementAt_;
        stats_.actualOutputFps = elapsed.count() > 0.0 ? 1.0 / elapsed.count() : 0.0;
    }
    lastOutputMeasurementAt_ = now;
    lastDeliveredAt_ = now;
    std::cerr << "[ TEMPORAL TRACE ] tryGetNext: delivery statistics updated" << std::endl;

    if (profile_.frameSelectionPolicy() == FrameSelectionPolicy::FixedInterval
        && intervalClock > Clock::duration::zero()
        && nextFixedIntervalAt_)
    {
        // Skip missed slots in constant time rather than emitting a burst of
        // stale frames or iterating once for every missed interval.
        const auto elapsed = now - *nextFixedIntervalAt_;
        const auto skippedIntervals = elapsed / intervalClock + 1;
        *nextFixedIntervalAt_ += intervalClock * skippedIntervals;
    }

    std::cerr << "[ TEMPORAL TRACE ] tryGetNext: returning true" << std::endl;
    return true;
}

void TemporalController::reset()
{
    std::lock_guard<std::mutex> lock(mutex_);
    resetStreamStateLocked();
}

TemporalController::Stats TemporalController::stats() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    Stats snapshot = stats_;
    snapshot.targetFps = profile_.targetFps();
    return snapshot;
}

} // namespace adaptor

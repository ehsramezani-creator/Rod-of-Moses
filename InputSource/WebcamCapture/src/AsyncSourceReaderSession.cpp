#include "detail/AsyncSourceReaderSession.h"
#include "Diagnostics.h"

#include <utility>

namespace webcam_detail
{

AsyncSourceReaderSession::AsyncSourceReaderSession(
    std::shared_ptr<AsyncFrameState> state,
    std::unique_ptr<IAsyncSourceReaderOperations> operations) noexcept
    : state_(std::move(state)),
      operations_(std::move(operations))
{
}

AsyncSourceReaderSession::~AsyncSourceReaderSession()
{
    close();
}

bool AsyncSourceReaderSession::scheduleReadLocked() noexcept
{
    if (!state_ || !operations_ || !state_->beginRead())
        return false;

    state_->setPendingDiagnosticsRequest(state_->diagnosticsRequestId());
    const auto submittedAt = framecore::diagnostics::sampleClock();
    state_->setPendingReadClock(submittedAt.ticks, submittedAt.frequency, submittedAt.domain);
    framecore::diagnostics::ScopedStageTimer timer(state_->diagnosticsCollector(), framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Read, framecore::diagnostics::Stage::ReadSampleSubmit, state_->diagnosticsRequestId(), state_->diagnosticsGeneration());
    const std::int32_t status = operations_->readSample();
    timer.setOutcome(status < 0 ? framecore::diagnostics::Outcome::BackendError : framecore::diagnostics::Outcome::Completed, status);
    if (status < 0)
    {
        state_->failRead(status);
        return false;
    }

    return true;
}

bool AsyncSourceReaderSession::start() noexcept
{
    std::lock_guard lock(mutex_);
    if (closing_ || closed_)
        return false;

    return scheduleReadLocked();
}

bool AsyncSourceReaderSession::read(
    cv::Mat& frame,
    AsyncFrameState::Clock::time_point& capturedAt) noexcept
{
    frame.release();
    capturedAt = {};

    std::lock_guard lock(mutex_);
    if (closing_ || closed_ || !state_ || !operations_)
        return false;

    const bool received = state_->takeFrame(frame, capturedAt);
    // Keep at most one outstanding Source Reader request. If callback
    // completion is still in progress, a later consumer poll may retry.
    if (state_->beginRead())
    {
        state_->setPendingDiagnosticsRequest(state_->diagnosticsRequestId());
        const auto submittedAt = framecore::diagnostics::sampleClock();
        state_->setPendingReadClock(submittedAt.ticks, submittedAt.frequency, submittedAt.domain);
        framecore::diagnostics::ScopedStageTimer timer(state_->diagnosticsCollector(), framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Read, framecore::diagnostics::Stage::ReadSampleSubmit, state_->diagnosticsRequestId(), state_->diagnosticsGeneration());
        const std::int32_t status = operations_->readSample();
        timer.setOutcome(status < 0 ? framecore::diagnostics::Outcome::BackendError : framecore::diagnostics::Outcome::Completed, status);
        if (status < 0)
            state_->failRead(status);
    }

    return received;
}

bool AsyncSourceReaderSession::isOpened() const noexcept
{
    std::lock_guard lock(mutex_);
    return !closing_ && !closed_ && operations_ && state_ &&
        !state_->isStopping() && !state_->hasError();
}

void AsyncSourceReaderSession::close() noexcept
{
    std::unique_lock lock(mutex_);
    if (closing_)
    {
        closeCondition_.wait(lock, [this] { return !closing_; });
        return;
    }
    if (closed_)
        return;

    closing_ = true;
    const auto state = state_;
    auto* const operations = operations_.get();

    if (state && operations)
    {
        state->beginFlush();
        const auto flushStarted = framecore::diagnostics::sampleClock();
        state->setFlushClock(flushStarted.ticks, flushStarted.frequency, flushStarted.domain);
        framecore::diagnostics::ScopedStageTimer flushTimer(state->diagnosticsCollector(), framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::FlushCall, state->diagnosticsRequestId(), state->diagnosticsGeneration());
        const std::int32_t flushStatus = operations->flush();
        flushTimer.setOutcome(flushStatus < 0 ? framecore::diagnostics::Outcome::BackendError : framecore::diagnostics::Outcome::Completed, flushStatus);

        // The adapter and state stay alive while the reader may still own or
        // be executing a callback. Flush failure cannot justify early release.
        lock.unlock();
        framecore::diagnostics::ScopedStageTimer quiescenceTimer(state->diagnosticsCollector(), framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::CallbackQuiescence, state->diagnosticsRequestId(), state->diagnosticsGeneration());
        if (flushStatus >= 0)
            state->waitForFlush();
        else
            state->waitForReadAndCallbacks();
        quiescenceTimer.setOutcome(framecore::diagnostics::Outcome::Completed, flushStatus);
        state->clearFlushClock();
        lock.lock();
    }
    else if (state)
    {
        state->stopWithoutFlush();
        lock.unlock();
        framecore::diagnostics::ScopedStageTimer quiescenceTimer(state->diagnosticsCollector(), framecore::diagnostics::Backend::MediaFoundationSourceReader, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::CallbackQuiescence, state->diagnosticsRequestId(), state->diagnosticsGeneration());
        state->waitForReadAndCallbacks();
        quiescenceTimer.setOutcome(framecore::diagnostics::Outcome::Completed);
        lock.lock();
    }

    operations_.reset();
    state_.reset();
    closed_ = true;
    closing_ = false;
    closeCondition_.notify_all();
}

} // namespace webcam_detail

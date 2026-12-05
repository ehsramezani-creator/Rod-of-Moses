#include "RecordedFrameSource.h"
#include "Diagnostics.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>
#include <filesystem>
#include <limits>

namespace recorded
{

RecordedFrameSource::RecordedFrameSource(std::string filePath)
    : filePath_(std::move(filePath))
{
}

RecordedFrameSource::~RecordedFrameSource()
{
    close();
}

void RecordedFrameSource::setDiagnosticsContext(
    framecore::diagnostics::Collector* collector, std::uint64_t requestId,
    std::uint64_t sourceGeneration) noexcept
{
    diagnosticsCollector_ = collector;
    diagnosticsRequestId_ = requestId;
    diagnosticsSourceGeneration_ = sourceGeneration;
}

bool RecordedFrameSource::open()
{
    framecore::diagnostics::ScopedStageTimer timer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Open, framecore::diagnostics::Stage::OpenCvOpen, diagnosticsRequestId_, diagnosticsSourceGeneration_);
    timer.setOutcome(framecore::diagnostics::Outcome::BackendError);
    close();

    if (filePath_.empty())
        return false;

    if (!capture_.open(filePath_))
    {
        close();
        return false;
    }

    rangeStartMilliseconds_ = 0.0;
    // durationSeconds() returns seconds, while rangeEndMilliseconds_ and
    // positionMilliseconds() are both measured in milliseconds.
    rangeEndMilliseconds_ = durationSeconds() * 1000.0;

    const bool opened = capture_.isOpened();
    timer.setOutcome(opened ? framecore::diagnostics::Outcome::Completed : framecore::diagnostics::Outcome::BackendError, capture_.getBackend());
    return opened;
}

bool RecordedFrameSource::read(framecore::RawFrame& frame)
{
    framecore::diagnostics::ScopedStageTimer timer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Read, framecore::diagnostics::Stage::OpenCvRead, diagnosticsRequestId_, diagnosticsSourceGeneration_);
    timer.setOutcome(framecore::diagnostics::Outcome::NoFrameYet, capture_.getBackend());
    frame.image.release();
    frame.mediaTimestamp.reset();

    if (!capture_.isOpened())
        return false;

    // Only emit frames inside the configured half-open range [start, end).
    // This pre-read position is the next decode position and remains the
    // boundary check for the half-open range.
    const double positionBeforeRead = positionMilliseconds();
    if (rangeEndMilliseconds_ > rangeStartMilliseconds_ &&
        positionBeforeRead >= rangeEndMilliseconds_)
    {
        return false;
    }

    cv::Mat capturedImage;
    if (!capture_.read(capturedImage) || capturedImage.empty())
        return false;

    frame.image = capturedImage.clone();
    if (frame.image.empty())
        return false;

    // Query after a successful decode: several OpenCV backends expose the
    // decoded frame's media position only after read(). The pre-read position
    // can remain stale across consecutive frames. This remains backend-reported
    // media time, not a guarantee of exact container PTS.
    const double decodedFramePosition = positionMilliseconds();
    // Some backends report a pre-read position that lags the decoded frame.
    // Enforce the half-open range against the post-decode media position too,
    // so a frame at/after the exclusive end is never delivered.
    if (rangeEndMilliseconds_ > rangeStartMilliseconds_ &&
        std::isfinite(decodedFramePosition) &&
        decodedFramePosition >= rangeEndMilliseconds_)
    {
        frame.image.release();
        return false;
    }

    if (std::isfinite(decodedFramePosition) && decodedFramePosition >= 0.0 &&
        decodedFramePosition <= static_cast<double>(
            std::numeric_limits<std::int64_t>::max()) / 1'000'000.0)
    {
        frame.mediaTimestamp = framecore::MediaTimestamp{
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::duration<double, std::milli>(decodedFramePosition)),
            framecore::MediaTimestampClockDomain::MediaTimeline
        };
    }

    frame.capturedAt = std::chrono::steady_clock::now();
    timer.setOutcome(framecore::diagnostics::Outcome::Completed, capture_.getBackend());
    return true;
}

bool RecordedFrameSource::isOpened() const
{
    return capture_.isOpened();
}

void RecordedFrameSource::close() noexcept
{
    const int backendId = capture_.getBackend();
    framecore::diagnostics::ScopedStageTimer timer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::OpenCvRelease, diagnosticsRequestId_, diagnosticsSourceGeneration_);
    timer.setOutcome(framecore::diagnostics::Outcome::Completed, backendId);
    if (capture_.isOpened())
        capture_.release();
}

std::string RecordedFrameSource::name() const
{
    return "Recorded";
}

framecore::SourceDescriptor RecordedFrameSource::descriptor() const
{
    framecore::SourceDescriptor result;
    result.sourceId = filePath_;
    result.displayName = filePath_.empty()
        ? name()
        : std::filesystem::path(filePath_).filename().string();
    result.sourceKind = framecore::SourceKind::RecordedFile;
    result.connectionKind = framecore::ConnectionKind::File;
    result.backendId = "OpenCV.VideoCapture";
    const double nominalFps = fps();
    result.nominalFps = std::isfinite(nominalFps) && nominalFps > 0.0
        ? nominalFps : 0.0;
    result.available = capture_.isOpened();
    result.identityStable = false;
    return result;
}

std::string RecordedFrameSource::filePath() const
{
    return filePath_;
}

double RecordedFrameSource::fps() const
{
    return capture_.isOpened()
        ? capture_.get(cv::CAP_PROP_FPS)
        : 0.0;
}

int RecordedFrameSource::width() const
{
    return capture_.isOpened()
        ? static_cast<int>(capture_.get(cv::CAP_PROP_FRAME_WIDTH))
        : 0;
}

int RecordedFrameSource::height() const
{
    return capture_.isOpened()
        ? static_cast<int>(capture_.get(cv::CAP_PROP_FRAME_HEIGHT))
        : 0;
}

double RecordedFrameSource::durationSeconds() const
{
    if (!capture_.isOpened())
        return 0.0;

    const double frameRate = fps();
    const double frameCount = capture_.get(cv::CAP_PROP_FRAME_COUNT);

    if (frameRate <= 0.0 || frameCount <= 0.0)
        return 0.0;

    return frameCount / frameRate;
}

std::uint64_t RecordedFrameSource::frameCount() const
{
    if (!capture_.isOpened()) return 0;
    const double count = capture_.get(cv::CAP_PROP_FRAME_COUNT);
    return std::isfinite(count) && count > 0.0 ? static_cast<std::uint64_t>(count) : 0;
}

double RecordedFrameSource::positionMilliseconds() const
{
    return capture_.isOpened()
        ? capture_.get(cv::CAP_PROP_POS_MSEC)
        : 0.0;
}

std::uint64_t RecordedFrameSource::currentFrameNumber() const
{
    if (!capture_.isOpened())
        return 0;

    const double nextFrame = capture_.get(cv::CAP_PROP_POS_FRAMES);
    if (std::isfinite(nextFrame) && nextFrame > 0.0)
    {
        // OpenCV reports the index of the next frame to decode after read().
        return static_cast<std::uint64_t>(std::llround(nextFrame)) - 1;
    }

    // Some backends do not expose CAP_PROP_POS_FRAMES reliably; estimate from
    // the current media timestamp and nominal frame rate as a fallback.
    const double frameRate = fps();
    const double position = positionMilliseconds();
    if (!std::isfinite(frameRate) || frameRate <= 0.0 ||
        !std::isfinite(position) || position <= 0.0)
        return 0;
    const double estimate = std::max(1.0, std::round(position * frameRate / 1000.0));
    return static_cast<std::uint64_t>(estimate) - 1;
}

bool RecordedFrameSource::seekMilliseconds(double milliseconds)
{
    framecore::diagnostics::ScopedStageTimer timer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Seek, framecore::diagnostics::Stage::OpenCvSeek, diagnosticsRequestId_, diagnosticsSourceGeneration_);
    timer.setOutcome(framecore::diagnostics::Outcome::BackendError, capture_.getBackend());
    if (!capture_.isOpened() ||
        !std::isfinite(milliseconds) ||
        milliseconds < 0.0)
    {
        return false;
    }

    const double duration = durationSeconds();
    if (duration > 0.0)
        milliseconds = std::min(milliseconds, duration * 1000.0);

    const double frameRate = fps();
    if (!std::isfinite(frameRate) || frameRate <= 0.0)
        return false;

    const double framePosition = std::ceil(
        milliseconds * frameRate / 1000.0 - 1.0e-9);
    if (!std::isfinite(framePosition) || framePosition < 0.0)
        return false;

    // Some OpenCV backends return true from CAP_PROP_POS_MSEC after EOF
    // without actually resetting their decoder. Detect the exhausted position
    // and reopen before attempting the seek; a successful set() alone is not
    // sufficient evidence that the next Read will produce a frame.
    const double frameCount = capture_.get(cv::CAP_PROP_FRAME_COUNT);
    const double nextFrame = capture_.get(cv::CAP_PROP_POS_FRAMES);
    const double currentPosition = positionMilliseconds();
    const bool reachedEnd =
        (std::isfinite(frameCount) && frameCount > 0.0 &&
         std::isfinite(nextFrame) && nextFrame >= frameCount - 0.5) ||
        (duration > 0.0 && std::isfinite(currentPosition) &&
         currentPosition >= duration * 1000.0 - 0.5);

    if (reachedEnd)
    {
        { const int backendId = capture_.getBackend(); framecore::diagnostics::ScopedStageTimer releaseTimer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::OpenCvRelease, diagnosticsRequestId_, diagnosticsSourceGeneration_); capture_.release(); releaseTimer.setOutcome(framecore::diagnostics::Outcome::Completed, backendId); }
        bool reopened = false;
        { framecore::diagnostics::ScopedStageTimer openTimer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Open, framecore::diagnostics::Stage::OpenCvOpen, diagnosticsRequestId_, diagnosticsSourceGeneration_); reopened = capture_.open(filePath_); openTimer.setOutcome(reopened ? framecore::diagnostics::Outcome::Completed : framecore::diagnostics::Outcome::BackendError, capture_.getBackend()); }
        const bool seeked = reopened && capture_.set(cv::CAP_PROP_POS_FRAMES, framePosition);
        timer.setOutcome(seeked ? framecore::diagnostics::Outcome::Completed : framecore::diagnostics::Outcome::BackendError, capture_.getBackend());
        return seeked;
    }

    if (capture_.set(cv::CAP_PROP_POS_MSEC, milliseconds))
    {
        timer.setOutcome(framecore::diagnostics::Outcome::Completed, capture_.getBackend());
        return true;
    }

    // If millisecond seeking is unsupported, use a frame-index seek. Round
    // upward so the first decoded frame is not earlier than the target.
    if (capture_.set(cv::CAP_PROP_POS_FRAMES, framePosition))
    {
        timer.setOutcome(framecore::diagnostics::Outcome::Completed, capture_.getBackend());
        return true;
    }

    // A backend may reject both seek properties. Reopen to reset its decoder
    // state, then retry using the frame index.
    { framecore::diagnostics::ScopedStageTimer releaseTimer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Close, framecore::diagnostics::Stage::OpenCvRelease, diagnosticsRequestId_, diagnosticsSourceGeneration_); capture_.release(); releaseTimer.setOutcome(framecore::diagnostics::Outcome::Completed); }
    bool reopened = false;
    { framecore::diagnostics::ScopedStageTimer openTimer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Open, framecore::diagnostics::Stage::OpenCvOpen, diagnosticsRequestId_, diagnosticsSourceGeneration_); reopened = capture_.open(filePath_); openTimer.setOutcome(reopened ? framecore::diagnostics::Outcome::Completed : framecore::diagnostics::Outcome::BackendError); }
    const bool seeked = reopened && capture_.set(cv::CAP_PROP_POS_FRAMES, framePosition);
    timer.setOutcome(seeked ? framecore::diagnostics::Outcome::Completed : framecore::diagnostics::Outcome::BackendError, capture_.getBackend());
    return seeked;
}

bool RecordedFrameSource::setRangeMilliseconds(
    double startMilliseconds,
    double endMilliseconds)
{
    framecore::diagnostics::ScopedStageTimer timer(diagnosticsCollector_, framecore::diagnostics::Backend::OpenCvVideoCapture, framecore::diagnostics::Operation::Seek, framecore::diagnostics::Stage::OpenCvRangeUpdate, diagnosticsRequestId_, diagnosticsSourceGeneration_);
    timer.setOutcome(framecore::diagnostics::Outcome::BackendError, capture_.getBackend());
    if (!capture_.isOpened() ||
        !std::isfinite(startMilliseconds) ||
        !std::isfinite(endMilliseconds) ||
        startMilliseconds < 0.0 ||
        endMilliseconds <= startMilliseconds)
    {
        return false;
    }

    const double durationMs = durationSeconds() * 1000.0;
    if (durationMs <= 0.0 ||
        startMilliseconds >= durationMs ||
        endMilliseconds > durationMs)
    {
        return false;
    }

    rangeStartMilliseconds_ = startMilliseconds;
    rangeEndMilliseconds_ = endMilliseconds;

    const bool updated = seekMilliseconds(rangeStartMilliseconds_);
    timer.setOutcome(updated ? framecore::diagnostics::Outcome::Completed : framecore::diagnostics::Outcome::BackendError, capture_.getBackend());
    return updated;
}

double RecordedFrameSource::rangeStartMilliseconds() const
{
    return rangeStartMilliseconds_;
}

double RecordedFrameSource::rangeEndMilliseconds() const
{
    return rangeEndMilliseconds_;
}

} // namespace recorded

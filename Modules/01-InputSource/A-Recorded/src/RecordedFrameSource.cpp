#include "RecordedFrameSource.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <limits>
#include <utility>

namespace recorded
{
namespace
{

void assertValidRangeState(double startMilliseconds,
                           double endMilliseconds) noexcept
{
    // [0, 0) is the inactive/default range sentinel.
    assert(std::isfinite(startMilliseconds));
    assert(std::isfinite(endMilliseconds));
    assert(startMilliseconds >= 0.0);
    assert(endMilliseconds >= 0.0);
    assert((startMilliseconds == 0.0 && endMilliseconds == 0.0) ||
           endMilliseconds > startMilliseconds);
}

bool isFinitePositive(double value) noexcept
{
    return std::isfinite(value) && value > 0.0;
}

int checkedDimension(double value) noexcept
{
    if (!std::isfinite(value) || value <= 0.0 ||
        value > static_cast<double>(std::numeric_limits<int>::max()))
    {
        return 0;
    }

    return static_cast<int>(value);
}

std::uint64_t checkedUnsignedCount(double value) noexcept
{
    if (!std::isfinite(value) || value <= 0.0 ||
        value >= static_cast<double>(std::numeric_limits<std::uint64_t>::max()))
    {
        return 0;
    }

    return static_cast<std::uint64_t>(value);
}

bool makeMediaTimestamp(double milliseconds,
                        framecore::MediaTimestamp& timestamp) noexcept
{
    constexpr double MaxMilliseconds =
        static_cast<double>(std::numeric_limits<std::int64_t>::max()) / 1.0e6;

    if (!std::isfinite(milliseconds) || milliseconds < 0.0 ||
        milliseconds > MaxMilliseconds)
    {
        return false;
    }

    timestamp.value = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::duration<double, std::milli>(milliseconds));
    timestamp.clockDomain = framecore::MediaTimestampClockDomain::MediaTimeline;
    return true;
}

std::string fileNameFromPath(const std::string& path)
{
    const std::size_t separator = path.find_last_of("/\\");
    if (separator == std::string::npos)
        return path;

    return path.substr(separator + 1U);
}

void clearFrameOutput(framecore::RawFrame& frame)
{
    frame.image.release();
    frame.mediaTimestamp.reset();
    frame.capturedAt = std::chrono::steady_clock::time_point{};
}

double readMediaPositionMilliseconds(cv::VideoCapture& capture) noexcept
{
    try
    {
        return capture.get(cv::CAP_PROP_POS_MSEC);
    }
    catch (...)
    {
        return std::numeric_limits<double>::quiet_NaN();
    }
}

bool isAtOrBeyondActiveRangeEnd(double positionMilliseconds,
                                  double rangeStartMilliseconds,
                                  double rangeEndMilliseconds) noexcept
{
    assertValidRangeState(rangeStartMilliseconds, rangeEndMilliseconds);

    if (rangeEndMilliseconds <= rangeStartMilliseconds ||
        !std::isfinite(positionMilliseconds))
    {
        return false;
    }

    return positionMilliseconds >= rangeEndMilliseconds;
}

bool decodeNextFrame(cv::VideoCapture& capture, cv::Mat& image) noexcept
{
    try
    {
        return capture.read(image) && !image.empty();
    }
    catch (...)
    {
        return false;
    }
}

} // namespace

RecordedFrameSource::RecordedFrameSource(std::string filePath)
    : filePath_(std::move(filePath))
{
}

RecordedFrameSource::~RecordedFrameSource()
{
    close();
}

bool RecordedFrameSource::open()
{
    close();
    rangeStartMilliseconds_ = 0.0;
    rangeEndMilliseconds_ = 0.0;
    assertValidRangeState(rangeStartMilliseconds_, rangeEndMilliseconds_);

    if (filePath_.empty())
        return false;

    try
    {
        if (!capture_.open(filePath_) || !capture_.isOpened())
        {
            close();
            return false;
        }

        const double durationMilliseconds = durationSeconds() * 1000.0;
        if (isFinitePositive(durationMilliseconds))
            rangeEndMilliseconds_ = durationMilliseconds;

        return capture_.isOpened();
    }
    catch (...)
    {
        close();
        return false;
    }
}

bool RecordedFrameSource::read(framecore::RawFrame& frame)
{
    assertValidRangeState(rangeStartMilliseconds_, rangeEndMilliseconds_);
    clearFrameOutput(frame);

    if (!capture_.isOpened())
        return false;

    const double positionBeforeRead =
        readMediaPositionMilliseconds(capture_);
    // After a successful seek, some OpenCV backends can temporarily report
    // a stale pre-read position (for example, zero after reopening at a
    // nonzero frame index). Use the pre-read position only for the exclusive
    // upper boundary; validate the decoded position again after Read.
    if (isAtOrBeyondActiveRangeEnd(positionBeforeRead,
                                   rangeStartMilliseconds_,
                                   rangeEndMilliseconds_))
    {
        return false;
    }

    cv::Mat capturedImage;
    if (!decodeNextFrame(capture_, capturedImage))
        return false;

    assert(!capturedImage.empty());

    const double decodedFramePosition =
        readMediaPositionMilliseconds(capture_);

    if (isAtOrBeyondActiveRangeEnd(decodedFramePosition,
                                   rangeStartMilliseconds_,
                                   rangeEndMilliseconds_))
    {
        return false;
    }

    // Move the decoded Mat so RawFrame owns its pixels after this call.
    frame.image = std::move(capturedImage);
    if (frame.image.empty())
        return false;

    framecore::MediaTimestamp timestamp;
    if (makeMediaTimestamp(decodedFramePosition, timestamp))
        frame.mediaTimestamp = timestamp;

    frame.capturedAt = std::chrono::steady_clock::now();
    return true;
}

bool RecordedFrameSource::isOpened() const
{
    return capture_.isOpened();
}

void RecordedFrameSource::close() noexcept
{
    try
    {
        capture_.release();
    }
    catch (...)
    {
        // The interface requires noexcept cleanup. The worker boundary
        // remains responsible for recording process-level teardown failures.
    }
}

std::string RecordedFrameSource::name() const
{
    return "Recorded";
}

framecore::SourceDescriptor RecordedFrameSource::descriptor() const
{
    framecore::SourceDescriptor result;
    result.sourceId = filePath_;
    result.displayName = filePath_.empty() ? name() : fileNameFromPath(filePath_);
    result.sourceKind = framecore::SourceKind::RecordedFile;
    result.connectionKind = framecore::ConnectionKind::File;
    result.backendId = "OpenCV.VideoCapture";

    const double nominalFps = fps();
    result.nominalFps = isFinitePositive(nominalFps) ? nominalFps : 0.0;
    result.available = capture_.isOpened();

    // A file path identifies a selected resource, not a stable physical device.
    result.identityStable = false;
    return result;
}

framecore::SourceLifecycleContract RecordedFrameSource::lifecycleContract() const
{
    framecore::SourceLifecycleContract contract;
    // Recorded exposes seekMilliseconds(); it remains required for admission.
    // No operation is marked bounded without backend-specific evidence.
    contract.seek.required = true;
    return contract;
}

std::string RecordedFrameSource::filePath() const
{
    return filePath_;
}

double RecordedFrameSource::fps() const
{
    if (!capture_.isOpened())
        return 0.0;

    try
    {
        const double value = capture_.get(cv::CAP_PROP_FPS);
        return isFinitePositive(value) ? value : 0.0;
    }
    catch (...)
    {
        return 0.0;
    }
}

int RecordedFrameSource::width() const
{
    if (!capture_.isOpened())
        return 0;

    try
    {
        return checkedDimension(capture_.get(cv::CAP_PROP_FRAME_WIDTH));
    }
    catch (...)
    {
        return 0;
    }
}

int RecordedFrameSource::height() const
{
    if (!capture_.isOpened())
        return 0;

    try
    {
        return checkedDimension(capture_.get(cv::CAP_PROP_FRAME_HEIGHT));
    }
    catch (...)
    {
        return 0;
    }
}

double RecordedFrameSource::durationSeconds() const
{
    if (!capture_.isOpened())
        return 0.0;

    try
    {
        const double frameRate = fps();
        const double count = capture_.get(cv::CAP_PROP_FRAME_COUNT);
        if (!isFinitePositive(frameRate) || !isFinitePositive(count))
            return 0.0;

        const double duration = count / frameRate;
        return isFinitePositive(duration) ? duration : 0.0;
    }
    catch (...)
    {
        return 0.0;
    }
}

std::uint64_t RecordedFrameSource::frameCount() const
{
    if (!capture_.isOpened())
        return 0;

    try
    {
        return checkedUnsignedCount(capture_.get(cv::CAP_PROP_FRAME_COUNT));
    }
    catch (...)
    {
        return 0;
    }
}

double RecordedFrameSource::positionMilliseconds() const
{
    if (!capture_.isOpened())
        return 0.0;

    try
    {
        const double value = capture_.get(cv::CAP_PROP_POS_MSEC);
        return std::isfinite(value) && value >= 0.0 ? value : 0.0;
    }
    catch (...)
    {
        return 0.0;
    }
}

std::uint64_t RecordedFrameSource::currentFrameNumber() const
{
    if (!capture_.isOpened())
        return 0;

    try
    {
        const double nextFrame = capture_.get(cv::CAP_PROP_POS_FRAMES);
        const auto nextFrameCount = checkedUnsignedCount(nextFrame);
        if (nextFrameCount > 0U)
            return nextFrameCount - 1U;

        const double frameRate = fps();
        const double position = positionMilliseconds();
        if (!isFinitePositive(frameRate) || !std::isfinite(position))
            return 0;

        const double estimate = std::floor(position * frameRate / 1000.0);
        const auto estimatedCount = checkedUnsignedCount(estimate + 1.0);
        return estimatedCount > 0U ? estimatedCount - 1U : 0U;
    }
    catch (...)
    {
        return 0;
    }
}

bool RecordedFrameSource::reopenAndSeekFrame(double framePosition)
{
    capture_.release();
    if (!capture_.open(filePath_) || !capture_.isOpened())
        return false;

    return capture_.set(cv::CAP_PROP_POS_FRAMES, framePosition);
}

bool RecordedFrameSource::seekMilliseconds(double milliseconds)
{
    assertValidRangeState(rangeStartMilliseconds_, rangeEndMilliseconds_);
    if (!capture_.isOpened() || !std::isfinite(milliseconds) ||
        milliseconds < 0.0)
    {
        return false;
    }

    if (rangeEndMilliseconds_ > rangeStartMilliseconds_ &&
        (milliseconds < rangeStartMilliseconds_ ||
         milliseconds >= rangeEndMilliseconds_))
    {
        return false;
    }

    return seekMillisecondsInternal(milliseconds);
}

bool RecordedFrameSource::seekMillisecondsInternal(double milliseconds)
{
    try
    {
        const double durationMilliseconds = durationSeconds() * 1000.0;
        if (isFinitePositive(durationMilliseconds))
            milliseconds = std::min(milliseconds, durationMilliseconds);

        const double frameRate = fps();
        if (!isFinitePositive(frameRate))
            return false;

        const double framePosition = std::ceil(
            milliseconds * frameRate / 1000.0 - 1.0e-9);
        if (!std::isfinite(framePosition) || framePosition < 0.0 ||
            framePosition >= static_cast<double>(
                std::numeric_limits<std::uint64_t>::max()))
        {
            return false;
        }

        const double count = capture_.get(cv::CAP_PROP_FRAME_COUNT);
        const double nextFrame = capture_.get(cv::CAP_PROP_POS_FRAMES);
        const double currentPosition = positionMilliseconds();
        const bool reachedEnd =
            (isFinitePositive(count) && std::isfinite(nextFrame) &&
             nextFrame >= count - 0.5) ||
            (isFinitePositive(durationMilliseconds) &&
             std::isfinite(currentPosition) &&
             currentPosition >= durationMilliseconds - 0.5);

        if (reachedEnd)
            return reopenAndSeekFrame(framePosition);

        if (capture_.set(cv::CAP_PROP_POS_MSEC, milliseconds))
            return true;

        if (capture_.set(cv::CAP_PROP_POS_FRAMES, framePosition))
            return true;

        return reopenAndSeekFrame(framePosition);
    }
    catch (...)
    {
        return false;
    }
}

bool RecordedFrameSource::setRangeMilliseconds(
    double startMilliseconds,
    double endMilliseconds)
{
    assertValidRangeState(rangeStartMilliseconds_, rangeEndMilliseconds_);
    if (!capture_.isOpened() || !std::isfinite(startMilliseconds) ||
        !std::isfinite(endMilliseconds) || startMilliseconds < 0.0 ||
        endMilliseconds <= startMilliseconds)
    {
        return false;
    }

    const double durationMilliseconds = durationSeconds() * 1000.0;
    if (!isFinitePositive(durationMilliseconds))
        return false;

    if (startMilliseconds >= durationMilliseconds ||
        endMilliseconds > durationMilliseconds)
    {
        return false;
    }

    // Commit the new range only after the decoder accepts the requested start.
    if (!seekMillisecondsInternal(startMilliseconds))
        return false;

    rangeStartMilliseconds_ = startMilliseconds;
    rangeEndMilliseconds_ = endMilliseconds;
    assertValidRangeState(rangeStartMilliseconds_, rangeEndMilliseconds_);
    return true;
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

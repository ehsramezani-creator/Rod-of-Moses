#include "Adaptor/InputFrameAdapter.h"

#include <utility>

namespace adaptor
{

bool InputFrameAdapter::submitFrame(
    const framecore::StandardFrame& frame,
    const QString& sourceLabel,
    bool sourceConnected)
{
    if (!frame.isValid() || sourceLabel.trimmed().isEmpty())
        return false;

    // Create an independent image allocation before changing adapter state.
    framecore::StandardFrame ownedFrame = frame;
    ownedFrame.image = frame.image.clone();

    if (ownedFrame.image.empty())
        return false;

    double nextMeasuredFps = 0.0;

    if (previousCaptureTime_ != std::chrono::steady_clock::time_point{})
    {
        const double elapsedSeconds = std::chrono::duration<double>(
            ownedFrame.capturedAt - previousCaptureTime_).count();

        if (elapsedSeconds > 0.0)
            nextMeasuredFps = 1.0 / elapsedSeconds;
    }

    InputFrameInfo info;
    info.sourceName = sourceLabel;
    info.connectionStatus = sourceConnected
        ? QStringLiteral("Connected")
        : QStringLiteral("Source status unavailable");
    info.width = ownedFrame.image.cols;
    info.height = ownedFrame.image.rows;
    info.fps = nextMeasuredFps;
    info.pixelFormat = QStringLiteral("BGR8 (CV_8UC3)");
    info.colorSpace = QStringLiteral("BGR (standardized)");
    info.frameNumber = static_cast<quint64>(ownedFrame.sequence);

    const auto captureMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            ownedFrame.capturedAt.time_since_epoch()).count();

    info.captureTimestamp =
        QStringLiteral("steady_clock +%1 ms").arg(captureMilliseconds);
    info.frameAvailable = true;

    // Commit the frame and its metadata together after preparation succeeds.
    latestFrame_ = std::move(ownedFrame);
    latestInfo_ = std::move(info);
    previousCaptureTime_ = frame.capturedAt;
    measuredFps_ = nextMeasuredFps;

    return true;
}

const framecore::StandardFrame* InputFrameAdapter::latestFrame() const noexcept
{
    return hasFrame() ? &latestFrame_ : nullptr;
}

bool InputFrameAdapter::hasFrame() const noexcept
{
    return latestInfo_.frameAvailable && latestFrame_.isValid();
}

const InputFrameInfo& InputFrameAdapter::latestInfo() const noexcept
{
    return latestInfo_;
}

void InputFrameAdapter::clear() noexcept
{
    latestFrame_ = framecore::StandardFrame{};
    latestInfo_ = InputFrameInfo{};
    previousCaptureTime_ = std::chrono::steady_clock::time_point{};
    measuredFps_ = 0.0;
}

} // namespace adaptor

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

    if (previousCaptureTime_ != std::chrono::steady_clock::time_point{})
    {
        const double elapsedSeconds = std::chrono::duration<double>(
            frame.capturedAt - previousCaptureTime_).count();

        if (elapsedSeconds > 0.0)
            measuredFps_ = 1.0 / elapsedSeconds;
    }

    previousCaptureTime_ = frame.capturedAt;
    latestFrame_ = frame;

    InputFrameInfo info;
    info.sourceName = sourceLabel;
    info.connectionStatus = sourceConnected
        ? QStringLiteral("Connected")
        : QStringLiteral("Source status unavailable");
    info.width = frame.image.cols;
    info.height = frame.image.rows;
    info.fps = measuredFps_;
    info.pixelFormat = QStringLiteral("BGR8 (CV_8UC3)");
    info.colorSpace = QStringLiteral("BGR (standardized)");
    info.frameNumber = static_cast<quint64>(frame.sequence);

    const auto captureMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            frame.capturedAt.time_since_epoch()).count();
    info.captureTimestamp =
        QStringLiteral("steady_clock +%1 ms").arg(captureMilliseconds);
    info.frameAvailable = true;

    latestInfo_ = std::move(info);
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

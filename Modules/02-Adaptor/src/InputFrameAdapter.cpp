#include "Adaptor/InputFrameAdapter.h"

#include <utility>

namespace
{
QString toQString(const std::string& value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

QString sourceKindName(framecore::SourceKind value)
{
    switch (value)
    {
    case framecore::SourceKind::Camera: return QStringLiteral("Camera");
    case framecore::SourceKind::ScreenCapture: return QStringLiteral("ScreenCapture");
    case framecore::SourceKind::RecordedFile: return QStringLiteral("RecordedFile");
    case framecore::SourceKind::NetworkStream: return QStringLiteral("NetworkStream");
    default: return QStringLiteral("Unknown");
    }
}

QString connectionKindName(framecore::ConnectionKind value)
{
    switch (value)
    {
    case framecore::ConnectionKind::USB: return QStringLiteral("USB");
    case framecore::ConnectionKind::WiFi: return QStringLiteral("WiFi");
    case framecore::ConnectionKind::Network: return QStringLiteral("Network");
    case framecore::ConnectionKind::VirtualDevice: return QStringLiteral("VirtualDevice");
    case framecore::ConnectionKind::LocalDevice: return QStringLiteral("LocalDevice");
    case framecore::ConnectionKind::File: return QStringLiteral("File");
    default: return QStringLiteral("Unknown");
    }
}
}


namespace adaptor
{

bool InputFrameAdapter::submitFrame(
    const framecore::StandardFrame& frame,
    const QString& sourceLabel,
    bool sourceConnected)
{
    framecore::SourceDescriptor descriptor;
    descriptor.displayName = sourceLabel.toStdString();
    descriptor.available = sourceConnected;
    return submitFrame(frame, descriptor, sourceLabel, sourceConnected);
}

bool InputFrameAdapter::submitFrame(
    const framecore::StandardFrame& frame,
    const framecore::SourceDescriptor& sourceDescriptor,
    const QString& sourceLabel,
    bool sourceConnected)
{
    if (!frame.isValid() || sourceLabel.trimmed().isEmpty())
        return false;

    // StandardFrame's copy constructor creates an independent image buffer.
    framecore::StandardFrame ownedFrame = frame;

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
    info.sourceDisplayName = sourceDescriptor.displayName.empty()
        ? sourceLabel : toQString(sourceDescriptor.displayName);
    info.sourceId = sourceDescriptor.sourceId.empty()
        ? QStringLiteral("Unavailable") : toQString(sourceDescriptor.sourceId);
    info.sourceKind = sourceKindName(sourceDescriptor.sourceKind);
    info.connectionKind = connectionKindName(sourceDescriptor.connectionKind);
    info.backendId = sourceDescriptor.backendId.empty()
        ? QStringLiteral("Unknown") : toQString(sourceDescriptor.backendId);
    info.identityStable = sourceDescriptor.identityStable;
    info.connectionStatus = sourceConnected && sourceDescriptor.available
        ? QStringLiteral("Connected")
        : QStringLiteral("Disconnected");
    info.width = ownedFrame.image.cols;
    info.height = ownedFrame.image.rows;
    info.nominalFps = sourceDescriptor.nominalFps;
    info.fps = nextMeasuredFps;
    info.pixelFormat = QStringLiteral("BGR8 (CV_8UC3)");
    info.colorSpace = QStringLiteral("BGR (standardized)");
    info.frameNumber = static_cast<quint64>(ownedFrame.displayFrameNumber != 0
        ? ownedFrame.displayFrameNumber : ownedFrame.sequence);

    const auto captureMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            ownedFrame.capturedAt.time_since_epoch()).count();

    info.captureTimestamp =
        QStringLiteral("steady_clock +%1 ms").arg(captureMilliseconds);
    info.frameAvailable = true;

    // Commit the frame and its metadata together after preparation succeeds.
    latestFrame_ = std::move(ownedFrame);
    latestInfo_ = std::move(info);
    latestSourceDescriptor_ = sourceDescriptor;
    previousCaptureTime_ = frame.capturedAt;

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

const framecore::SourceDescriptor& InputFrameAdapter::latestSourceDescriptor() const noexcept
{
    return latestSourceDescriptor_;
}

void InputFrameAdapter::clear() noexcept
{
    latestFrame_ = framecore::StandardFrame{};
    latestInfo_ = InputFrameInfo{};
    latestSourceDescriptor_ = framecore::SourceDescriptor{};
    previousCaptureTime_ = std::chrono::steady_clock::time_point{};
}

} // namespace adaptor

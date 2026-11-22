#pragma once

#include <QString>
#include <QtGlobal>

namespace adaptor
{

// Descriptive metadata for the most recently accepted standardized frame.
// This type intentionally contains no GUI widgets or capture-source objects.
struct InputFrameInfo
{
    QString sourceName = QStringLiteral("Unknown");
    QString sourceDisplayName = QStringLiteral("Unknown");
    QString connectionStatus = QStringLiteral("Not connected");
    QString sourceId = QStringLiteral("Unavailable");
    QString sourceKind = QStringLiteral("Unknown");
    QString connectionKind = QStringLiteral("Unknown");
    QString backendId = QStringLiteral("Unknown");
    bool identityStable = false;

    int width = 0;
    int height = 0;
    double nominalFps = 0.0;
    double fps = 0.0; // measured from capturedAt intervals

    QString pixelFormat = QStringLiteral("Unknown");
    QString colorSpace = QStringLiteral("Unknown");

    quint64 frameNumber = 0;
    QString captureTimestamp = QStringLiteral("Not available");

    bool frameAvailable = false;
};

} // namespace adaptor

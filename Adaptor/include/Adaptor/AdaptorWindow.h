#pragma once

#include <QWidget>
#include <QString>
#include <QtGlobal>

class QLabel;

namespace adaptor
{

// Describes the most recently received input frame for GUI display.
// Values must be populated from a real source; unknown values stay explicit.
struct InputFrameInfo
{
    QString sourceName = QStringLiteral("Unknown");
    QString connectionStatus = QStringLiteral("Not connected");

    int width = 0;
    int height = 0;
    double fps = 0.0;

    QString pixelFormat = QStringLiteral("Unknown");
    QString colorSpace = QStringLiteral("Unknown");

    quint64 frameNumber = 0;
    QString captureTimestamp = QStringLiteral("Not available");

    bool frameAvailable = false;
};

class AdaptorWindow final : public QWidget
{
public:
    explicit AdaptorWindow(QWidget* parent = nullptr);

    // Updates the input information shown by the GUI.
    void setInputFrameInfo(const InputFrameInfo& info);

    // Clears frame-specific values when no frame is available.
    void clearInputFrameInfo();

private:
    void updateInputInformationLabels();

    QLabel* sourceValueLabel_ = nullptr;
    QLabel* connectionValueLabel_ = nullptr;
    QLabel* resolutionValueLabel_ = nullptr;
    QLabel* fpsValueLabel_ = nullptr;
    QLabel* pixelFormatValueLabel_ = nullptr;
    QLabel* colorSpaceValueLabel_ = nullptr;
    QLabel* frameNumberValueLabel_ = nullptr;
    QLabel* timestampValueLabel_ = nullptr;
    QLabel* implementationStatusLabel_ = nullptr;

    InputFrameInfo inputFrameInfo_;
};

} // namespace adaptor

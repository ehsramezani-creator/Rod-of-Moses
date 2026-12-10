#include "Adaptor/AdaptorWindow.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace adaptor
{

AdaptorWindow::AdaptorWindow(QWidget* parent)
    : QWidget(parent)
{
    setWindowFlag(Qt::Window, true);
    setWindowTitle(QStringLiteral("Adaptor"));
    resize(520, 720);
    setMinimumSize(420, 520);

    auto* mainLayout = new QVBoxLayout(this);

    auto* titleLabel = new QLabel("Video Stream Adaptor", this);
    titleLabel->setStyleSheet("font-size: 20px; font-weight: bold;");
    mainLayout->addWidget(titleLabel);

    auto* descriptionLabel = new QLabel(
        "Input stream information and properties of the latest frame.",
        this);
    descriptionLabel->setWordWrap(true);
    mainLayout->addWidget(descriptionLabel);

    auto* inputGroup = new QGroupBox("Input Image Information", this);
    auto* formLayout = new QFormLayout(inputGroup);

    sourceValueLabel_ = new QLabel(inputGroup);
    connectionValueLabel_ = new QLabel(inputGroup);
    sourceKindValueLabel_ = new QLabel(inputGroup);
    connectionKindValueLabel_ = new QLabel(inputGroup);
    sourceIdValueLabel_ = new QLabel(inputGroup);
    backendValueLabel_ = new QLabel(inputGroup);
    identityValueLabel_ = new QLabel(inputGroup);
    resolutionValueLabel_ = new QLabel(inputGroup);
    nominalFpsValueLabel_ = new QLabel(inputGroup);
    fpsValueLabel_ = new QLabel(inputGroup);
    targetFpsValueLabel_ = new QLabel(inputGroup);
    actualOutputFpsValueLabel_ = new QLabel(inputGroup);
    pixelFormatValueLabel_ = new QLabel(inputGroup);
    colorSpaceValueLabel_ = new QLabel(inputGroup);
    frameNumberValueLabel_ = new QLabel(inputGroup);
    timestampValueLabel_ = new QLabel(inputGroup);

    formLayout->addRow("Input Source:", sourceValueLabel_);
    sourceDisplayNameValueLabel_ = new QLabel(inputGroup);
    formLayout->addRow("Source Display Name:", sourceDisplayNameValueLabel_);
    formLayout->addRow("Connection Status:", connectionValueLabel_);
    formLayout->addRow("Source Kind:", sourceKindValueLabel_);
    formLayout->addRow("Connection Kind:", connectionKindValueLabel_);
    formLayout->addRow("Source ID:", sourceIdValueLabel_);
    formLayout->addRow("Capture Backend:", backendValueLabel_);
    formLayout->addRow("Stable Identity:", identityValueLabel_);
    formLayout->addRow("Resolution:", resolutionValueLabel_);
    formLayout->addRow("Nominal Source FPS:", nominalFpsValueLabel_);
    formLayout->addRow("Measured Input FPS:", fpsValueLabel_);
    formLayout->addRow("Requested Delivery Cap:", targetFpsValueLabel_);
    formLayout->addRow("Actual Delivered FPS:", actualOutputFpsValueLabel_);
    formLayout->addRow("Pixel Format:", pixelFormatValueLabel_);
    formLayout->addRow("Color Space:", colorSpaceValueLabel_);
    formLayout->addRow("Frame Number:", frameNumberValueLabel_);
    formLayout->addRow("Capture Timestamp (monotonic):", timestampValueLabel_);
    mainLayout->addWidget(inputGroup);

    auto* statusGroup = new QGroupBox("Implementation Status", this);
    auto* statusLayout = new QVBoxLayout(statusGroup);
    resetButton_ = new QPushButton("Reset Adaptor Stream", statusGroup);
    resetButton_->setToolTip("Clear Adaptor input and pending temporal output; begin a new stream at the current source position.");
    statusLayout->addWidget(resetButton_);
    implementationStatusLabel_ = new QLabel(statusGroup);
    implementationStatusLabel_->setWordWrap(true);
    statusLayout->addWidget(implementationStatusLabel_);
    mainLayout->addWidget(statusGroup);

    mainLayout->addStretch();
    clearInputFrameInfo();
}

void AdaptorWindow::setInputFrameInfo(const InputFrameInfo& info)
{
    inputFrameInfo_ = info;
    updateInputInformationLabels();
}

void AdaptorWindow::setTemporalStats(const TemporalController::Stats& stats)
{
    targetFpsValueLabel_->setText(stats.targetFps > 0.0
        ? QStringLiteral("%1 FPS").arg(stats.targetFps, 0, 'f', 2)
        : QStringLiteral("No cap"));
    actualOutputFpsValueLabel_->setText(stats.delivered > 1 && stats.actualOutputFps > 0.0
        ? QStringLiteral("%1 FPS").arg(stats.actualOutputFps, 0, 'f', 2)
        : QStringLiteral("Measuring"));
}

void AdaptorWindow::clearInputFrameInfo()
{
    inputFrameInfo_ = InputFrameInfo{};
    updateInputInformationLabels();
    setTemporalStats(TemporalController::Stats{});
}

QPushButton* AdaptorWindow::resetButton() const noexcept
{
    return resetButton_;
}

void AdaptorWindow::updateInputInformationLabels()
{
    sourceValueLabel_->setText(
        inputFrameInfo_.sourceName.isEmpty()
            ? QStringLiteral("Unknown")
            : inputFrameInfo_.sourceName);

    connectionValueLabel_->setText(
        inputFrameInfo_.connectionStatus.isEmpty()
            ? QStringLiteral("Unknown")
            : inputFrameInfo_.connectionStatus);

    sourceDisplayNameValueLabel_->setText(
        inputFrameInfo_.sourceDisplayName.isEmpty()
            ? QStringLiteral("Unknown")
            : inputFrameInfo_.sourceDisplayName);
    sourceKindValueLabel_->setText(inputFrameInfo_.sourceKind);
    connectionKindValueLabel_->setText(inputFrameInfo_.connectionKind);
    sourceIdValueLabel_->setText(inputFrameInfo_.sourceId);
    backendValueLabel_->setText(inputFrameInfo_.backendId);
    identityValueLabel_->setText(inputFrameInfo_.identityStable
        ? QStringLiteral("Stable") : QStringLiteral("Not guaranteed"));

    if (inputFrameInfo_.frameAvailable
        && inputFrameInfo_.width > 0
        && inputFrameInfo_.height > 0)
    {
        resolutionValueLabel_->setText(
            QStringLiteral("%1 x %2")
                .arg(inputFrameInfo_.width)
                .arg(inputFrameInfo_.height));
    }
    else
    {
        resolutionValueLabel_->setText(QStringLiteral("Not available"));
    }

    if (inputFrameInfo_.nominalFps > 0.0)
    {
        nominalFpsValueLabel_->setText(
            QStringLiteral("%1 FPS").arg(inputFrameInfo_.nominalFps, 0, 'f', 2));
    }
    else
    {
        nominalFpsValueLabel_->setText(QStringLiteral("Unknown"));
    }

    if (inputFrameInfo_.frameAvailable && inputFrameInfo_.fps > 0.0)
    {
        fpsValueLabel_->setText(
            QStringLiteral("%1 FPS").arg(inputFrameInfo_.fps, 0, 'f', 2));
    }
    else
    {
        fpsValueLabel_->setText(QStringLiteral("Not available"));
    }

    pixelFormatValueLabel_->setText(
        inputFrameInfo_.pixelFormat.isEmpty()
            ? QStringLiteral("Unknown")
            : inputFrameInfo_.pixelFormat);

    colorSpaceValueLabel_->setText(
        inputFrameInfo_.colorSpace.isEmpty()
            ? QStringLiteral("Unknown")
            : inputFrameInfo_.colorSpace);

    if (inputFrameInfo_.frameAvailable)
    {
        frameNumberValueLabel_->setText(
            QString::number(inputFrameInfo_.frameNumber));
        timestampValueLabel_->setText(
            inputFrameInfo_.captureTimestamp.isEmpty()
                ? QStringLiteral("Not available")
                : inputFrameInfo_.captureTimestamp);
    }
    else
    {
        frameNumberValueLabel_->setText(QStringLiteral("Not available"));
        timestampValueLabel_->setText(QStringLiteral("Not available"));
    }

    implementationStatusLabel_->setText(
        inputFrameInfo_.frameAvailable
            ? QStringLiteral("Receiving frames from the active input source.")
            : QStringLiteral("No live frame is currently available."));
}

} // namespace adaptor

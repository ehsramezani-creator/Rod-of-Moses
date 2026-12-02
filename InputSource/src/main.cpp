#include <QApplication>
#include <QFileInfo>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QFormLayout>
#include <QLabel>
#include <QRadioButton>
#include <QPushButton>
#include <QMessageBox>
#include <QFileDialog>
#include <QButtonGroup>
#include <QComboBox>
#include <QTimer>
#include <QImage>
#include <QPixmap>
#include <QCloseEvent>
#include <QGroupBox>
#include <QSizePolicy>
#include <QVariant>
#include <QDoubleSpinBox>
#include <QSlider>
#include <QPainter>
#include <QPolygon>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QByteArray>
#include <QEvent>
#include <QPaintEvent>
#include <QColor>
#include <QPen>
#include <QRect>
#include <QPoint>
#include <QScrollArea>
#include <QCheckBox>
#include <QPointF>
#include <optional>

#include "WebcamFrameSource.h"
#include "RecordedFrameSource.h"
#include "FrameManager.h"
#include "Adaptor/AdaptorProcessor.h"
#include "Adaptor/AlgorithmInputSpec.h"
#include "Adaptor/ProcessingProfile.h"
#include "Adaptor/AdaptorWindow.h"
#include "AlgorithmManagement/AlgorithmManagementWindow.h"
#include "AdaptorForwardingGate.h"
#ifdef _WIN32
#include "CapturePipeline.h"
#include <QThread>
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <functional>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
class TimeRangeSlider final : public QSlider
{
public:
    explicit TimeRangeSlider(QWidget* parent = nullptr)
        : QSlider(Qt::Horizontal, parent)
    {
        setMinimumHeight(24);
    }

    void setRangeMarkers(double startFraction, double endFraction, int activeMarker)
    {
        startFraction_ = std::clamp(startFraction, 0.0, 1.0);
        endFraction_ = std::clamp(endFraction, 0.0, 1.0);
        activeMarker_ = activeMarker;
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QSlider::paintEvent(event);
        if (!isEnabled())
            return;

        QStyleOptionSlider option;
        initStyleOption(&option);
        const QRect groove = style()->subControlRect(
            QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
        if (groove.width() <= 1)
            return;

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const auto drawMarker = [&](double fraction, const QColor& color, bool active)
        {
            const int x = groove.left() + static_cast<int>(
                std::lround(fraction * (groove.width() - 1)));
            const int tipY = groove.center().y() + 1;
            QPolygon triangle;
            triangle << QPoint(x, tipY) << QPoint(x - 6, tipY - 9)
                     << QPoint(x + 6, tipY - 9);
            painter.setPen(QPen(active ? QColor(255, 255, 255) : color,
                                active ? 2 : 1));
            painter.setBrush(color);
            painter.drawPolygon(triangle);
        };
        drawMarker(startFraction_, QColor(40, 190, 100), activeMarker_ == 1);
        drawMarker(endFraction_, QColor(235, 75, 75), activeMarker_ == 2);
    }

private:
    double startFraction_ = 0.0;
    double endFraction_ = 1.0;
    int activeMarker_ = 0;
};
}


namespace
{
// Compact status glyphs based on the Lucide wifi-off and radio-tower icon concepts.
QPixmap createConnectionIcon(bool online, const QColor& color)
{
    QPixmap pixmap(28, 28);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);

    if (online)
    {
        painter.drawArc(QRect(3, 2, 22, 22), 35 * 16, 110 * 16);
        painter.drawArc(QRect(7, 5, 14, 14), 35 * 16, 110 * 16);
        painter.drawEllipse(QPointF(14, 9), 2.0, 2.0);
        painter.drawLine(QPointF(14, 12), QPointF(9, 25));
        painter.drawLine(QPointF(14, 12), QPointF(19, 25));
        painter.drawLine(QPointF(10, 22), QPointF(18, 22));
    }
    else
    {
        painter.drawArc(QRect(3, 3, 22, 22), 35 * 16, 110 * 16);
        painter.drawArc(QRect(7, 7, 14, 14), 35 * 16, 110 * 16);
        painter.drawLine(QPointF(4, 4), QPointF(24, 24));
    }
    return pixmap;
}
} // namespace

#ifdef _WIN32
struct WindowEntry
{
    HWND handle = nullptr;
    QString title;
};

static BOOL CALLBACK enumerateTopLevelWindows(HWND hwnd, LPARAM parameter)
{
    auto* windows = reinterpret_cast<std::vector<WindowEntry>*>(parameter);
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr)
        return TRUE;

    const int length = GetWindowTextLengthW(hwnd);
    if (length <= 0)
        return TRUE;

    std::wstring title(static_cast<std::size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(hwnd, title.data(), length + 1);
    if (copied > 0)
    {
        title.resize(static_cast<std::size_t>(copied));
        windows->push_back({hwnd, QString::fromWCharArray(title.c_str())});
    }
    return TRUE;
}
#endif

class MainWindow final : public QWidget
{
public:
    explicit MainWindow(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setWindowTitle(QStringLiteral("Rod of Moses — v") + QString::fromLatin1(INPUTSOURCE_APP_VERSION));
        resize(1000, 800);
        setMinimumSize(760, 620);

        auto* mainLayout = new QVBoxLayout(this);
        auto* title = new QLabel(QStringLiteral("Select Input Source — v") + QString::fromLatin1(INPUTSOURCE_APP_VERSION));
        title->setStyleSheet("font-size: 18px; font-weight: bold;");
        mainLayout->addWidget(title);

        sourceGroupBox_ = new QGroupBox("Input Source");
        auto* sourceLayout = new QGridLayout(sourceGroupBox_);
        sourceLayout->setColumnStretch(2, 1);
        sourceGroup_ = new QButtonGroup(this);
        directOption_ = new QRadioButton("Direct");
        webcamOption_ = new QRadioButton("WEBCam");
        recordedOption_ = new QRadioButton("Recorded");
        sourceGroup_->addButton(directOption_, 1);
        sourceGroup_->addButton(recordedOption_, 2);
        sourceGroup_->addButton(webcamOption_, 3);

        // Three source rows: Direct/window, WEBCam/camera, Recorded video.
        sourceLayout->addWidget(directOption_, 0, 0);
        sourceLayout->addWidget(new QLabel("Window:"), 0, 1);
        directWindowCombo_ = new QComboBox();
        directWindowCombo_->setMinimumWidth(260);
        sourceLayout->addWidget(directWindowCombo_, 0, 2);
        refreshWindowsButton_ = new QPushButton("Refresh Windows");
        sourceLayout->addWidget(refreshWindowsButton_, 0, 3);

        sourceLayout->addWidget(webcamOption_, 1, 0);
        sourceLayout->addWidget(new QLabel("Camera:"), 1, 1);
        cameraCombo_ = new QComboBox();
        cameraCombo_->setMinimumWidth(260);
        sourceLayout->addWidget(cameraCombo_, 1, 2);
        refreshCamerasButton_ = new QPushButton("Refresh Cameras");
        sourceLayout->addWidget(refreshCamerasButton_, 1, 3);

        sourceLayout->addWidget(recordedOption_, 2, 0);
        auto* playbackControls = new QHBoxLayout();
        browseVideoButton_ = new QPushButton("Browse...");
        browseVideoButton_->setEnabled(false);
        browseVideoButton_->setToolTip("Choose a recorded video file to load.");
        playPauseButton_ = new QPushButton("Play");
        playPauseButton_->setEnabled(false);
        playPauseButton_->setToolTip("Play or pause preview/capture for the selected input source.");
        startTimeSpinBox_ = new QDoubleSpinBox();
        startTimeSpinBox_->setDecimals(3);
        startTimeSpinBox_->setRange(0.0, 0.0);
        startTimeSpinBox_->setSuffix(" s");
        startTimeSpinBox_->setEnabled(false);
        startTimeSpinBox_->setToolTip(
            "Focus this field, then drag the timeline to choose the start time.");
        endTimeSpinBox_ = new QDoubleSpinBox();
        endTimeSpinBox_->setDecimals(3);
        endTimeSpinBox_->setRange(0.0, 0.0);
        endTimeSpinBox_->setSuffix(" s");
        endTimeSpinBox_->setEnabled(false);
        endTimeSpinBox_->setToolTip(
            "Focus this field, then drag the timeline to choose the end time.");
        applyRangeButton_ = new QPushButton("Apply Range");
        applyRangeButton_->setEnabled(false);
        videoInfoLabel_ = new QLabel("No video loaded.");
        playbackControls->addWidget(browseVideoButton_);
        playbackControls->addWidget(new QLabel("Start:"));
        playbackControls->addWidget(startTimeSpinBox_);
        playbackControls->addWidget(new QLabel("End:"));
        playbackControls->addWidget(endTimeSpinBox_);
        playbackControls->addWidget(applyRangeButton_);
        playbackControls->addWidget(videoInfoLabel_, 1);
        sourceLayout->addLayout(playbackControls, 2, 1, 1, 3);

        timelineSlider_ = new TimeRangeSlider();
        timelineSlider_->setRange(0, 1000);
        timelineSlider_->setEnabled(false);
        timelineSlider_->setToolTip(
            "Drag to seek. Focus Start or End time first to select a range endpoint.");
        sourceLayout->addWidget(timelineSlider_, 3, 1, 1, 3);
        mainLayout->addWidget(sourceGroupBox_);

        previewLabel_ = new QLabel(
            "Select an input source. Use Browse to load a recorded video.");
        previewLabel_->setAlignment(Qt::AlignCenter);
        previewLabel_->setMinimumSize(480, 280);
        previewLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        previewLabel_->setStyleSheet(
            "QLabel { background-color: #202020; color: white; border: 1px solid #606060; }");

        auto* previewPanel = new QWidget(this);
        auto* previewLayout = new QVBoxLayout(previewPanel);
        previewLayout->setContentsMargins(0, 0, 0, 0);

        // Overlay stream status inside the preview image area.
        auto* previewStatusLayout = new QHBoxLayout(previewLabel_);
        previewStatusLayout->setContentsMargins(8, 8, 8, 0);
        previewStatusLayout->addStretch();

        offlineStatusWidget_ = new QWidget(previewLabel_);
        auto* offlineLayout = new QHBoxLayout(offlineStatusWidget_);
        offlineLayout->setContentsMargins(4, 0, 4, 0);
        offlineIconLabel_ = new QLabel(offlineStatusWidget_);
        offlineIconLabel_->setPixmap(createConnectionIcon(false, QColor(220, 45, 45)));
        auto* offlineText = new QLabel("ADAPTOR INACTIVE", offlineStatusWidget_);
        offlineText->setStyleSheet("font-weight: bold; color: #e53935;");
        offlineStatusWidget_->setToolTip("Adaptor forwarding is inactive.");
        offlineLayout->addWidget(offlineIconLabel_);
        offlineLayout->addWidget(offlineText);

        onlineStatusWidget_ = new QWidget(previewLabel_);
        auto* onlineLayout = new QHBoxLayout(onlineStatusWidget_);
        onlineLayout->setContentsMargins(4, 0, 4, 0);
        onlineIconLabel_ = new QLabel(onlineStatusWidget_);
        onlineIconLabel_->setPixmap(createConnectionIcon(true, QColor(45, 190, 105)));
        auto* onlineText = new QLabel("ADAPTOR FORWARDING", onlineStatusWidget_);
        onlineText->setStyleSheet("font-weight: bold; color: #2dbd69;");
        onlineStatusWidget_->setToolTip("New source frames are being forwarded to the Adaptor.");
        onlineLayout->addWidget(onlineIconLabel_);
        onlineLayout->addWidget(onlineText);

        previewStatusLayout->addWidget(offlineStatusWidget_);
        previewStatusLayout->addWidget(onlineStatusWidget_);
        previewLayout->addWidget(previewLabel_, 1);

        livePreviewCheckBox_ = new QCheckBox("Live Preview", previewPanel);
        livePreviewCheckBox_->setChecked(true);
        livePreviewCheckBox_->setToolTip(
            "When disabled, skip preview image conversion and rendering while input processing continues.");

        adaptorWindow_ = new adaptor::AdaptorWindow(this);
        auto* adaptorScrollArea = new QScrollArea(this);
        adaptorScrollArea->setWidgetResizable(true);
        adaptorScrollArea->setMinimumWidth(340);
        adaptorScrollArea->setWidget(adaptorWindow_);

        auto* contentLayout = new QHBoxLayout();
        contentLayout->addWidget(previewPanel, 3);
        contentLayout->addWidget(adaptorScrollArea, 2);
        mainLayout->addLayout(contentLayout, 1);

        statusLabel_ = new QLabel("Ready");
        mainLayout->addWidget(statusLabel_);
        adaptorStatusLabel_ = new QLabel("Adaptor: initializing");
        mainLayout->addWidget(adaptorStatusLabel_);
        auto* buttonLayout = new QHBoxLayout();
        algorithmManagerButton_ = new QPushButton("AlgorithmManager");
        algorithmManagerButton_->setEnabled(false);
        algorithmManagerButton_->setToolTip(
            "Open the separate Algorithm Management window while Adaptor is active.");
        buttonLayout->addWidget(algorithmManagerButton_);
        confirmButton_ = new QPushButton("Active Adaptor");
        confirmButton_->setToolTip(
            "Start sending the currently previewed source frames to the Adaptor.");
        stopButton_ = new QPushButton("Stop");
        updateStopButtonState();
        buttonLayout->addWidget(playPauseButton_);
        buttonLayout->addWidget(livePreviewCheckBox_);
        buttonLayout->addWidget(confirmButton_);
        buttonLayout->addWidget(stopButton_);
        buttonLayout->addStretch();
        mainLayout->addLayout(buttonLayout);

        frameTimer_ = new QTimer(this);
        frameTimer_->setInterval(30);
        statusRefreshTimer_ = new QTimer(this);
        statusRefreshTimer_->setInterval(500);
        connect(statusRefreshTimer_, &QTimer::timeout, this, [this]()
        {
            updateAdaptorForwardingStatusWidgets();
        });
        statusRefreshTimer_->start();
        frameTimer_->setTimerType(Qt::PreciseTimer);
        initializeAdaptor();

        startTimeSpinBox_->installEventFilter(this);
        endTimeSpinBox_->installEventFilter(this);

        connect(refreshCamerasButton_, &QPushButton::clicked,
                this, [this]() { discoverCameras(); updatePlaybackButtonState(); });
        connect(refreshWindowsButton_, &QPushButton::clicked,
                this, [this]() { discoverWindows(); updatePlaybackButtonState(); });
        connect(webcamOption_, &QRadioButton::toggled, this, [this](bool checked)
        {
            cameraCombo_->setEnabled(checked && !anySourceActive());
            refreshCamerasButton_->setEnabled(checked && !anySourceActive());
            if (!checked && webcamSourceActive())
                stopCamera();
        });
        connect(recordedOption_, &QRadioButton::toggled, this, [this](bool checked)
        {
            setRecordedControlsEnabled(checked && recordedIsOpen());
            if (!checked && recordedSessionExists())
                stopRecorded();
        });
        connect(directOption_, &QRadioButton::toggled, this, [this](bool checked)
        {
            directWindowCombo_->setEnabled(checked && !anySourceActive());
            refreshWindowsButton_->setEnabled(checked && !anySourceActive());
            if (!checked && directSourceActive())
                stopDirect();
        });
        connect(algorithmManagerButton_, &QPushButton::clicked,
                this, [this]() { openAlgorithmManagerWindow(); });
        connect(confirmButton_, &QPushButton::clicked,
                this, [this]() { toggleAdaptorForwarding(); });
        connect(browseVideoButton_, &QPushButton::clicked,
                this, [this]() { browseRecorded(); });
        connect(stopButton_, &QPushButton::clicked, this, [this]()
        {
            if (!canStopSource())
            {
                QMessageBox::information(this, "Adaptor Active",
                    "Deactivate Adaptor before stopping the input source.");
                updateStopButtonState();
                return;
            }

            switch (sourceGroup_->checkedId())
            {
            case 1: stopDirect(); break;
            case 2: stopRecordedStream(); break;
            case 3: stopCamera(); break;
            default: return;
            }

            setSourceSelectionEnabled(true);
            updateAdaptorButtonState();
            statusLabel_->setText("Input source stopped. Adaptor data and results are retained.");
        });
#ifndef _WIN32
        connect(frameTimer_, &QTimer::timeout, this, [this]() { updatePreview(); });
#endif
        connect(adaptorWindow_->resetButton(), &QPushButton::clicked,
                this, [this]() { resetAdaptorStream(); });
        connect(livePreviewCheckBox_, &QCheckBox::toggled, this, [this](bool enabled)
        {
            if (!enabled)
            {
                previewLabel_->setPixmap(QPixmap());
                previewLabel_->setText("Live Preview disabled.");
            }
            else if (latestSourceFrame_)
                renderPreviewFrame(*latestSourceFrame_);
            else
                previewLabel_->setText("Waiting for the next input frame...");
        });
        connect(playPauseButton_, &QPushButton::clicked,
                this, [this]() { toggleSourcePlayback(); });
        connect(applyRangeButton_, &QPushButton::clicked,
                this, [this]() { applyRecordedRange(); });
        connect(startTimeSpinBox_, qOverload<double>(&QDoubleSpinBox::valueChanged),
                this, [this](double) { updateTimelineMarkers(); });
        connect(endTimeSpinBox_, qOverload<double>(&QDoubleSpinBox::valueChanged),
                this, [this](double) { updateTimelineMarkers(); });
        connect(timelineSlider_, &QSlider::sliderPressed, this, [this]()
        {
            isSeeking_ = true;
            // Pause playback while the user scrubs so the preview follows the cursor.
            pauseSourcePlayback();
            playPauseButton_->setText("Play");
            updateAdaptorForwardingStatusFromPlayback();
        });
        connect(timelineSlider_, &QSlider::sliderMoved, this, [this](int position)
        {
            if (!recordedIsOpen())
                return;
            const double selectedMs = positionToMilliseconds(position);
            if (activeRangeSpinBox_)
            {
                activeRangeSpinBox_->setValue(selectedMs / 1000.0);
                updateTimelineMarkers();
            }

            // Decode and display a frame at the current timeline position while dragging.
            previewRecordedAtPosition(selectedMs);

            if (activeRangeSpinBox_)
            {
                statusLabel_->setText(QString("Selecting %1: %2 s")
                    .arg(activeRangeSpinBox_ == startTimeSpinBox_ ? "start" : "end")
                    .arg(selectedMs / 1000.0, 0, 'f', 3));
            }
            else
            {
                statusLabel_->setText(QString("Preview at %1 s. Press Play to resume.")
                    .arg(selectedMs / 1000.0, 0, 'f', 3));
            }
        });
        connect(timelineSlider_, &QSlider::sliderReleased, this, [this]()
        {
            isSeeking_ = false;
            if (!recordedIsOpen())
                return;
            if (activeRangeSpinBox_)
            {
                const double selectedMs = positionToMilliseconds(timelineSlider_->value());
                activeRangeSpinBox_->setValue(selectedMs / 1000.0);
                const QString endpoint = activeRangeSpinBox_ == startTimeSpinBox_
                    ? "Start time" : "End time";
                activeRangeSpinBox_ = nullptr;
                updateTimelineMarkers();
                setSliderToCurrentPosition();
                statusLabel_->setText(QString("%1 set to %2 s. Press Apply Range.")
                    .arg(endpoint).arg(selectedMs / 1000.0, 0, 'f', 3));
                return;
            }
            seekRecorded(timelineSlider_->value());
        });

        cameraCombo_->setEnabled(false);
        refreshCamerasButton_->setEnabled(false);
        directWindowCombo_->setEnabled(false);
        refreshWindowsButton_->setEnabled(false);
        setRecordedControlsEnabled(false);
        updateAdaptorForwardingStatus(false);
        updateAdaptorButtonState();
        discoverCameras();
#ifdef _WIN32
        discoverWindows();
#else
        directWindowCombo_->addItem("Available on Windows only");
#endif
#ifdef _WIN32
        capturePipeline_ = new inputsource::CapturePipeline(
            this, [this](inputsource::CapturePipeline::Event event)
            {
                handlePipelineEvent(std::move(event));
            });
        capturePipeline_->moveToThread(&pipelineThread_);
        QObject::connect(&pipelineThread_, &QThread::finished,
            capturePipeline_, &QObject::deleteLater);
        QObject::connect(&pipelineThread_, &QThread::finished, this, [this]()
        {
            capturePipeline_ = nullptr;
            if (closeAfterPipelineShutdown_)
                close();
        });
        pipelineThread_.start();
        capturePipeline_->initialize();
#endif
        updatePlaybackButtonState();
    }

    ~MainWindow() override
    {
        if (frameTimer_)
            frameTimer_->stop();
#ifndef _WIN32
        stopCamera();
        stopDirect();
        stopRecorded();
#endif
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::FocusIn &&
            (watched == startTimeSpinBox_ || watched == endTimeSpinBox_) &&
            recordedIsOpen())
        {
            frameTimer_->stop();
            playPauseButton_->setText("Play");
            updateAdaptorForwardingStatusFromPlayback();
            activeRangeSpinBox_ = qobject_cast<QDoubleSpinBox*>(watched);
            setSliderToEndpoint(activeRangeSpinBox_->value() * 1000.0);
            updateTimelineMarkers();
            statusLabel_->setText(QString("Drag the timeline to choose the %1 time.")
                .arg(activeRangeSpinBox_ == startTimeSpinBox_ ? "start" : "end"));
        }
        return QWidget::eventFilter(watched, event);
    }

private:
    void closeEvent(QCloseEvent* event) override
    {
        if (adaptorIsActive())
        {
            QMessageBox::information(this, "Adaptor Active",
                "Deactivate Adaptor before closing the application.");
            event->ignore();
            return;
        }
#ifdef _WIN32
        if (pipelineThread_.isRunning() && !pipelineShutdownComplete_)
        {
            event->ignore();
            closeAfterPipelineShutdown_ = true;
            pauseSourcePlayback();
            if (capturePipeline_)
                pipelineRequestEpoch_ = capturePipeline_->shutdown();
            return;
        }
#endif
        event->accept();
    }

    QGroupBox* sourceGroupBox_ = nullptr;
    QButtonGroup* sourceGroup_ = nullptr;
    QRadioButton* directOption_ = nullptr;
    QRadioButton* recordedOption_ = nullptr;
    QRadioButton* webcamOption_ = nullptr;
    QComboBox* directWindowCombo_ = nullptr;
    QPushButton* refreshWindowsButton_ = nullptr;
    QComboBox* cameraCombo_ = nullptr;
    QPushButton* refreshCamerasButton_ = nullptr;
    QPushButton* confirmButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;
    adaptor::AdaptorWindow* adaptorWindow_ = nullptr;
    QWidget* offlineStatusWidget_ = nullptr;
    QWidget* onlineStatusWidget_ = nullptr;
    QLabel* offlineIconLabel_ = nullptr;
    QLabel* onlineIconLabel_ = nullptr;
    QCheckBox* livePreviewCheckBox_ = nullptr;
    QTimer* statusRefreshTimer_ = nullptr;
    adaptor::AdaptorProcessor adaptorProcessor_;
    algorithm_management::AlgorithmManagementWindow* algorithmManagementWindow_ = nullptr;
    QPushButton* algorithmManagerButton_ = nullptr;
    QLabel* adaptorStatusLabel_ = nullptr;
    std::uint64_t adaptorFramesPrepared_ = 0;
    QPushButton* playPauseButton_ = nullptr;
    QPushButton* browseVideoButton_ = nullptr;
    QPushButton* applyRangeButton_ = nullptr;
    QLabel* previewLabel_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QLabel* videoInfoLabel_ = nullptr;
    QDoubleSpinBox* startTimeSpinBox_ = nullptr;
    QDoubleSpinBox* endTimeSpinBox_ = nullptr;
    TimeRangeSlider* timelineSlider_ = nullptr;
    QTimer* frameTimer_ = nullptr;
    std::vector<WebcamCapture::CameraInfo> cameras_;
#ifdef _WIN32
    QThread pipelineThread_;
    inputsource::CapturePipeline* capturePipeline_ = nullptr;
    std::uint64_t pipelineRequestEpoch_ = 0;
    bool pipelineSourceActive_ = false;
    bool pipelineSourceOpen_ = false;
    bool pipelineShutdownComplete_ = false;
    bool closeAfterPipelineShutdown_ = false;
    bool sourcePlaying_ = false;
    bool startPlaybackAfterSeek_ = false;
    bool pendingRangeUpdate_ = false;
    double pendingRangeStartMilliseconds_ = 0.0;
    double pendingRangeEndMilliseconds_ = 0.0;
    double pendingSeekTargetMilliseconds_ = 0.0;
    std::function<void()> pendingSeekCompletion_;
    captureipc::WorkerSourceType activeSourceType_ =
        captureipc::WorkerSourceType::RecordedFile;
    QString recordedFilePath_;
    double recordedDurationSeconds_ = 0.0;
    double recordedFps_ = 30.0;
    double recordedPositionMilliseconds_ = 0.0;
    double recordedRangeStartMilliseconds_ = 0.0;
    double recordedRangeEndMilliseconds_ = 0.0;
    bool restoreRangeAfterPreview_ = false;
    std::vector<WindowEntry> windows_;
#else
    std::unique_ptr<framecore::WebcamFrameSource> webcamSource_;
    std::unique_ptr<recorded::RecordedFrameSource> recordedSource_;
    framecore::FrameManager frameManager_;
    std::uint64_t frameSequence_ = 0;
    adaptor::AdaptorProcessor adaptorProcessor_;
    inputsource::AdaptorForwardingGate adaptorForwardingGate_;
#endif
    QDoubleSpinBox* activeRangeSpinBox_ = nullptr;
    bool isSeeking_ = false;
    bool adaptorForwardingActive_ = false;
    std::optional<framecore::StandardFrame> latestSourceFrame_;
    framecore::SourceDescriptor latestSourceDescriptor_;
    QString latestSourceLabel_;
    bool latestSourceConnected_ = false;
    std::uint64_t latestRecordedVideoFrameNumber_ = 0;

    bool adaptorIsActive() const
    {
#ifdef _WIN32
        return adaptorForwardingActive_;
#else
        return adaptorForwardingGate_.isActive();
#endif
    }

    bool canStopSource() const { return !adaptorIsActive(); }
    bool canChangeSource() const { return !adaptorIsActive(); }

    bool sourcePlaybackActive() const
    {
#ifdef _WIN32
        return sourcePlaying_;
#else
        return frameTimer_ && frameTimer_->isActive();
#endif
    }

    void pauseSourcePlayback()
    {
#ifdef _WIN32
        sourcePlaying_ = false;
        if (capturePipeline_)
            capturePipeline_->pausePlayback();
#else
        if (frameTimer_)
            frameTimer_->stop();
#endif
    }

    void startSourcePlayback(int intervalMilliseconds)
    {
#ifdef _WIN32
        sourcePlaying_ = true;
        if (capturePipeline_)
            capturePipeline_->startPlayback(intervalMilliseconds);
#else
        if (frameTimer_)
        {
            frameTimer_->setInterval(std::clamp(intervalMilliseconds, 1, 1000));
            frameTimer_->start();
        }
#endif
    }

    bool webcamSourceActive() const
    {
#ifdef _WIN32
        return pipelineSourceActive_ &&
            activeSourceType_ == captureipc::WorkerSourceType::WebcamDevice;
#else
        return webcamSource_ && webcamSource_->isOpened();
#endif
    }

    bool recordedIsOpen() const
    {
#ifdef _WIN32
        return pipelineSourceOpen_ &&
            activeSourceType_ == captureipc::WorkerSourceType::RecordedFile;
#else
        return recordedSource_ && recordedSource_->isOpened();
#endif
    }

    bool recordedSessionExists() const
    {
#ifdef _WIN32
        return pipelineSourceActive_ &&
            activeSourceType_ == captureipc::WorkerSourceType::RecordedFile;
#else
        return static_cast<bool>(recordedSource_);
#endif
    }

    double recordedDurationSeconds() const
    {
#ifdef _WIN32
        return recordedDurationSeconds_;
#else
        return recordedSource_ ? recordedSource_->durationSeconds() : 0.0;
#endif
    }

    double recordedFps() const
    {
#ifdef _WIN32
        return recordedFps_;
#else
        return recordedSource_ ? recordedSource_->fps() : 30.0;
#endif
    }

    double recordedPositionMilliseconds() const
    {
#ifdef _WIN32
        return recordedPositionMilliseconds_;
#else
        return recordedSource_ ? recordedSource_->positionMilliseconds() : 0.0;
#endif
    }

    double recordedRangeStartMilliseconds() const
    {
#ifdef _WIN32
        return recordedRangeStartMilliseconds_;
#else
        return recordedSource_ ? recordedSource_->rangeStartMilliseconds() : 0.0;
#endif
    }

    double recordedRangeEndMilliseconds() const
    {
#ifdef _WIN32
        return recordedRangeEndMilliseconds_;
#else
        return recordedSource_ ? recordedSource_->rangeEndMilliseconds() : 0.0;
#endif
    }

    bool recordedIsOpen() const
    {
#ifdef _WIN32
        return recordedWorker_ && !recordedWorkerShutdownPending_ && recordedWorker_->isOpen();
#else
        return recordedSource_ && recordedSource_->isOpened();
#endif
    }

    bool recordedSessionExists() const
    {
#ifdef _WIN32
        return static_cast<bool>(recordedWorker_);
#else
        return static_cast<bool>(recordedSource_);
#endif
    }

    double recordedDurationSeconds() const
    {
#ifdef _WIN32
        return recordedDurationSeconds_;
#else
        return recordedSource_ ? recordedSource_->durationSeconds() : 0.0;
#endif
    }

    double recordedFps() const
    {
#ifdef _WIN32
        return recordedFps_;
#else
        return recordedSource_ ? recordedSource_->fps() : 30.0;
#endif
    }

    double recordedPositionMilliseconds() const
    {
#ifdef _WIN32
        return recordedPositionMilliseconds_;
#else
        return recordedSource_ ? recordedSource_->positionMilliseconds() : 0.0;
#endif
    }

    double recordedRangeStartMilliseconds() const
    {
#ifdef _WIN32
        return recordedRangeStartMilliseconds_;
#else
        return recordedSource_ ? recordedSource_->rangeStartMilliseconds() : 0.0;
#endif
    }

    double recordedRangeEndMilliseconds() const
    {
#ifdef _WIN32
        return recordedRangeEndMilliseconds_;
#else
        return recordedSource_ ? recordedSource_->rangeEndMilliseconds() : 0.0;
#endif
    }

#ifdef _WIN32
    void shutdownRecordedWorker(std::function<void()> continuation = {})
    {
        if (continuation)
            recordedShutdownContinuation_ = std::move(continuation);
        if (!recordedWorker_)
        {
            auto callback = std::move(recordedShutdownContinuation_);
            if (callback) QTimer::singleShot(0, this, std::move(callback));
            return;
        }
        if (recordedWorkerShutdownPending_)
            return;

        recordedWorkerShutdownPending_ = true;
        auto* session = recordedWorker_.get();
        if (!session->shutdown([this, session](inputsource::CaptureWorkerSession::Outcome outcome)
        {
            QTimer::singleShot(0, this, [this, session, outcome = std::move(outcome)]() mutable
            {
                if (!outcome.succeeded)
                {
                    statusLabel_->setText(QString("Recorded worker shutdown failed: %1")
                        .arg(QString::fromStdString(outcome.error)));
                    // Retain the session/controller if worker exit was not confirmed.
                    recordedWorkerShutdownPending_ = true;
                    return;
                }
                if (recordedWorker_.get() == session)
                    recordedWorker_.reset();
                recordedWorkerShutdownPending_ = false;
                setRecordedControlsEnabled(false);
                updatePlaybackButtonState();
                updateStopButtonState();
                auto callback = std::move(recordedShutdownContinuation_);
                if (callback) callback();
                if (closeAfterWorkerShutdown_)
                {
                    closeAfterWorkerShutdown_ = false;
                    close();
                }
            });
        }))
        {
            recordedWorkerShutdownPending_ = true;
            statusLabel_->setText("Recorded worker rejected asynchronous shutdown; session retained and source access locked.");
        }
    }

    void dispatchRecordedSeek()
    {
        if (!pendingRecordedSeek_ || !recordedWorker_ ||
            !recordedWorker_->isOpen() || recordedWorker_->isBusy())
            return;

        PendingRecordedSeek request = std::move(*pendingRecordedSeek_);
        pendingRecordedSeek_.reset();
        const auto epoch = recordedEpoch_;
        const auto targetNs = static_cast<std::uint64_t>(
            std::max(0.0, request.targetMilliseconds) * 1.0e6);
        const auto startNs = static_cast<std::uint64_t>(
            std::max(0.0, request.rangeStartMilliseconds) * 1.0e6);
        const auto endNs = static_cast<std::uint64_t>(
            std::max(0.0, request.rangeEndMilliseconds) * 1.0e6);

        if (!recordedWorker_->seek(targetNs, startNs, endNs,
            [this, epoch, request = std::move(request)](
                inputsource::CaptureWorkerSession::Outcome outcome) mutable
            {
                if (epoch != recordedEpoch_)
                    return;
                if (!outcome.succeeded)
                {
                    const QString detail = QString::fromStdString(outcome.error);
                    stopRecorded();
                    statusLabel_->setText(QString("Recorded seek failed: %1").arg(detail));
                    return;
                }
                recordedPositionMilliseconds_ = request.targetMilliseconds;
                if (request.updateRange)
                {
                    recordedRangeStartMilliseconds_ = request.rangeStartMilliseconds;
                    recordedRangeEndMilliseconds_ = request.rangeEndMilliseconds;
                }
                setSliderToCurrentPosition();
                if (request.completion) request.completion();
                if (pendingRecordedSeek_)
                    dispatchRecordedSeek();
                else if (request.readAfter)
                    requestRecordedRead();
            }))
        {
            statusLabel_->setText("Recorded worker rejected a Seek request; no fallback was attempted.");
        }
    }

    void requestRecordedSeek(double targetMilliseconds,
                             double rangeStartMilliseconds,
                             double rangeEndMilliseconds,
                             bool updateRange = false,
                             bool readAfter = true,
                             std::function<void()> completion = {})
    {
        if (!recordedWorker_ || !recordedWorker_->isOpen())
            return;
        if (!std::isfinite(rangeStartMilliseconds) ||
            !std::isfinite(rangeEndMilliseconds) ||
            rangeStartMilliseconds < 0.0 ||
            rangeEndMilliseconds <= rangeStartMilliseconds)
            return;
        const double safeTarget = std::clamp(targetMilliseconds,
            rangeStartMilliseconds,
            std::max(rangeStartMilliseconds, rangeEndMilliseconds - 0.001));
        pendingRecordedSeek_ = PendingRecordedSeek{
            safeTarget, rangeStartMilliseconds, rangeEndMilliseconds,
            updateRange, readAfter, std::move(completion)};
        dispatchRecordedSeek();
    }

    void requestRecordedRead()
    {
        if (!recordedWorker_ || !recordedWorker_->isOpen() ||
            recordedWorker_->isBusy() || pendingRecordedSeek_)
            return;

        const auto epoch = recordedEpoch_;
        recordedReadPending_ = true;
        if (!recordedWorker_->read(
            [this, epoch](inputsource::CaptureWorkerSession::Outcome outcome)
            {
                if (epoch != recordedEpoch_)
                    return;
                recordedReadPending_ = false;
                if (pendingRecordedSeek_)
                {
                    dispatchRecordedSeek();
                    return;
                }
                if (outcome.endOfStream)
                {
                    recordedPositionMilliseconds_ = recordedRangeEndMilliseconds_;
                    frameTimer_->stop();
                    playPauseButton_->setText("Play");
                    setSliderToCurrentPosition();
                    updateAdaptorForwardingStatusFromPlayback();
                    updatePlaybackButtonState();
                    updateStopButtonState();
                    statusLabel_->setText("End of selected video range. Press Play to replay the range.");
                    return;
                }
                if (!outcome.succeeded || !outcome.frame)
                {
                    frameTimer_->stop();
                    playPauseButton_->setText("Play");
                    updateAdaptorForwardingStatusFromPlayback();
                    updatePlaybackButtonState();
                    const QString detail = QString::fromStdString(outcome.error);
                    // Deliberately do not fall back to in-process capture after a worker failure.
                    stopRecorded();
                    statusLabel_->setText(QString("Recorded worker failed: %1").arg(detail));
                    return;
                }

                auto& received = *outcome.frame;
                if (received.descriptor.sourceGeneration != recordedSourceGeneration_)
                {
                    stopRecorded();
                    statusLabel_->setText("Discarded a stale Recorded worker generation; the worker session was stopped.");
                    return;
                }
                framecore::StandardFrame standardFrame;
                try
                {
                    standardFrame = frameManager_.process(
                        received.rawFrame, "Recorded", received.descriptor.sequence);
                }
                catch (const std::exception& error)
                {
                    const QString detail = QString::fromLocal8Bit(error.what());
                    stopRecorded();
                    statusLabel_->setText(QString("Could not standardize worker frame: %1").arg(detail));
                    return;
                }
                standardFrame.displayFrameNumber = received.descriptor.displayFrameNumber + 1;
                if (!standardFrame.isValid())
                {
                    stopRecorded();
                    statusLabel_->setText("Invalid Recorded worker frame received; the worker session was stopped.");
                    return;
                }
                if (standardFrame.mediaTimestamp &&
                    standardFrame.mediaTimestamp->isValid())
                    recordedPositionMilliseconds_ =
                        static_cast<double>(standardFrame.mediaTimestamp->value.count()) / 1.0e6;
                else if (recordedFps_ > 0.0)
                    recordedPositionMilliseconds_ =
                        static_cast<double>(received.descriptor.displayFrameNumber) *
                        1000.0 / recordedFps_;

                frameSequence_ = received.descriptor.sequence;
                latestRecordedVideoFrameNumber_ = received.descriptor.displayFrameNumber + 1;
                framecore::SourceDescriptor descriptor;
                const QByteArray sourceIdUtf8 = recordedFilePath_.toUtf8();
                const QByteArray displayNameUtf8 = QFileInfo(recordedFilePath_).fileName().toUtf8();
                descriptor.sourceId.assign(sourceIdUtf8.constData(),
                    static_cast<std::size_t>(sourceIdUtf8.size()));
                descriptor.displayName.assign(displayNameUtf8.constData(),
                    static_cast<std::size_t>(displayNameUtf8.size()));
                descriptor.backendId = "InputSourceWorker/OpenCV.VideoCapture";
                descriptor.sourceKind = framecore::SourceKind::RecordedFile;
                descriptor.connectionKind = framecore::ConnectionKind::File;
                descriptor.nominalFps = recordedFps_;
                descriptor.available = true;
                descriptor.identityStable = true;

                showFrame(standardFrame, descriptor, "Recorded", true);
                latestSourceFrame_ = std::move(standardFrame);
                updateAdaptorButtonState();
                if (!isSeeking_ && !activeRangeSpinBox_)
                    setSliderToCurrentPosition();
                statusLabel_->setText(QString("Recorded | Position: %1 s | Range: %2–%3 s | Frame %4")
                    .arg(recordedPositionMilliseconds_ / 1000.0, 0, 'f', 3)
                    .arg(recordedRangeStartMilliseconds_ / 1000.0, 0, 'f', 3)
                    .arg(recordedRangeEndMilliseconds_ / 1000.0, 0, 'f', 3)
                    .arg(latestRecordedVideoFrameNumber_));
                updateAdaptorForwardingStatusFromPlayback();

                if (restoreRangeAfterPreview_)
                {
                    restoreRangeAfterPreview_ = false;
                    requestRecordedSeek(recordedRangeStartMilliseconds_,
                        recordedRangeStartMilliseconds_, recordedRangeEndMilliseconds_,
                        false, false);
                }
            }))
        {
            recordedReadPending_ = false;
        }
    }

    void startRecordedWorker(const QString& filePath)
    {
        ++recordedEpoch_;
        const auto epoch = recordedEpoch_;
        recordedFilePath_ = filePath;
        recordedDurationSeconds_ = 0.0;
        recordedFps_ = 30.0;
        recordedPositionMilliseconds_ = 0.0;
        recordedRangeStartMilliseconds_ = 0.0;
        recordedRangeEndMilliseconds_ = 0.0;
        recordedSourceGeneration_ = 0;
        recordedReadPending_ = false;
        pendingRecordedSeek_.reset();
        restoreRangeAfterPreview_ = false;
        recordedWorker_ = std::make_unique<inputsource::CaptureWorkerSession>();
        statusLabel_->setText("Starting isolated Recorded capture worker...");
        setRecordedControlsEnabled(false);
        const bool accepted = recordedWorker_->startAndOpen(filePath,
            [this, epoch, filePath](inputsource::CaptureWorkerSession::Outcome outcome)
            {
                if (epoch != recordedEpoch_ || !recordedOption_->isChecked())
                {
                    shutdownRecordedWorker();
                    return;
                }
                if (!outcome.succeeded || !outcome.openInfo)
                {
                    const QString detail = QString::fromStdString(outcome.error);
                    statusLabel_->setText(QString("Could not open Recorded worker source: %1").arg(detail));
                    QMessageBox::critical(this, "Recorded Worker Error",
                        QString("The isolated worker could not open the selected video.\n%1").arg(detail));
                    shutdownRecordedWorker();
                    return;
                }

                const auto& info = *outcome.openInfo;
                recordedDurationSeconds_ =
                    static_cast<double>(info.durationNanoseconds) / 1.0e9;
                recordedFps_ = (std::isfinite(info.fps) && info.fps >= 1.0 && info.fps <= 240.0)
                    ? info.fps : 30.0;
                recordedRangeStartMilliseconds_ = 0.0;
                recordedRangeEndMilliseconds_ = recordedDurationSeconds_ * 1000.0;
                recordedSourceGeneration_ = info.sourceGeneration;
                latestSourceFrame_.reset();
                latestSourceConnected_ = false;
                latestRecordedVideoFrameNumber_ = 0;
                frameSequence_ = 0;
                activeRangeSpinBox_ = nullptr;
                startTimeSpinBox_->setRange(0.0, recordedDurationSeconds_);
                endTimeSpinBox_->setRange(0.0, recordedDurationSeconds_);
                startTimeSpinBox_->setValue(0.0);
                endTimeSpinBox_->setValue(recordedDurationSeconds_);
                videoInfoLabel_->setText(QString("%1 × %2 | %3 FPS | %4 s")
                    .arg(info.width).arg(info.height)
                    .arg(recordedFps_, 0, 'f', 2)
                    .arg(recordedDurationSeconds_, 0, 'f', 2));
                timelineSlider_->setValue(0);
                updateTimelineMarkers();
                setRecordedControlsEnabled(recordedOption_->isChecked());
                cameraCombo_->setEnabled(false);
                refreshCamerasButton_->setEnabled(false);
                directWindowCombo_->setEnabled(false);
                refreshWindowsButton_->setEnabled(false);
                playPauseButton_->setText("Play");
                showNextRecordedFrame();
                updateStopButtonState();
                updateAdaptorForwardingStatus(false);
                updatePlaybackButtonState();
                statusLabel_->setText(
                    "Recorded video loaded in isolated worker and paused. Press Play for preview; Active Adaptor starts forwarding.");
            });

        if (!accepted)
        {
            statusLabel_->setText("Recorded worker rejected startup; no in-process fallback was attempted.");
            recordedWorker_.reset();
            setRecordedControlsEnabled(false);
            updatePlaybackButtonState();
        }
    }
#endif

    bool directSourceActive() const
    {
#ifdef _WIN32
        return static_cast<bool>(directSource_);
#else
        return false;
#endif
    }

    bool anySourceActive() const
    {
        return static_cast<bool>(webcamSource_) ||
            (recordedSessionExists() && (!recordedIsOpen() || (frameTimer_ && frameTimer_->isActive()))) ||
            directSourceActive();
    }

    void updateStopButtonState()
    {
        if (stopButton_)
            stopButton_->setEnabled(
                adaptorForwardingGate_.canStopSource() && anySourceActive());
    }

    void setSourceSelectionEnabled(bool enabled)
    {
        enabled = enabled && adaptorForwardingGate_.canChangeSource();
        directOption_->setEnabled(enabled);
        recordedOption_->setEnabled(enabled);
        webcamOption_->setEnabled(enabled);
        directWindowCombo_->setEnabled(enabled && directOption_->isChecked());
        refreshWindowsButton_->setEnabled(enabled && directOption_->isChecked());
        cameraCombo_->setEnabled(enabled && webcamOption_->isChecked() && !cameras_.empty());
        refreshCamerasButton_->setEnabled(enabled && webcamOption_->isChecked());
        browseVideoButton_->setEnabled(enabled && recordedOption_->isChecked() && !anySourceActive());
        updateAdaptorButtonState();
        updatePlaybackButtonState();
        updateStopButtonState();
    }

    void updateAdaptorForwardingStatusWidgets()
    {
        if (offlineStatusWidget_)
            offlineStatusWidget_->setVisible(!adaptorForwardingActive_);
        if (onlineStatusWidget_)
            onlineStatusWidget_->setVisible(adaptorForwardingActive_);
    }

    void updateAdaptorForwardingStatus(bool active)
    {
        adaptorForwardingActive_ = active;
        updateAdaptorForwardingStatusWidgets();
    }

    void updateAdaptorForwardingStatusFromPlayback()
    {
        updateAdaptorForwardingStatus(adaptorForwardingGate_.isActive() && frameTimer_ && frameTimer_->isActive());
    }

    void updateAdaptorButtonState()
    {
        if (!confirmButton_) return;
        const bool forwarding = adaptorForwardingGate_.isActive();
        confirmButton_->setText(forwarding ? "Deactivate Adaptor" : "Active Adaptor");
        confirmButton_->setToolTip(forwarding
            ? "Temporarily stop sending new frames to Adaptor; previously received data and results are retained."
            : "Send the currently previewed frame and subsequent source frames to Adaptor.");
        confirmButton_->setStyleSheet(forwarding
            ? "QPushButton { background-color: #c62828; color: white; font-weight: bold; padding: 5px 12px; }"
            : "QPushButton { background-color: #2e7d32; color: white; font-weight: bold; padding: 5px 12px; }");
        confirmButton_->setEnabled(forwarding || latestSourceFrame_.has_value());
        if (algorithmManagerButton_)
            algorithmManagerButton_->setEnabled(forwarding);
        updateStopButtonState();
    }

    void updatePlaybackButtonState()
    {
        if (!playPauseButton_ || !sourceGroup_) return;
        bool available = false;
        switch (sourceGroup_->checkedId())
        {
        case 1:
#ifdef _WIN32
            available = directSource_ && directSource_->isOpened();
            if (!available) available = directWindowCombo_->currentIndex() >= 0 &&
                directWindowCombo_->currentIndex() < static_cast<int>(windows_.size());
#endif
            break;
        case 2: available = recordedIsOpen(); break;
        case 3:
            available = webcamSource_ && webcamSource_->isOpened();
            if (!available) available = cameraCombo_->currentIndex() >= 0 &&
                cameraCombo_->currentIndex() < static_cast<int>(cameras_.size());
            break;
        default: break;
        }
        playPauseButton_->setEnabled(available);
        playPauseButton_->setText(frameTimer_ && frameTimer_->isActive() ? "Pause" : "Play");
    }

    void submitLatestFrameToAdaptor()
    {
        if (!latestSourceFrame_ || !latestSourceConnected_ ||
            !adaptorForwardingGate_.isActive())
            return;
        std::uint64_t streamSequence = 0;
        if (!adaptorForwardingGate_.nextSequence(streamSequence))
        {
            adaptorForwardingGate_.deactivate();
            setSourceSelectionEnabled(true);
            updateAdaptorButtonState();
            updateAdaptorForwardingStatus(false);
            adaptorStatusLabel_->setText("Adaptor: sequence exhausted; forwarding paused");
            return;
        }
        framecore::StandardFrame streamFrame = *latestSourceFrame_;
        adaptorForwardingGate_.stampFrame(streamFrame, streamSequence);
        if (!submitFrameToAdaptor(
                streamFrame, latestSourceDescriptor_, latestSourceLabel_, latestSourceConnected_))
            adaptorForwardingGate_.rollbackSequence(streamSequence);
    }

    void toggleAdaptorForwarding()
    {
        if (adaptorForwardingGate_.isActive())
        {
            adaptorForwardingGate_.deactivate();
            setSourceSelectionEnabled(true);
            updateAdaptorButtonState();
            updateAdaptorForwardingStatusFromPlayback();
            statusLabel_->setText("Adaptor forwarding paused. Source selection is unlocked; previous Adaptor data and results are retained.");
            return;
        }
        if (!latestSourceFrame_ || !latestSourceConnected_)
        {
            QMessageBox::information(this, "Adaptor Input",
                "Start the selected source with Play and wait for its first preview frame before activating Adaptor.");
            return;
        }
        if (!adaptorForwardingGate_.activate()) return;
        setSourceSelectionEnabled(false);
        submitLatestFrameToAdaptor();
        updateAdaptorButtonState();
        updateAdaptorForwardingStatusFromPlayback();
        statusLabel_->setText(
            "Adaptor forwarding active. Press Deactivate Adaptor to pause delivery without clearing prior data.");
    }



    void openAlgorithmManagerWindow()
    {
        if (!adaptorForwardingGate_.isActive())
            return;

        if (!algorithmManagementWindow_)
            algorithmManagementWindow_ =
                new algorithm_management::AlgorithmManagementWindow(this);

        algorithmManagementWindow_->show();
        algorithmManagementWindow_->raise();
        algorithmManagementWindow_->activateWindow();
    }

    double positionToMilliseconds(int sliderPosition) const
    {
        if (!recordedIsOpen() || timelineSlider_->maximum() <= 0)
            return 0.0;
        return recordedDurationSeconds() * 1000.0 * sliderPosition /
               timelineSlider_->maximum();
    }

    void setRecordedControlsEnabled(bool enabled)
    {
        const bool hasVideo = enabled && recordedIsOpen() && recordedDurationSeconds() > 0.0;
        if (browseVideoButton_)
            browseVideoButton_->setEnabled(adaptorForwardingGate_.canChangeSource()
                && !anySourceActive() && recordedOption_ && recordedOption_->isChecked());
        timelineSlider_->setEnabled(hasVideo);
        startTimeSpinBox_->setEnabled(hasVideo);
        endTimeSpinBox_->setEnabled(hasVideo);
        applyRangeButton_->setEnabled(hasVideo);
        updatePlaybackButtonState();
    }

    void discoverCameras()
    {
        if (webcamSource_)
            stopCamera();
        cameraCombo_->clear();
        cameras_.clear();
        statusLabel_->setText("Searching for cameras...");
        QApplication::setOverrideCursor(Qt::WaitCursor);
        try
        {
            cameras_ = WebcamCapture::discover(10);
        }
        catch (const std::exception& error)
        {
            QApplication::restoreOverrideCursor();
            statusLabel_->setText("Camera discovery failed.");
            QMessageBox::critical(this, "Camera Error",
                QString("Could not discover cameras:\n%1").arg(QString::fromLocal8Bit(error.what())));
            return;
        }
        QApplication::restoreOverrideCursor();
        for (const auto& camera : cameras_)
        {
            QString displayName = QString::fromStdString(camera.displayName);

            if (displayName.trimmed().isEmpty())
                displayName = QString("Camera %1").arg(camera.index);

            const QString description = QString("%1 — %2 — %3x%4")
                .arg(displayName)
                .arg(QString::fromStdString(camera.backendName))
                .arg(camera.width)
                .arg(camera.height);

            cameraCombo_->addItem(description, camera.index);
        }
        if (cameras_.empty())
        {
            statusLabel_->setText("No camera detected.");
            if (webcamOption_->isChecked())
                previewLabel_->setText("No webcam detected. Connect a camera and click Refresh Cameras.");
            return;
        }
        statusLabel_->setText(QString("%1 camera(s) detected.").arg(cameras_.size()));
    }

    void discoverWindows()
    {
#ifdef _WIN32
        if (directSourceActive())
            stopDirect();
        directWindowCombo_->clear();
        windows_.clear();
        EnumWindows(enumerateTopLevelWindows, reinterpret_cast<LPARAM>(&windows_));
        for (const auto& window : windows_)
        {
            directWindowCombo_->addItem(window.title,
                QVariant::fromValue<qulonglong>(reinterpret_cast<quintptr>(window.handle)));
        }
        statusLabel_->setText(QString("%1 window(s) detected.").arg(windows_.size()));
#else
        directWindowCombo_->clear();
        directWindowCombo_->addItem("Direct capture is available on Windows only");
        statusLabel_->setText("Direct capture is available on Windows only.");
#endif
    }



    void startCamera()
    {
#ifdef _WIN32
        if (recordedWorker_)
        {
            if (!recordedWorkerShutdownPending_)
                stopRecorded();
            recordedShutdownContinuation_ = [this]() { startCamera(); };
            return;
        }
#endif
        if (webcamSource_ && webcamSource_->isOpened())
        {
            frameTimer_->setInterval(30);
            if (!frameTimer_->isActive()) frameTimer_->start();
            playPauseButton_->setText("Pause");
            updateStopButtonState();
            updatePlaybackButtonState();
            updateAdaptorForwardingStatusFromPlayback();
            statusLabel_->setText("WEBCam preview running.");
            return;
        }
        if (!adaptorForwardingGate_.canChangeSource())
            return;
        stopDirect();
        stopRecorded();
        stopCamera();
        const int selectedIndex = cameraCombo_->currentIndex();
        if (selectedIndex < 0 || selectedIndex >= static_cast<int>(cameras_.size()))
        {
            QMessageBox::warning(this, "No Camera", "No camera is available. Refresh the camera list.");
            updatePlaybackButtonState();
            return;
        }
        try
        {
            webcamSource_ = std::make_unique<framecore::WebcamFrameSource>(
                cameras_[static_cast<std::size_t>(selectedIndex)]);
            if (!webcamSource_->open())
            {
                webcamSource_.reset();
                statusLabel_->setText("Could not open the camera.");
                QMessageBox::critical(this, "Camera Error", "Could not open the selected webcam.");
                updatePlaybackButtonState();
                return;
            }
            frameSequence_ = 0;
            latestSourceFrame_.reset();
            latestSourceConnected_ = false;
            previewLabel_->setText("Starting webcam preview...");
            statusLabel_->setText("WEBCam preview starting.");
            cameraCombo_->setEnabled(false);
            refreshCamerasButton_->setEnabled(false);
            directWindowCombo_->setEnabled(false);
            refreshWindowsButton_->setEnabled(false);
            confirmButton_->setEnabled(false);
            updateStopButtonState();
            setRecordedControlsEnabled(false);
            frameTimer_->setInterval(30);
            frameTimer_->start();
            playPauseButton_->setText("Pause");
            updatePlaybackButtonState();
            updateAdaptorForwardingStatusFromPlayback();
        }
        catch (const std::exception& error)
        {
            stopCamera();
            QMessageBox::critical(this, "Camera Error",
                QString("Could not start webcam:\n%1").arg(QString::fromLocal8Bit(error.what())));
        }
    }

    void startDirect()
    {
#ifdef _WIN32
        if (recordedWorker_)
        {
            if (!recordedWorkerShutdownPending_)
                stopRecorded();
            recordedShutdownContinuation_ = [this]() { startDirect(); };
            return;
        }
#endif
#ifndef _WIN32
        QMessageBox::information(this, "Direct Capture",
            "Direct capture uses Windows Graphics Capture and is available on Windows only.");
        return;
#else
        if (directSource_ && directSource_->isOpened())
        {
            frameTimer_->setInterval(30);
            if (!frameTimer_->isActive()) frameTimer_->start();
            playPauseButton_->setText("Pause");
            updateStopButtonState();
            updatePlaybackButtonState();
            updateAdaptorForwardingStatusFromPlayback();
            statusLabel_->setText("Direct preview running.");
            return;
        }
        if (!adaptorForwardingGate_.canChangeSource())
            return;
        stopRecorded();
        stopCamera();
        stopDirect();
        const int selectedIndex = directWindowCombo_->currentIndex();
        if (selectedIndex < 0 || selectedIndex >= static_cast<int>(windows_.size()))
        {
            QMessageBox::warning(this, "No Window", "No window is available. Click Refresh Windows.");
            updatePlaybackButtonState();
            return;
        }
        const HWND hwnd = windows_[static_cast<std::size_t>(selectedIndex)].handle;
        if (!IsWindow(hwnd))
        {
            discoverWindows();
            QMessageBox::warning(this, "Window Unavailable",
                "The selected window no longer exists. Select it again.");
            return;
        }
        try
        {
            directSource_ = std::make_unique<framecore::DirectFrameSource>(hwnd);
            if (!directSource_->open())
            {
                directSource_.reset();
                statusLabel_->setText("Could not start Direct capture.");
                QMessageBox::critical(this, "Direct Capture Error",
                    "Could not start Windows Graphics Capture. Check Windows support and the selected window.");
                updatePlaybackButtonState();
                return;
            }
            frameSequence_ = 0;
            directPreviewStartedAt_ = std::chrono::steady_clock::now();
            latestSourceFrame_.reset();
            latestSourceConnected_ = false;
            previewLabel_->setText("Starting Direct preview...");
            statusLabel_->setText("Direct preview starting.");
            directWindowCombo_->setEnabled(false);
            refreshWindowsButton_->setEnabled(false);
            cameraCombo_->setEnabled(false);
            refreshCamerasButton_->setEnabled(false);
            confirmButton_->setEnabled(false);
            updateStopButtonState();
            setRecordedControlsEnabled(false);
            frameTimer_->setInterval(30);
            frameTimer_->start();
            playPauseButton_->setText("Pause");
            updatePlaybackButtonState();
            updateAdaptorForwardingStatusFromPlayback();
        }
        catch (const std::exception& error)
        {
            stopDirect();
            QMessageBox::critical(this, "Direct Capture Error",
                QString("Could not start Direct capture:\n%1").arg(QString::fromLocal8Bit(error.what())));
        }
        catch (...)
        {
            stopDirect();
            QMessageBox::critical(this, "Direct Capture Error",
                "An unexpected error occurred while starting Direct capture.");
        }
#endif
    }

    void browseRecorded()
    {
        if (!adaptorForwardingGate_.canChangeSource())
        {
            QMessageBox::information(this, "Adaptor Active",
                "Deactivate Adaptor before changing the recorded input source.");
            return;
        }
        if (!recordedOption_ || !recordedOption_->isChecked())
        {
            QMessageBox::information(this, "Recorded Video",
                "Select the Recorded option before browsing for a video file.");
            return;
        }
        if (webcamSource_ || directSourceActive())
        {
            QMessageBox::warning(this, "Input Source Busy",
                "Stop the active input source before loading a recorded video.");
            return;
        }
        const QString filePath = QFileDialog::getOpenFileName(this, "Open Recorded Video",
            QString(), "Video Files (*.mp4 *.avi *.mkv *.mov *.wmv *.m4v);;All Files (*.*)");
        if (filePath.isEmpty())
        {
            statusLabel_->setText("Video selection cancelled.");
            return;
        }
        startRecorded(filePath);
    }

    void startRecorded(const QString& filePath)
    {
        if (!adaptorForwardingGate_.canChangeSource())
            return;
        stopCamera();
        stopDirect();
#ifdef _WIN32
        auto beginOpen = [this, filePath]()
        {
            startRecordedWorker(filePath);
        };
        if (recordedWorker_)
        {
            stopRecorded();
            if (recordedWorkerShutdownPending_)
            {
                recordedShutdownContinuation_ = std::move(beginOpen);
                return;
            }
            if (recordedWorker_)
            {
                statusLabel_->setText(
                    "The previous Recorded worker has not been confirmed stopped; new source was not opened.");
                return;
            }
        }
        beginOpen();
#else
        stopRecorded();
        try
        {
            const QByteArray utf8Path = filePath.toUtf8();
            recordedSource_ = std::make_unique<recorded::RecordedFrameSource>(
                std::string(utf8Path.constData(), static_cast<std::size_t>(utf8Path.size())));
            if (!recordedSource_->open())
            {
                recordedSource_.reset();
                statusLabel_->setText("Could not open the selected video.");
                QMessageBox::critical(this, "Video Error",
                    "Could not open the selected video file. Check that the file is valid and supported by OpenCV.");
                updatePlaybackButtonState();
                return;
            }
            const double duration = recordedSource_->durationSeconds();
            if (duration <= 0.0 || !std::isfinite(duration))
            {
                stopRecorded();
                QMessageBox::critical(this, "Video Error",
                    "The video duration could not be determined, so timeline and range controls cannot be initialized.");
                return;
            }
            latestSourceFrame_.reset();
            latestSourceConnected_ = false;
            latestRecordedVideoFrameNumber_ = 0;
            frameSequence_ = 0;
            activeRangeSpinBox_ = nullptr;
            startTimeSpinBox_->setRange(0.0, duration);
            endTimeSpinBox_->setRange(0.0, duration);
            startTimeSpinBox_->setValue(0.0);
            endTimeSpinBox_->setValue(duration);
            recordedSource_->setRangeMilliseconds(0.0, duration * 1000.0);
            recordedSource_->seekMilliseconds(0.0);
            videoInfoLabel_->setText(QString("%1 × %2 | %3 FPS | %4 s")
                .arg(recordedSource_->width()).arg(recordedSource_->height())
                .arg(recordedSource_->fps(), 0, 'f', 2).arg(duration, 0, 'f', 2));
            timelineSlider_->setValue(0);
            updateTimelineMarkers();
            setRecordedControlsEnabled(recordedOption_->isChecked());
            cameraCombo_->setEnabled(false);
            refreshCamerasButton_->setEnabled(false);
            directWindowCombo_->setEnabled(false);
            refreshWindowsButton_->setEnabled(false);
            playPauseButton_->setText("Play");
            showNextRecordedFrame();
            updateStopButtonState();
            updateAdaptorForwardingStatus(false);
            updatePlaybackButtonState();
            statusLabel_->setText(
                "Recorded video loaded and paused. Press Play for preview; Active Adaptor starts forwarding.");
        }
        catch (const std::exception& error)
        {
            stopRecorded();
            QMessageBox::critical(this, "Video Error",
                QString("Could not start recorded video:\n%1").arg(QString::fromLocal8Bit(error.what())));
        }
#endif
    }

    double validatedRecordedFps() const
    {
        const double fps = recordedFps();
        return (!std::isfinite(fps) || fps < 1.0 || fps > 240.0) ? 30.0 : fps;
    }

    void toggleSourcePlayback()
    {
        if (frameTimer_->isActive())
        {
            frameTimer_->stop();
            playPauseButton_->setText("Play");
            updateAdaptorForwardingStatusFromPlayback();
            statusLabel_->setText("Input source paused.");
            updatePlaybackButtonState();
            updateStopButtonState();
            return;
        }
        switch (sourceGroup_->checkedId())
        {
        case 1: startDirect(); return;
        case 2:
            if (!recordedIsOpen())
            {
                QMessageBox::information(this, "Recorded Video",
                    "Use Browse... to load a video before pressing Play.");
                return;
            }
            activeRangeSpinBox_ = nullptr;
#ifdef _WIN32
            if (recordedPositionMilliseconds_ < recordedRangeStartMilliseconds_ ||
                recordedPositionMilliseconds_ >= recordedRangeEndMilliseconds_)
            {
                requestRecordedSeek(recordedRangeStartMilliseconds_,
                    recordedRangeStartMilliseconds_, recordedRangeEndMilliseconds_,
                    false, true, [this]()
                    {
                        frameTimer_->setInterval(std::clamp(
                            static_cast<int>(std::lround(1000.0 / validatedRecordedFps())), 1, 1000));
                        frameTimer_->start();
                        playPauseButton_->setText("Pause");
                        updateStopButtonState();
                        updateAdaptorForwardingStatusFromPlayback();
                        updatePlaybackButtonState();
                    });
                return;
            }
#else
            if (recordedSource_->positionMilliseconds() < recordedSource_->rangeStartMilliseconds() ||
                recordedSource_->positionMilliseconds() >= recordedSource_->rangeEndMilliseconds())
            {
                recordedSource_->seekMilliseconds(recordedSource_->rangeStartMilliseconds());
                showNextRecordedFrame();
            }
#endif
            frameTimer_->setInterval(
                std::clamp(static_cast<int>(std::lround(1000.0 / validatedRecordedFps())), 1, 1000));
            frameTimer_->start();
            playPauseButton_->setText("Pause");
            updateStopButtonState();
            updateAdaptorForwardingStatusFromPlayback();
            statusLabel_->setText("Recorded preview playing.");
            updatePlaybackButtonState();
            return;
        case 3: startCamera(); return;
        default:
            QMessageBox::information(this, "Input Source",
                "Select Direct, Recorded, or Webcam before pressing Play.");
            return;
        }
    }

    void applyRecordedRange()
    {
        if (!recordedIsOpen())
            return;
        const double startMs = startTimeSpinBox_->value() * 1000.0;
        const double endMs = endTimeSpinBox_->value() * 1000.0;
        if (endMs <= startMs)
        {
            QMessageBox::warning(this, "Invalid Range", "End time must be greater than start time.");
            return;
        }
        frameTimer_->stop();
        playPauseButton_->setText("Play");
        updateAdaptorForwardingStatusFromPlayback();
        activeRangeSpinBox_ = nullptr;
#ifdef _WIN32
        requestRecordedSeek(startMs, startMs, endMs, true, true);
#else
        if (!recordedSource_->setRangeMilliseconds(startMs, endMs))
        {
            QMessageBox::warning(this, "Invalid Range",
                "The selected range is invalid or outside the video duration.");
            return;
        }
        recordedSource_->seekMilliseconds(startMs);
        setSliderToCurrentPosition();
        updateTimelineMarkers();
        showNextRecordedFrame();
#endif
        statusLabel_->setText(QString("Applying range: %1–%2 s")
            .arg(startMs / 1000.0, 0, 'f', 3).arg(endMs / 1000.0, 0, 'f', 3));
    }

    void previewRecordedAtPosition(double targetMilliseconds)
    {
        if (!recordedIsOpen())
            return;
        const double durationMs = recordedDurationSeconds() * 1000.0;
        if (!std::isfinite(durationMs) || durationMs <= 0.0)
            return;
        const double safeTargetMs = std::clamp(targetMilliseconds, 0.0,
            std::max(0.0, durationMs - 1.0));
#ifdef _WIN32
        if (activeRangeSpinBox_)
        {
            restoreRangeAfterPreview_ = true;
            requestRecordedSeek(safeTargetMs, 0.0, durationMs, false, true);
        }
        else
        {
            requestRecordedSeek(safeTargetMs, recordedRangeStartMilliseconds_,
                recordedRangeEndMilliseconds_, false, true);
        }
#else
        const double previousRangeStart = recordedSource_->rangeStartMilliseconds();
        const double previousRangeEnd = recordedSource_->rangeEndMilliseconds();
        recordedSource_->setRangeMilliseconds(0.0, durationMs);
        const bool seekSucceeded = recordedSource_->seekMilliseconds(safeTargetMs);
        if (seekSucceeded)
            showNextRecordedFrame();
        recordedSource_->setRangeMilliseconds(previousRangeStart, previousRangeEnd);
#endif
    }

    void seekRecorded(int sliderPosition)
    {
        if (!recordedIsOpen())
            return;
        frameTimer_->stop();
        playPauseButton_->setText("Play");
        updateAdaptorForwardingStatusFromPlayback();
        const double targetMs = std::clamp(positionToMilliseconds(sliderPosition),
            recordedRangeStartMilliseconds(), std::max(recordedRangeStartMilliseconds(),
                recordedRangeEndMilliseconds() - 0.001));
#ifdef _WIN32
        requestRecordedSeek(targetMs, recordedRangeStartMilliseconds(),
            recordedRangeEndMilliseconds(), false, true);
#else
        if (!recordedSource_->seekMilliseconds(targetMs))
        {
            statusLabel_->setText("Unable to seek to the selected position.");
            return;
        }
        showNextRecordedFrame();
#endif
    }

    void setSliderToCurrentPosition()
    {
        if (!recordedIsOpen())
            return;
        const double durationMs = recordedDurationSeconds() * 1000.0;
        if (durationMs <= 0.0)
            return;
#ifdef _WIN32
        const double positionMs = recordedPositionMilliseconds_;
#else
        const double positionMs = recordedSource_->positionMilliseconds();
#endif
        const int value = std::clamp(static_cast<int>(std::lround(
            positionMs / durationMs * timelineSlider_->maximum())),
            0, timelineSlider_->maximum());
        timelineSlider_->setValue(value);
    }

    void setSliderToEndpoint(double milliseconds)
    {
        if (!recordedIsOpen())
            return;
        const double durationMs = recordedDurationSeconds() * 1000.0;
        if (durationMs <= 0.0)
            return;
        const int value = std::clamp(static_cast<int>(std::lround(
            milliseconds / durationMs * timelineSlider_->maximum())),
            0, timelineSlider_->maximum());
        timelineSlider_->setValue(value);
    }

    void updateTimelineMarkers()
    {
        if (!recordedIsOpen())
            return;
        const double durationMs = recordedDurationSeconds() * 1000.0;
        if (durationMs <= 0.0)
            return;
        const int active = activeRangeSpinBox_ == startTimeSpinBox_ ? 1
                         : activeRangeSpinBox_ == endTimeSpinBox_ ? 2 : 0;
        timelineSlider_->setRangeMarkers(startTimeSpinBox_->value() * 1000.0 / durationMs,
            endTimeSpinBox_->value() * 1000.0 / durationMs, active);
    }

    void updatePreview()
    {
#ifdef _WIN32
        if (recordedWorker_)
        {
            if (recordedIsOpen()) showNextRecordedFrame();
            return;
        }
#else
        if (recordedSource_) { showNextRecordedFrame(); return; }
#endif
#ifdef _WIN32
        if (directSource_) { updateDirectPreview(); return; }
#endif
        if (!webcamSource_ || !webcamSource_->isOpened())
        {
            updateAdaptorForwardingStatus(false);
            stopCamera();
            statusLabel_->setText("Camera is not available.");
            return;
        }
        try
        {
            framecore::RawFrame rawFrame;
            if (!webcamSource_->read(rawFrame))
                return;
            ++frameSequence_;
            auto standardFrame = frameManager_.process(rawFrame, webcamSource_->name(), frameSequence_);
            if (!standardFrame.isValid())
            {
                statusLabel_->setText("Invalid frame received.");
                return;
            }
            showFrame(standardFrame, webcamSource_->descriptor(), "WEBCam", webcamSource_->isOpened());
            latestSourceFrame_ = std::move(standardFrame);
            updateAdaptorButtonState();
            updateAdaptorForwardingStatusFromPlayback();
        }
        catch (const std::exception& error)
        {
            stopCamera();
            QMessageBox::critical(this, "Video Error",
                QString("Could not process the video frame:\n%1").arg(QString::fromLocal8Bit(error.what())));
        }
    }

    void showNextRecordedFrame()
    {
#ifdef _WIN32
        requestRecordedRead();
#else
        if (!recordedSource_ || !recordedSource_->isOpened())
        {
            stopRecorded();
            statusLabel_->setText("Recorded video is not available.");
            return;
        }
        try
        {
            framecore::RawFrame rawFrame;
            if (!recordedSource_->read(rawFrame))
            {
                frameTimer_->stop();
                playPauseButton_->setText("Play");
                setSliderToCurrentPosition();
                updateAdaptorForwardingStatusFromPlayback();
                updatePlaybackButtonState();
                updateStopButtonState();
                statusLabel_->setText("End of selected video range. Press Play to replay the range.");
                return;
            }
            const std::uint64_t videoFrameNumber = recordedSource_->currentFrameNumber() + 1;
            latestRecordedVideoFrameNumber_ = videoFrameNumber;
            auto standardFrame = frameManager_.process(rawFrame, recordedSource_->name(), videoFrameNumber);
            standardFrame.displayFrameNumber = videoFrameNumber;
            if (!standardFrame.isValid())
            {
                statusLabel_->setText("Invalid recorded video frame received.");
                return;
            }
            showFrame(standardFrame, recordedSource_->descriptor(), "Recorded", recordedSource_->isOpened());
            latestSourceFrame_ = std::move(standardFrame);
            updateAdaptorButtonState();
            if (!isSeeking_ && !activeRangeSpinBox_)
                setSliderToCurrentPosition();
            const double pos = recordedSource_->positionMilliseconds() / 1000.0;
            statusLabel_->setText(QString("Recorded | Position: %1 s | Range: %2–%3 s | Frame %4")
                .arg(pos, 0, 'f', 3)
                .arg(recordedSource_->rangeStartMilliseconds() / 1000.0, 0, 'f', 3)
                .arg(recordedSource_->rangeEndMilliseconds() / 1000.0, 0, 'f', 3)
                .arg(latestRecordedVideoFrameNumber_));
            updateAdaptorForwardingStatusFromPlayback();
        }
        catch (const std::exception& error)
        {
            frameTimer_->stop();
            playPauseButton_->setText("Play");
            updateAdaptorForwardingStatusFromPlayback();
            updatePlaybackButtonState();
            QMessageBox::critical(this, "Video Error",
                QString("Could not process recorded video frame:\n%1").arg(QString::fromLocal8Bit(error.what())));
        }
#endif
    }

#ifdef _WIN32
    void updateDirectPreview()
    {
        if (!directSource_ || !directSource_->isOpened())
        {
            updateAdaptorForwardingStatus(false);
            stopDirect();
            statusLabel_->setText("Direct capture is not available.");
            return;
        }
        const int selected = directWindowCombo_->currentIndex();
        if (selected < 0 || selected >= static_cast<int>(windows_.size()) ||
            !IsWindow(windows_[static_cast<std::size_t>(selected)].handle))
        {
            stopDirect();
            statusLabel_->setText("Direct capture stopped: selected window closed.");
            return;
        }
        try
        {
            framecore::RawFrame rawFrame;
            if (!directSource_->read(rawFrame))
            {
                // A poll without a new frame is not evidence that the source disconnected.
                if (std::chrono::steady_clock::now() - directPreviewStartedAt_ >
                    std::chrono::seconds(3))
                {
                    statusLabel_->setText(QString("Direct diagnostic: %1")
                        .arg(QString::fromStdString(directSource_->diagnosticSummary())));
                }
                return;
            }
            ++frameSequence_;
            auto standardFrame = frameManager_.process(rawFrame, directSource_->name(), frameSequence_);
            if (!standardFrame.isValid())
            {
                statusLabel_->setText("Invalid Direct frame received.");
                return;
            }
            showFrame(standardFrame, directSource_->descriptor(), "Direct", directSource_->isOpened());
            latestSourceFrame_ = std::move(standardFrame);
            updateAdaptorButtonState();
            updateAdaptorForwardingStatusFromPlayback();
        }
        catch (const std::exception& error)
        {
            stopDirect();
            QMessageBox::critical(this, "Direct Capture Error",
                QString("Could not process Direct frame:\n%1").arg(QString::fromLocal8Bit(error.what())));
        }
        catch (...)
        {
            stopDirect();
            QMessageBox::critical(this, "Direct Capture Error",
                "An unexpected error occurred while processing a Direct frame.");
        }
    }
#endif

    void initializeAdaptor()
    {
        adaptor::ProcessingProfile profile;
        adaptor::AlgorithmInputSpec inputSpec;
        const auto configured = adaptorProcessor_.configure(profile, inputSpec);
        if (!configured.succeeded())
        {
            adaptorStatusLabel_->setText("Adaptor: configuration failed");
            return;
        }

        adaptorStatusLabel_->setText("Adaptor: ready; activate to process normalized frames");
    }


    bool submitFrameToAdaptor(
        const framecore::StandardFrame& frame,
        const framecore::SourceDescriptor& sourceDescriptor,
        const QString& sourceLabel,
        bool sourceConnected)
    {
        const auto adaptorResult = adaptorProcessor_.submitFrame(
            frame, sourceDescriptor, sourceLabel, sourceConnected);
        if (adaptorResult.succeeded())
        {
            adaptorWindow_->setInputFrameInfo(adaptorProcessor_.inputInfo());
            adaptor::NormalizedFrame normalizedFrame;
            while (adaptorProcessor_.tryGetNext(normalizedFrame))
                ++adaptorFramesPrepared_;
            adaptorWindow_->setTemporalStats(adaptorProcessor_.temporalStats());
            adaptorStatusLabel_->setText(QString("Adaptor: %1 normalized frame(s) prepared")
                .arg(adaptorFramesPrepared_));
            return true;
        }

        adaptorStatusLabel_->setText("Adaptor: rejected input frame");
        return false;
    }

    void renderPreviewFrame(const framecore::StandardFrame& frame)
    {
        if (!livePreviewCheckBox_ || !livePreviewCheckBox_->isChecked() || frame.image.empty())
            return;
        QImage frameImage(frame.image.data, frame.image.cols, frame.image.rows,
            static_cast<qsizetype>(frame.image.step), QImage::Format_BGR888);
        previewLabel_->setPixmap(QPixmap::fromImage(frameImage.copy()).scaled(
            previewLabel_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }

    void showFrame(
        framecore::StandardFrame& standardFrame,
        const framecore::SourceDescriptor& sourceDescriptor,
        const QString& sourceLabel,
        bool sourceConnected)
    {
        const cv::Mat& image = standardFrame.image;
        if (image.empty()) return;
        latestSourceDescriptor_ = sourceDescriptor;
        latestSourceLabel_ = sourceLabel;
        latestSourceConnected_ = sourceConnected;
        if (adaptorForwardingGate_.isActive())
        {
            std::uint64_t streamSequence = 0;
            if (adaptorForwardingGate_.nextSequence(streamSequence))
            {
                framecore::StandardFrame adaptorFrame = standardFrame;
                adaptorForwardingGate_.stampFrame(adaptorFrame, streamSequence);
                if (!submitFrameToAdaptor(
                        adaptorFrame, sourceDescriptor, sourceLabel, sourceConnected))
                    adaptorForwardingGate_.rollbackSequence(streamSequence);
            }
            else
            {
                adaptorForwardingGate_.deactivate();
                setSourceSelectionEnabled(true);
                updateAdaptorButtonState();
                updateAdaptorForwardingStatus(false);
                adaptorStatusLabel_->setText("Adaptor: sequence exhausted; forwarding paused");
            }
        }
        renderPreviewFrame(standardFrame);
        if (sourceLabel != "Recorded")
        {
            statusLabel_->setText(QString("%1 | %2 x %3 | Frame %4")
                .arg(sourceLabel).arg(image.cols).arg(image.rows)
                .arg(standardFrame.displayFrameNumber));
        }
    }



    void completeAdaptorStreamReset(bool wasForwarding, bool resumeForwarding = true)
    {
        setSourceSelectionEnabled(!adaptorForwardingGate_.isActive());
        adaptorProcessor_.disconnectSource();
        adaptorWindow_->clearInputFrameInfo();
        adaptorFramesPrepared_ = 0;
        adaptorForwardingGate_.resetSequence();
        if (resumeForwarding && wasForwarding &&
            latestSourceFrame_ && latestSourceConnected_)
            submitLatestFrameToAdaptor();
        updateAdaptorButtonState();
        updateAdaptorForwardingStatusFromPlayback();
        adaptorStatusLabel_->setText(wasForwarding && resumeForwarding
            ? "Adaptor: stream reset; forwarding resumed from sequence 1"
            : "Adaptor: input reset; forwarding remains inactive");
    }

    void resetAdaptorStream()
    {
        const bool wasForwarding = adaptorForwardingGate_.isActive();
        completeAdaptorStreamReset(wasForwarding);
    }

    void stopCamera()
    {
        if (webcamSource_)
        {
            webcamSource_->close();
            webcamSource_.reset();
        }
        // Stopping a capture source must not clear the last accepted Adaptor frame.
        if (frameTimer_ && !recordedIsOpen() && !directSourceActive()) frameTimer_->stop();
        const bool selected = webcamOption_ && webcamOption_->isChecked();
        if (cameraCombo_) cameraCombo_->setEnabled(selected && !anySourceActive());
        if (refreshCamerasButton_) refreshCamerasButton_->setEnabled(selected && !anySourceActive());
        updateStopButtonState();
        if (!recordedIsOpen() && !directSourceActive())
        {
            latestSourceFrame_.reset();
            latestSourceConnected_ = false;
            updateAdaptorButtonState();
            if (previewLabel_)
            {
                previewLabel_->setPixmap(QPixmap());
                previewLabel_->setText(selected ? "Camera stopped. Press Play to start preview."
                                                : "Select an input source. Use Browse to load a recorded video.");
            }
            if (statusLabel_) statusLabel_->setText("Ready");
        }
        if (playPauseButton_) { playPauseButton_->setText("Play"); updatePlaybackButtonState(); }
        updateAdaptorForwardingStatusFromPlayback();
    }

    void stopRecordedStream()
    {
        if (frameTimer_) frameTimer_->stop();
        if (playPauseButton_) playPauseButton_->setText("Play");
        updatePlaybackButtonState();
        updateStopButtonState();
        updateAdaptorForwardingStatus(false);
        statusLabel_->setText(
            "Recorded playback stopped. The loaded video, preview position and Adaptor data are retained.");
    }

    void stopRecorded()
    {
#ifdef _WIN32
        ++recordedEpoch_;
        recordedShutdownContinuation_ = {};
        recordedReadPending_ = false;
        pendingRecordedSeek_.reset();
        if (frameTimer_) frameTimer_->stop();
        shutdownRecordedWorker();
        recordedFilePath_.clear();
        recordedDurationSeconds_ = 0.0;
        recordedFps_ = 30.0;
        recordedPositionMilliseconds_ = 0.0;
        recordedRangeStartMilliseconds_ = 0.0;
        recordedRangeEndMilliseconds_ = 0.0;
        recordedSourceGeneration_ = 0;
#else
        if (recordedSource_)
        {
            recordedSource_->close();
            recordedSource_.reset();
        }
        if (frameTimer_ && !webcamSource_ && !directSourceActive()) frameTimer_->stop();
#endif
        latestSourceFrame_.reset();
        latestSourceConnected_ = false;
        updateAdaptorButtonState();
        latestSourceDescriptor_ = {};
        latestSourceLabel_.clear();
        latestRecordedVideoFrameNumber_ = 0;
        activeRangeSpinBox_ = nullptr;
        isSeeking_ = false;
        if (playPauseButton_) playPauseButton_->setText("Play");
        if (timelineSlider_) { timelineSlider_->setEnabled(false); timelineSlider_->setValue(0); }
        if (startTimeSpinBox_)
        {
            startTimeSpinBox_->setEnabled(false);
            startTimeSpinBox_->setRange(0.0, 0.0);
            startTimeSpinBox_->setValue(0.0);
        }
        if (endTimeSpinBox_)
        {
            endTimeSpinBox_->setEnabled(false);
            endTimeSpinBox_->setRange(0.0, 0.0);
            endTimeSpinBox_->setValue(0.0);
        }
        if (applyRangeButton_) applyRangeButton_->setEnabled(false);
        if (videoInfoLabel_) videoInfoLabel_->setText("No video loaded.");
        const bool selected = recordedOption_ && recordedOption_->isChecked();
        updateStopButtonState();
        if (previewLabel_ && !webcamSource_ && !directSourceActive())
        {
            previewLabel_->setPixmap(QPixmap());
            previewLabel_->setText(selected ? "Select a video with Browse..."
                                            : "Select an input source. Use Browse to load a recorded video.");
        }
        if (statusLabel_ && !webcamSource_ && !directSourceActive()) statusLabel_->setText("Ready");
        updatePlaybackButtonState();
        updateAdaptorForwardingStatusFromPlayback();
    }

    void stopDirect()
    {
#ifdef _WIN32
        if (directSource_)
        {
            directSource_->close();
            directSource_.reset();
        }
#endif
        // Stopping a capture source must not clear the last accepted Adaptor frame.
        if (frameTimer_ && !webcamSource_ && !recordedIsOpen()) frameTimer_->stop();
        const bool selected = directOption_ && directOption_->isChecked();
        if (directWindowCombo_) directWindowCombo_->setEnabled(selected && !anySourceActive());
        if (refreshWindowsButton_) refreshWindowsButton_->setEnabled(selected && !anySourceActive());
        updateStopButtonState();
        if (!webcamSource_ && !recordedIsOpen())
        {
            latestSourceFrame_.reset();
            latestSourceConnected_ = false;
            updateAdaptorButtonState();
            if (previewLabel_)
            {
                previewLabel_->setPixmap(QPixmap());
                previewLabel_->setText(selected
                    ? "Select a window and press Play to start Direct capture."
                    : "Select an input source. Use Browse to load a recorded video.");
            }
            if (statusLabel_) statusLabel_->setText("Ready");
        }
        if (playPauseButton_) { playPauseButton_->setText("Play"); updatePlaybackButtonState(); }
        updateAdaptorForwardingStatusFromPlayback();
    }
};

int main(int argc, char* argv[])
{
#ifdef _WIN32
    try
    {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
    }
    catch (const winrt::hresult_error& error)
    {
        QApplication app(argc, argv);
        QMessageBox::critical(nullptr, "Windows Runtime Error",
            QString::fromWCharArray(error.message().c_str()));
        return 1;
    }
#endif
    QApplication app(argc, argv);
    MainWindow window;
    window.show();
    return app.exec();
}

#include <QApplication>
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
#include "AlgorithmConnector/AlgorithmDispatcher.h"
#include "TemplateMatching/TemplateMatchingConnector.h"
#include "TemplateImageLoader.h"
#include "TemplateMatchingResultHandler.h"
#include "TemplateMatchingRuntime.h"
#include "AdaptorForwardingGate.h"
#include "LifecycleTaskRunner.h"
#ifdef INPUTSOURCE_ENABLE_R26_TEST_HOOKS
#include "R26NonCooperativeConnector.h"
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winrt/base.h>
#include "DirectFrameSource.h"
#endif

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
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
    explicit MainWindow(QWidget* parent = nullptr, int r26TestDelayMs = 0)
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
        algorithmResultLabel_ = new QLabel("Template Matching: waiting for template");
        mainLayout->addWidget(algorithmResultLabel_);
        pipelineLabel_ = new QLabel("Pipeline: initializing");
        mainLayout->addWidget(pipelineLabel_);
        auto* buttonLayout = new QHBoxLayout();
        selectTemplateButton_ = new QPushButton("Select Template");
        templateStatusLabel_ = new QLabel("Template: not selected");
        buttonLayout->addWidget(selectTemplateButton_);
        buttonLayout->addWidget(templateStatusLabel_, 1);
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
#ifdef INPUTSOURCE_ENABLE_R26_TEST_HOOKS
            updateR26TestStatus();
#endif
        });
        statusRefreshTimer_->start();
        frameTimer_->setTimerType(Qt::PreciseTimer);
        initializePipeline();
#ifdef INPUTSOURCE_ENABLE_R26_TEST_HOOKS
        configureR26TestMode(r26TestDelayMs);
#else
        (void)r26TestDelayMs;
#endif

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
            if (!checked && webcamSource_)
                stopCamera();
        });
        connect(recordedOption_, &QRadioButton::toggled, this, [this](bool checked)
        {
            setRecordedControlsEnabled(checked && static_cast<bool>(recordedSource_));
            if (!checked && recordedSource_)
                stopRecorded();
        });
        connect(directOption_, &QRadioButton::toggled, this, [this](bool checked)
        {
            directWindowCombo_->setEnabled(checked && !anySourceActive());
            refreshWindowsButton_->setEnabled(checked && !anySourceActive());
            if (!checked && directSourceActive())
                stopDirect();
        });
        connect(selectTemplateButton_, &QPushButton::clicked,
                this, [this]() { selectTemplate(); });
        connect(confirmButton_, &QPushButton::clicked,
                this, [this]() { toggleAdaptorForwarding(); });
        connect(browseVideoButton_, &QPushButton::clicked,
                this, [this]() { browseRecorded(); });
        connect(stopButton_, &QPushButton::clicked, this, [this]()
        {
            if (!adaptorForwardingGate_.canStopSource())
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
        connect(frameTimer_, &QTimer::timeout, this, [this]() { updatePreview(); });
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
            frameTimer_->stop();
            playPauseButton_->setText("Play");
            updateAdaptorForwardingStatusFromPlayback();
        });
        connect(timelineSlider_, &QSlider::sliderMoved, this, [this](int position)
        {
            if (!recordedSource_ || !recordedSource_->isOpened())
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
            if (!recordedSource_ || !recordedSource_->isOpened())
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
        updatePlaybackButtonState();
    }

    ~MainWindow() override
    {
        // Normal closeEvent shutdown is asynchronous and reaches this
        // destructor only after its GUI-thread completion. If the application
        // event loop exits through another route, however, that completion
        // may never run. Quiesce the lifecycle task first, then synchronously
        // stop the dispatcher before releasing GUI-affine capture sources.
        if (frameTimer_)
            frameTimer_->stop();

        lifecycleTaskRunner_.waitForFinished();
        sourceSessionActive_ = false;
        if (algorithmDispatcher_)
            algorithmDispatcher_->stop();

        // Keep destruction passive: these helpers must not start another
        // asynchronous session-end task while MainWindow is being destroyed.
        stopCamera();
        stopDirect();
        stopRecorded();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::FocusIn &&
            (watched == startTimeSpinBox_ || watched == endTimeSpinBox_) &&
            recordedSource_ && recordedSource_->isOpened())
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

    void closeEvent(QCloseEvent* event) override
    {
        if (adaptorForwardingGate_.isActive())
        {
            QMessageBox::information(this, "Adaptor Active",
                "Deactivate Adaptor before closing the application.");
            event->ignore();
            return;
        }

        if (lifecycleTaskRunner_.isRunning())
        {
            closeAfterLifecycle_ = true;
            event->ignore();
            return;
        }

        if (shutdownComplete_)
        {
            event->accept();
            return;
        }

        event->ignore();

        // Stop GUI-driven frame submission immediately. Dispatcher transition
        // and worker joins may wait for a non-cooperative connector, so they
        // must never execute on the GUI thread.
        if (frameTimer_)
            frameTimer_->stop();
        setEnabled(false);

        const auto dispatcherOwner = algorithmDispatcher_;
        const bool endSession = sourceSessionActive_;
        startLifecycleTask([dispatcherOwner, endSession]
        {
            if (endSession)
            {
                try
                {
                    dispatcherOwner->endSourceSession();
                }
                catch (...)
                {
                    // stop() below still requests cancellation and joins workers.
                }
            }
            dispatcherOwner->stop();
        }, [this](std::exception_ptr failure)
        {
            // The dispatcher session was ended on the lifecycle thread.
            // Synchronize the GUI-side mirror before source cleanup so stop
            // helpers do not perform a second generation transition.
            sourceSessionActive_ = false;

            // Source objects and widgets are GUI-affine; release them only
            // after dispatcher workers have safely returned and been joined.
            stopCamera();
            stopDirect();
            stopRecorded();
            shutdownComplete_ = true;
            if (failure && statusLabel_)
                statusLabel_->setText("Dispatcher shutdown reported an unexpected failure.");
#ifdef INPUTSOURCE_ENABLE_R26_TEST_HOOKS
            if (r26TestConnector_ && statusLabel_)
            {
                statusLabel_->setText(
                    "R-26 TEST: shutdown completion reached after lifecycle worker join; "
                    "closing in 1200 ms.");
                // Keep the opt-in probe window alive briefly so the operator can
                // observe the post-join completion state before deferred close.
                QTimer::singleShot(1200, this, [this] { close(); });
                return;
            }
#endif
            close();
        });
    }

private:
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
    std::shared_ptr<algorithm_connector::AlgorithmDispatcher> algorithmDispatcher_ =
        std::make_shared<algorithm_connector::AlgorithmDispatcher>();
    inputsource::LifecycleTaskRunner lifecycleTaskRunner_;
#ifdef INPUTSOURCE_ENABLE_R26_TEST_HOOKS
    std::shared_ptr<inputsource::testing::R26NonCooperativeConnector> r26TestConnector_;
    int r26TestDelayMs_ = 0;
    int r26GuiHeartbeat_ = 0;
#endif
    bool closeAfterLifecycle_ = false;
    bool shutdownComplete_ = false;
    std::shared_ptr<templatematching::TemplateMatchingConnector> templateMatchingConnector_;
    QPushButton* selectTemplateButton_ = nullptr;
    QLabel* templateStatusLabel_ = nullptr;
    QLabel* algorithmResultLabel_ = nullptr;
    QLabel* pipelineLabel_ = nullptr;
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
    std::unique_ptr<framecore::WebcamFrameSource> webcamSource_;
    std::unique_ptr<recorded::RecordedFrameSource> recordedSource_;
#ifdef _WIN32
    std::vector<WindowEntry> windows_;
    std::unique_ptr<framecore::DirectFrameSource> directSource_;
    std::chrono::steady_clock::time_point directPreviewStartedAt_{};
#endif
    framecore::FrameManager frameManager_;
    std::uint64_t frameSequence_ = 0;
    QDoubleSpinBox* activeRangeSpinBox_ = nullptr;
    bool isSeeking_ = false;
    bool sourceSessionActive_ = false;
    bool sourceSessionStarting_ = false;
    inputsource::AdaptorForwardingGate adaptorForwardingGate_;
    bool adaptorForwardingActive_ = false;
    std::optional<framecore::StandardFrame> latestSourceFrame_;
    framecore::SourceDescriptor latestSourceDescriptor_;
    QString latestSourceLabel_;
    bool latestSourceConnected_ = false;
    std::uint64_t latestRecordedVideoFrameNumber_ = 0;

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
            (recordedSource_ && frameTimer_ && frameTimer_->isActive()) ||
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

    void beginSourceSession()
    {
        if (sourceSessionActive_ || sourceSessionStarting_ ||
            lifecycleTaskRunner_.isRunning() || shutdownComplete_)
            return;

        sourceSessionStarting_ = true;
        updateAdaptorButtonState();
        statusLabel_->setText("Starting Adaptor source session...");

        const auto dispatcherOwner = algorithmDispatcher_;
        startLifecycleTask([dispatcherOwner]
        {
            dispatcherOwner->beginSourceSession();
        }, [this](std::exception_ptr failure)
        {
            sourceSessionStarting_ = false;
            if (failure)
            {
                adaptorForwardingGate_.deactivate();
                setSourceSelectionEnabled(true);
                updateAdaptorButtonState();
                updateAdaptorForwardingStatusFromPlayback();
                statusLabel_->setText(
                    "Adaptor activation failed while starting the algorithm session.");
                return;
            }

            sourceSessionActive_ = true;
            if (templateMatchingConnector_)
                algorithmResultLabel_->setText(
                    "Template Matching: waiting for current source");

            // Frames received while the session was starting were preview-only.
            // Submit the newest frame once the new generation is ready.
            submitLatestFrameToAdaptor();
            updateAdaptorButtonState();
            updateAdaptorForwardingStatusFromPlayback();
            statusLabel_->setText(
                "Adaptor forwarding active. Press Deactivate Adaptor to pause delivery without clearing prior data.");
        });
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
        confirmButton_->setEnabled(!sourceSessionStarting_ &&
            (forwarding || latestSourceFrame_.has_value()));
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
        case 2: available = recordedSource_ && recordedSource_->isOpened(); break;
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
            !adaptorForwardingGate_.isActive() || !sourceSessionActive_ ||
            sourceSessionStarting_)
            return;
        std::uint64_t streamSequence = 0;
        if (!adaptorForwardingGate_.nextSequence(streamSequence))
        {
            adaptorForwardingGate_.deactivate();
            setSourceSelectionEnabled(true);
            updateAdaptorButtonState();
            updateAdaptorForwardingStatus(false);
            pipelineLabel_->setText("Pipeline: Adaptor sequence exhausted; forwarding paused");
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
        if (lifecycleTaskRunner_.isRunning() || shutdownComplete_ || sourceSessionStarting_)
            return;
        if (!adaptorForwardingGate_.activate()) return;
        setSourceSelectionEnabled(false);

        if (sourceSessionActive_)
        {
            submitLatestFrameToAdaptor();
            updateAdaptorButtonState();
            updateAdaptorForwardingStatusFromPlayback();
            statusLabel_->setText(
                "Adaptor forwarding active. Press Deactivate Adaptor to pause delivery without clearing prior data.");
            return;
        }

        beginSourceSession();
    }



    double positionToMilliseconds(int sliderPosition) const
    {
        if (!recordedSource_ || timelineSlider_->maximum() <= 0)
            return 0.0;
        return recordedSource_->durationSeconds() * 1000.0 * sliderPosition /
               timelineSlider_->maximum();
    }

    void setRecordedControlsEnabled(bool enabled)
    {
        const bool hasVideo = enabled && recordedSource_ && recordedSource_->isOpened();
        if (browseVideoButton_)
            browseVideoButton_->setEnabled(adaptorForwardingGate_.canChangeSource()
                && !anySourceActive() && recordedOption_ && recordedOption_->isChecked());
        timelineSlider_->setEnabled(hasVideo && recordedSource_->durationSeconds() > 0.0);
        startTimeSpinBox_->setEnabled(hasVideo && recordedSource_->durationSeconds() > 0.0);
        endTimeSpinBox_->setEnabled(hasVideo && recordedSource_->durationSeconds() > 0.0);
        applyRangeButton_->setEnabled(hasVideo && recordedSource_->durationSeconds() > 0.0);
        updatePlaybackButtonState();
    }

    void discoverCameras()
    {
        if (webcamSource_ && sourceSessionActive_)
        {
            requestSourceSessionEnd([this] { discoverCameras(); });
            return;
        }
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
        if (directSourceActive() && sourceSessionActive_)
        {
            requestSourceSessionEnd([this] { discoverWindows(); });
            return;
        }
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
        if (sourceSessionActive_)
        {
            requestSourceSessionEnd([this] { startCamera(); });
            return;
        }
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
        if (sourceSessionActive_)
        {
            requestSourceSessionEnd([this] { startDirect(); });
            return;
        }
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
        if (sourceSessionActive_)
        {
            requestSourceSessionEnd([this, filePath] { startRecorded(filePath); });
            return;
        }
        stopCamera();
        stopDirect();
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
    }

    double validatedRecordedFps() const
    {
        if (!recordedSource_)
            return 30.0;
        const double fps = recordedSource_->fps();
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
            if (!recordedSource_ || !recordedSource_->isOpened())
            {
                QMessageBox::information(this, "Recorded Video",
                    "Use Browse... to load a video before pressing Play.");
                return;
            }
            activeRangeSpinBox_ = nullptr;
            if (recordedSource_->positionMilliseconds() < recordedSource_->rangeStartMilliseconds() ||
                recordedSource_->positionMilliseconds() >= recordedSource_->rangeEndMilliseconds())
            {
                recordedSource_->seekMilliseconds(recordedSource_->rangeStartMilliseconds());
                showNextRecordedFrame();
            }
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
        if (!recordedSource_ || !recordedSource_->isOpened())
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
        statusLabel_->setText(QString("Applied range: %1–%2 s")
            .arg(startMs / 1000.0, 0, 'f', 3).arg(endMs / 1000.0, 0, 'f', 3));
    }

    void previewRecordedAtPosition(double targetMilliseconds)
    {
        if (!recordedSource_ || !recordedSource_->isOpened())
            return;

        const double durationMs = recordedSource_->durationSeconds() * 1000.0;
        if (!std::isfinite(durationMs) || durationMs <= 0.0)
            return;

        // Keep the selected timeline value exact, but seek just before EOF so a frame
        // can still be decoded when the slider is at the very end of the video.
        const double safeTargetMs = std::clamp(targetMilliseconds, 0.0,
            std::max(0.0, durationMs - 1.0));
        const double previousRangeStart = recordedSource_->rangeStartMilliseconds();
        const double previousRangeEnd = recordedSource_->rangeEndMilliseconds();

        // While selecting a new range endpoint, the target may be outside the
        // previously applied range. Temporarily allow previewing the whole file.
        recordedSource_->setRangeMilliseconds(0.0, durationMs);
        const bool seekSucceeded = recordedSource_->seekMilliseconds(safeTargetMs);
        if (seekSucceeded)
            showNextRecordedFrame();

        // Restore the applied playback range; the user's edits remain in the spin boxes
        // until Apply Range is clicked.
        recordedSource_->setRangeMilliseconds(previousRangeStart, previousRangeEnd);
    }

    void seekRecorded(int sliderPosition)
    {
        if (!recordedSource_ || !recordedSource_->isOpened())
            return;
        frameTimer_->stop();
        playPauseButton_->setText("Play");
        updateAdaptorForwardingStatusFromPlayback();
        const double targetMs = std::clamp(positionToMilliseconds(sliderPosition),
            recordedSource_->rangeStartMilliseconds(), recordedSource_->rangeEndMilliseconds());
        if (!recordedSource_->seekMilliseconds(targetMs))
        {
            statusLabel_->setText("Unable to seek to the selected position.");
            return;
        }
        showNextRecordedFrame();
    }

    void setSliderToCurrentPosition()
    {
        if (!recordedSource_ || !recordedSource_->isOpened())
            return;
        const double durationMs = recordedSource_->durationSeconds() * 1000.0;
        if (durationMs <= 0.0)
            return;
        const int value = std::clamp(static_cast<int>(std::lround(
            recordedSource_->positionMilliseconds() / durationMs * timelineSlider_->maximum())),
            0, timelineSlider_->maximum());
        timelineSlider_->setValue(value);
    }

    void setSliderToEndpoint(double milliseconds)
    {
        if (!recordedSource_ || !recordedSource_->isOpened())
            return;
        const double durationMs = recordedSource_->durationSeconds() * 1000.0;
        if (durationMs <= 0.0)
            return;
        const int value = std::clamp(static_cast<int>(std::lround(
            milliseconds / durationMs * timelineSlider_->maximum())), 0, timelineSlider_->maximum());
        timelineSlider_->setValue(value);
    }

    void updateTimelineMarkers()
    {
        if (!recordedSource_ || !recordedSource_->isOpened())
            return;
        const double durationMs = recordedSource_->durationSeconds() * 1000.0;
        if (durationMs <= 0.0)
            return;
        const int active = activeRangeSpinBox_ == startTimeSpinBox_ ? 1
                         : activeRangeSpinBox_ == endTimeSpinBox_ ? 2 : 0;
        timelineSlider_->setRangeMarkers(startTimeSpinBox_->value() * 1000.0 / durationMs,
            endTimeSpinBox_->value() * 1000.0 / durationMs, active);
    }

    void updatePreview()
    {
        if (recordedSource_) { showNextRecordedFrame(); return; }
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
            {
                // An asynchronous Source Reader poll may have no completed frame yet.
                // Keep the last known Adaptor forwarding state until a real state change.
                return;
            }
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

    void initializePipeline()
    {
        adaptor::ProcessingProfile profile;
        adaptor::AlgorithmInputSpec inputSpec;
        const auto configured = adaptorProcessor_.configure(profile, inputSpec);
        if (!configured.succeeded())
        {
            pipelineLabel_->setText("Pipeline: Adaptor configuration failed");
            selectTemplateButton_->setEnabled(false);
            return;
        }

        pipelineLabel_->setText("Pipeline: Adaptor ready; select a template");
    }


#ifdef INPUTSOURCE_ENABLE_R26_TEST_HOOKS
    void configureR26TestMode(int delayMs)
    {
        if (delayMs <= 0)
            return;
        if (delayMs < 250 || delayMs > 60000)
        {
            pipelineLabel_->setText("R-26 TEST MODE: delay must be between 250 and 60000 ms");
            return;
        }

        auto connector = std::make_shared<inputsource::testing::R26NonCooperativeConnector>(
            std::chrono::milliseconds(delayMs));
        if (!algorithmDispatcher_->addConnector(connector) || !algorithmDispatcher_->start())
        {
            pipelineLabel_->setText("R-26 TEST MODE: connector registration/start failed");
            return;
        }

        r26TestConnector_ = std::move(connector);
        r26TestDelayMs_ = delayMs;
        selectTemplateButton_->setEnabled(false);
        templateStatusLabel_->setText("R-26 non-cooperative test connector active");
        pipelineLabel_->setText(
            "R-26 TEST MODE: start a source, activate Adaptor, wait for the busy heartbeat, "
            "then deactivate Adaptor and close or stop the source.");
    }

    void updateR26TestStatus()
    {
        if (!r26TestConnector_)
            return;

        if (r26TestConnector_->isProcessing())
        {
            ++r26GuiHeartbeat_;
            pipelineLabel_->setText(
                QString("R-26 TEST: non-cooperative call active (%1 ms); GUI heartbeat %2")
                    .arg(r26TestDelayMs_)
                    .arg(r26GuiHeartbeat_));
        }
        else if (r26TestConnector_->completedExecutions() > 0)
        {
            pipelineLabel_->setText(
                QString("R-26 TEST: blocking call returned; completed %1 execution(s)")
                    .arg(r26TestConnector_->completedExecutions()));
        }
    }
#endif


    struct TemplateStopResult
    {
        bool sessionEnded = false;
        bool removed = false;
        QString error;
    };

    struct TemplateStartResult
    {
        bool started = false;
        bool sessionBegun = false;
        QString error;
    };

    void reportTemplateReplacementFailure(const QString& error)
    {
        templateStatusLabel_->setText("Template: replacement failed");
        pipelineLabel_->setText("Pipeline: Template Matching replacement failed");
        algorithmResultLabel_->setText(
            QString("Template Matching: %1").arg(error));
        selectTemplateButton_->setEnabled(true);
        setEnabled(!closeAfterLifecycle_);
    }

    void startTemplateCandidate(
        const std::shared_ptr<templatematching::TemplateMatchingConnector>& candidate,
        const QString& selectedPath,
        bool resumeSession,
        bool resumeFrameTimer)
    {
        try
        {
            TemplateMatchingRuntime::installResultHandler(
                algorithmDispatcher_, this, algorithmResultLabel_);
        }
        catch (const std::exception& error)
        {
            reportTemplateReplacementFailure(QString::fromLocal8Bit(error.what()));
            if (resumeFrameTimer && !closeAfterLifecycle_ && frameTimer_)
                frameTimer_->start();
            return;
        }
        catch (...)
        {
            reportTemplateReplacementFailure(
                "Could not install the Template Matching result handler.");
            if (resumeFrameTimer && !closeAfterLifecycle_ && frameTimer_)
                frameTimer_->start();
            return;
        }

        const auto result = std::make_shared<TemplateStartResult>();
        const auto dispatcherOwner = algorithmDispatcher_;
        startLifecycleTask([dispatcherOwner, candidate, resumeSession, result]
        {
            result->started = TemplateMatchingRuntime::addAndStart(
                dispatcherOwner, candidate, resumeSession,
                result->error, result->sessionBegun);
        }, [this, candidate, selectedPath, resumeSession, resumeFrameTimer, result]
           (std::exception_ptr failure)
        {
            if (result->started && !failure)
            {
                templateMatchingConnector_ = candidate;
                sourceSessionActive_ = result->sessionBegun;
                templateStatusLabel_->setText(
                    QString("Template: %1").arg(selectedPath));
                pipelineLabel_->setText(
                    "Pipeline: Adaptor and Template Matching ready");
                algorithmResultLabel_->setText(
                    "Template Matching: waiting for frames");
                selectTemplateButton_->setEnabled(true);
                setEnabled(!closeAfterLifecycle_);
                if (resumeFrameTimer && sourceSessionActive_ &&
                    !closeAfterLifecycle_ && frameTimer_)
                    frameTimer_->start();
                return;
            }

            if (resumeSession)
                sourceSessionActive_ = false;
            const QString message = !result->error.isEmpty()
                ? result->error
                : (failure
                    ? "Unexpected failure while starting Template Matching."
                    : "The new Template Matching connector could not be started.");
            reportTemplateReplacementFailure(message);
            if (resumeFrameTimer && !closeAfterLifecycle_ && frameTimer_)
                frameTimer_->start();
        });
    }

    void selectTemplate()
    {
        if (lifecycleTaskRunner_.isRunning() || shutdownComplete_)
            return;

        cv::Mat templateImage;
        QString selectedPath;
        QString error;
        if (!TemplateImageLoader::load(this, templateImage, selectedPath, error))
        {
            if (!error.isEmpty())
                QMessageBox::warning(this, "Template Loading Failed", error);
            return;
        }

        std::shared_ptr<templatematching::TemplateMatchingConnector> candidate;
        try
        {
            candidate = TemplateMatchingRuntime::createCandidate(
                std::move(templateImage));
        }
        catch (const std::exception& exception)
        {
            reportTemplateReplacementFailure(
                QString::fromLocal8Bit(exception.what()));
            return;
        }

        const bool resumeSession = sourceSessionActive_;
        const bool resumeFrameTimer =
            resumeSession && frameTimer_ && frameTimer_->isActive();
        if (resumeFrameTimer)
            frameTimer_->stop();

        selectTemplateButton_->setEnabled(false);
        setEnabled(false);

        if (!templateMatchingConnector_)
        {
            startTemplateCandidate(
                candidate, selectedPath, resumeSession, resumeFrameTimer);
            return;
        }

        const auto oldConnectorId = templateMatchingConnector_->descriptor().id;
        const auto result = std::make_shared<TemplateStopResult>();
        const auto dispatcherOwner = algorithmDispatcher_;
        startLifecycleTask([dispatcherOwner, oldConnectorId, resumeSession, result]
        {
            result->removed = TemplateMatchingRuntime::stopAndRemove(
                dispatcherOwner, oldConnectorId, resumeSession,
                result->error, result->sessionEnded);
        }, [this, candidate, selectedPath, resumeSession, resumeFrameTimer, result]
           (std::exception_ptr failure)
        {
            if (result->sessionEnded)
                sourceSessionActive_ = false;
            if (result->removed)
                templateMatchingConnector_.reset();

            if (failure || !result->removed)
            {
                const QString message = !result->error.isEmpty()
                    ? result->error
                    : "The previous Template Matching connector could not be stopped safely.";
                reportTemplateReplacementFailure(message);
                if (result->sessionEnded && resumeFrameTimer &&
                    !closeAfterLifecycle_ && frameTimer_)
                    frameTimer_->start();
                return;
            }

            // A pending close takes precedence over installing a replacement.
            if (closeAfterLifecycle_)
                return;

            startTemplateCandidate(
                candidate, selectedPath, resumeSession, resumeFrameTimer);
        });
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
            {
                auto sharedFrame = std::make_shared<adaptor::NormalizedFrame>(
                    std::move(normalizedFrame));
                algorithmDispatcher_->submit(std::move(sharedFrame));
            }
            adaptorWindow_->setTemporalStats(adaptorProcessor_.temporalStats());
            if (templateMatchingConnector_)
            {
                const auto metrics = algorithmDispatcher_->metrics(
                    templateMatchingConnector_->descriptor().id);
                pipelineLabel_->setText(QString("Pipeline: queued %1 | processed %2 | rejected %3")
                    .arg(metrics.enqueued).arg(metrics.processed).arg(metrics.rejected));
            }
            return true;
        }

        pipelineLabel_->setText("Pipeline: Adaptor rejected frame");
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
        if (adaptorForwardingGate_.isActive() && sourceSessionActive_ &&
            !sourceSessionStarting_)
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
                pipelineLabel_->setText("Pipeline: Adaptor sequence exhausted; forwarding paused");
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
        adaptorForwardingGate_.resetSequence();
        if (resumeForwarding && wasForwarding &&
            latestSourceFrame_ && latestSourceConnected_)
            submitLatestFrameToAdaptor();
        updateAdaptorButtonState();
        updateAdaptorForwardingStatusFromPlayback();
        pipelineLabel_->setText(wasForwarding && resumeForwarding
            ? "Pipeline: stream reset; forwarding resumed from sequence 1"
            : "Pipeline: Adaptor input reset; forwarding remains inactive");
    }

    void startLifecycleTask(
        std::function<void()> task,
        std::function<void(std::exception_ptr)> completion)
    {
        if (lifecycleTaskRunner_.isRunning() || shutdownComplete_)
            return;

        lifecycleTaskRunner_.start(std::move(task),
            [this, completion = std::move(completion)](std::exception_ptr failure) mutable
        {
            if (completion)
                completion(failure);

            // A close request received while another lifecycle operation was
            // active is replayed only after its GUI-thread continuation.
            if (closeAfterLifecycle_)
            {
                closeAfterLifecycle_ = false;
                close();
            }
        });
    }

    void requestSourceSessionEnd(std::function<void()> continuation)
    {
        if (!sourceSessionActive_)
        {
            if (continuation)
                continuation();
            return;
        }

        if (lifecycleTaskRunner_.isRunning() || shutdownComplete_)
            return;

        const bool restoreEnabled = isEnabled();
        if (frameTimer_)
            frameTimer_->stop();
        setEnabled(false);

        const auto dispatcherOwner = algorithmDispatcher_;
        startLifecycleTask([dispatcherOwner]
        {
            dispatcherOwner->endSourceSession();
        }, [this, continuation = std::move(continuation), restoreEnabled]
           (std::exception_ptr failure) mutable
        {
            if (failure)
            {
                if (statusLabel_)
                    statusLabel_->setText(
                        "Source transition failed while ending the algorithm session.");
                setEnabled(restoreEnabled);
                return;
            }

            sourceSessionActive_ = false;
            setEnabled(restoreEnabled);

            // A close request takes precedence over opening or discovering
            // another source after the current session has drained.
            if (!closeAfterLifecycle_ && continuation)
                continuation();
        });
    }

    void resetAdaptorStream()
    {
        if (lifecycleTaskRunner_.isRunning())
            return;

        const bool wasForwarding = adaptorForwardingGate_.isActive();
        if (!sourceSessionActive_)
        {
            completeAdaptorStreamReset(wasForwarding);
            return;
        }

        const bool resumeFrameTimer = frameTimer_ && frameTimer_->isActive();
        if (frameTimer_)
            frameTimer_->stop();
        setEnabled(false);

        struct ResetResult
        {
            bool ended = false;
            bool begun = false;
            std::string error;
        };
        const auto result = std::make_shared<ResetResult>();
        const auto dispatcherOwner = algorithmDispatcher_;
        startLifecycleTask([dispatcherOwner, result]
        {
            try
            {
                dispatcherOwner->endSourceSession();
                result->ended = true;
                dispatcherOwner->beginSourceSession();
                result->begun = true;
            }
            catch (const std::exception& error)
            {
                result->error = error.what();
            }
            catch (...)
            {
                result->error = "Unknown error during source-session reset";
            }
        }, [this, result, wasForwarding, resumeFrameTimer](std::exception_ptr failure)
        {
            // If end succeeded but begin failed, do not pretend a session is active.
            if (result->ended)
                sourceSessionActive_ = result->begun;

            const bool sessionUsable = !result->ended || result->begun;
            completeAdaptorStreamReset(wasForwarding, sessionUsable);
            if (!result->error.empty())
                statusLabel_->setText(
                    QString("Adaptor reset failed: %1")
                        .arg(QString::fromStdString(result->error)));
            if (failure)
                statusLabel_->setText("Adaptor reset task reported an unexpected failure.");

            setEnabled(true);
            if (resumeFrameTimer && sessionUsable && frameTimer_)
                frameTimer_->start();
        });
    }

    void stopCamera()
    {
        if (webcamSource_ && sourceSessionActive_)
        {
            requestSourceSessionEnd([this] { stopCamera(); });
            return;
        }
        if (webcamSource_)
        {
            webcamSource_->close();
            webcamSource_.reset();
        }
        // Stopping a capture source must not clear the last accepted Adaptor frame.
        if (frameTimer_ && !recordedSource_ && !directSourceActive()) frameTimer_->stop();
        const bool selected = webcamOption_ && webcamOption_->isChecked();
        if (cameraCombo_) cameraCombo_->setEnabled(selected && !anySourceActive());
        if (refreshCamerasButton_) refreshCamerasButton_->setEnabled(selected && !anySourceActive());
        updateStopButtonState();
        if (!recordedSource_ && !directSourceActive())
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
        if (sourceSessionActive_)
        {
            requestSourceSessionEnd([this] { stopRecordedStream(); });
            return;
        }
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
        if (recordedSource_ && sourceSessionActive_)
        {
            requestSourceSessionEnd([this] { stopRecorded(); });
            return;
        }
        if (recordedSource_)
        {
            recordedSource_->close();
            recordedSource_.reset();
        }
        latestSourceFrame_.reset();
        latestSourceConnected_ = false;
        updateAdaptorButtonState();
        latestSourceDescriptor_ = {};
        latestSourceLabel_.clear();
        latestRecordedVideoFrameNumber_ = 0;
        // Stopping a capture source must not clear the last accepted Adaptor frame.
        if (frameTimer_ && !webcamSource_ && !directSourceActive()) frameTimer_->stop();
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
        if (directSource_ && sourceSessionActive_)
        {
            requestSourceSessionEnd([this] { stopDirect(); });
            return;
        }
        if (directSource_)
        {
            directSource_->close();
            directSource_.reset();
        }
#endif
        // Stopping a capture source must not clear the last accepted Adaptor frame.
        if (frameTimer_ && !webcamSource_ && !recordedSource_) frameTimer_->stop();
        const bool selected = directOption_ && directOption_->isChecked();
        if (directWindowCombo_) directWindowCombo_->setEnabled(selected && !anySourceActive());
        if (refreshWindowsButton_) refreshWindowsButton_->setEnabled(selected && !anySourceActive());
        updateStopButtonState();
        if (!webcamSource_ && !recordedSource_)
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
    int r26TestDelayMs = 0;
#ifdef INPUTSOURCE_ENABLE_R26_TEST_HOOKS
    const std::string r26OptionPrefix = "--r26-test-noncooperative-ms=";
    for (int index = 1; index < argc; ++index)
    {
        const std::string argument(argv[index]);
        if (argument.compare(0, r26OptionPrefix.size(), r26OptionPrefix) == 0)
        {
            try
            {
                r26TestDelayMs = std::stoi(argument.substr(r26OptionPrefix.size()));
            }
            catch (...)
            {
                r26TestDelayMs = 0;
            }
            break;
        }
    }
#endif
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
    MainWindow window(nullptr, r26TestDelayMs);
    window.show();
    return app.exec();
}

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
#include <QPointer>
#include <QCheckBox>
#include <QPointF>
#include <optional>

#include "WebcamFrameSource.h"
#include "RecordedFrameSource.h"
#include "FrameManager.h"
#include "DownstreamHandoffGate.h"
#include "S01ToS02ContractPublisher.h"
#include "InputSource/MainWindowFactory.h"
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
        setMinimumHeight(66);
    }

    void setTimelineDuration(double seconds)
    {
        timelineDurationSeconds_ = std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0;
        update();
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
        const QRect handle = style()->subControlRect(
            QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        if (groove.width() <= 1)
            return;

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const int left = groove.left();
        const int right = groove.right();
        const int width = right - left;
        const int rulerY = 9;
        const int majorTickHeight = 12;
        const int minorTickHeight = 6;
        const double duration = timelineDurationSeconds_;

        if (duration > 0.0)
        {
            double majorStep = 10.0;
            while (duration / majorStep > 12.0)
                majorStep *= 2.0;
            while (duration / majorStep < 4.0 && majorStep > 1.0)
                majorStep /= 2.0;
            const double minorStep = majorStep / 5.0;

            painter.setPen(QPen(palette().color(QPalette::Mid), 1));
            for (double seconds = 0.0; seconds <= duration + minorStep * 0.25;
                 seconds += minorStep)
            {
                const int x = left + static_cast<int>(
                    std::lround((seconds / duration) * width));
                const bool major = std::abs(std::remainder(seconds, majorStep)) < 0.001 ||
                                   std::abs(seconds - duration) < 0.001;
                painter.drawLine(x, rulerY,
                    x, rulerY + (major ? majorTickHeight : minorTickHeight));
                if (major)
                {
                    const QString label = QString::number(seconds, 'f',
                        seconds < 10.0 && std::floor(seconds) == seconds ? 0 : 0) + QStringLiteral("s");
                    const int labelWidth = painter.fontMetrics().horizontalAdvance(label);
                    const int labelX = std::clamp(x - labelWidth / 2,
                        left, std::max(left, right - labelWidth));
                    painter.drawText(labelX, rulerY - 1, labelWidth, 12,
                        Qt::AlignHCenter | Qt::AlignBottom, label);
                }
            }
        }

        // Replace the native rectangular handle with a vertically elongated diamond.
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(QPalette::Window));
        painter.drawRect(handle.adjusted(-2, -2, 2, 2));
        const int currentX = handle.center().x();
        const int centerY = groove.center().y();
        QPolygon diamond;
        diamond << QPoint(currentX, centerY - 12)
                << QPoint(currentX + 5, centerY)
                << QPoint(currentX, centerY + 12)
                << QPoint(currentX - 5, centerY);
        painter.setPen(QPen(QColor(35, 35, 35), 1));
        painter.setBrush(QColor(255, 205, 45));
        painter.drawPolygon(diamond);

        const auto drawMarker = [&](double fraction, const QColor& color, bool active)
        {
            const int x = left + static_cast<int>(std::lround(fraction * width));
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

        if (duration > 0.0)
        {
            const double currentSeconds = duration *
                static_cast<double>(value() - minimum()) /
                std::max(1, maximum() - minimum());
            const QString currentLabel = QString::number(currentSeconds, 'f', 3) +
                QStringLiteral("s");
            const int labelWidth = painter.fontMetrics().horizontalAdvance(currentLabel) + 8;
            int maxLabelX = this->width() - labelWidth;
            if (maxLabelX < 0)
            {
                maxLabelX = 0;
            }

            int labelX = currentX - labelWidth / 2;
            if (labelX < 0)
            {
                labelX = 0;
            }
            if (labelX > maxLabelX)
            {
                labelX = maxLabelX;
            }
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(labelX, groove.bottom() + 22, labelWidth, 16,
                Qt::AlignHCenter | Qt::AlignVCenter, currentLabel);
        }
    }

private:
    double startFraction_ = 0.0;
    double endFraction_ = 1.0;
    double timelineDurationSeconds_ = 0.0;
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
bool makeDirectWindowConfiguration(
    HWND window,
    captureipc::SourceConfiguration& configuration,
    QString& error)
{
    if (!IsWindow(window))
    {
        error = QStringLiteral("The selected window no longer exists.");
        return false;
    }

    DWORD processId = 0;
    if (GetWindowThreadProcessId(window, &processId) == 0 || processId == 0)
    {
        error = QStringLiteral("Could not identify the selected window process.");
        return false;
    }

    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process)
    {
        error = QStringLiteral("Could not open the selected window process for identity verification.");
        return false;
    }

    FILETIME creationTime{}, exitTime{}, kernelTime{}, userTime{};
    const BOOL gotTimes = GetProcessTimes(
        process, &creationTime, &exitTime, &kernelTime, &userTime);
    CloseHandle(process);
    if (!gotTimes)
    {
        error = QStringLiteral("Could not snapshot the selected process creation time.");
        return false;
    }

    wchar_t className[1024]{};
    const int classLength = GetClassNameW(window, className,
        static_cast<int>(sizeof(className) / sizeof(className[0])));
    if (classLength <= 0)
    {
        error = QStringLiteral("Could not snapshot the selected window class.");
        return false;
    }

    const int utf8Length = WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, className, classLength,
        nullptr, 0, nullptr, nullptr);
    if (utf8Length <= 0)
    {
        error = QStringLiteral("Could not encode the selected window class as UTF-8.");
        return false;
    }

    std::string windowClass(static_cast<std::size_t>(utf8Length), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, className,
        classLength, windowClass.data(), utf8Length, nullptr, nullptr) != utf8Length)
    {
        error = QStringLiteral("Could not complete the selected window class snapshot.");
        return false;
    }

    ULARGE_INTEGER creation{};
    creation.LowPart = creationTime.dwLowDateTime;
    creation.HighPart = creationTime.dwHighDateTime;
    configuration = {};
    configuration.type = captureipc::WorkerSourceType::DirectWindow;
    configuration.windowHandle = static_cast<std::uint64_t>(
        reinterpret_cast<std::uintptr_t>(window));
    configuration.targetProcessId = processId;
    configuration.processCreationTime = creation.QuadPart;
    configuration.windowClassUtf8 = std::move(windowClass);
    return true;
}
#endif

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
    explicit MainWindow(
        std::function<void()> onOpenAlgorithmManager,
        std::function<void(bool)> onDownstreamHandoffChanged,
        inputsource::S01ToS02ContractPublisher::EventHandler publishEvent,
        QWidget* parent = nullptr)
        : QWidget(parent),
          onOpenAlgorithmManager_(std::move(onOpenAlgorithmManager)),
          onDownstreamHandoffChanged_(std::move(onDownstreamHandoffChanged)),
          contractPublisher_(std::move(publishEvent))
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

        mainLayout->addWidget(previewPanel, 1);

        statusLabel_ = new QLabel("Ready");
        mainLayout->addWidget(statusLabel_);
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
            updateDownstreamHandoffStatusWidgets();
        });
        statusRefreshTimer_->start();
        frameTimer_->setTimerType(Qt::PreciseTimer);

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
                this, [this]() { toggleDownstreamHandoff(); });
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
            updateDownstreamHandoffButtonState();
            statusLabel_->setText("Input source stopped. Adaptor data and results are retained.");
        });
#ifndef _WIN32
        connect(frameTimer_, &QTimer::timeout, this, [this]() { updatePreview(); });
#endif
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
            updateDownstreamHandoffStatusFromPlayback();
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
        updateDownstreamHandoffStatus(false);
        updateDownstreamHandoffButtonState();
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
            }, {}, &contractPublisher_);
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

    void resetDownstreamHandoffFromApplication()
    {
        resetDownstreamHandoff();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::FocusIn &&
            (watched == startTimeSpinBox_ || watched == endTimeSpinBox_) &&
            recordedIsOpen())
        {
            pauseSourcePlayback();
            playPauseButton_->setText("Play");
            updateDownstreamHandoffStatusFromPlayback();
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
        if (downstreamHandoffIsActive())
        {
            QMessageBox::information(this, "Adaptor Active",
                "Deactivate Adaptor before closing the application.");
            event->ignore();
            return;
        }
#ifdef _WIN32
        if (pipelineThread_.isRunning())
        {
            event->ignore();
            closeAfterPipelineShutdown_ = true;
            if (!pipelineShutdownComplete_)
            {
                pauseSourcePlayback();
                if (capturePipeline_)
                    pipelineRequestEpoch_ = capturePipeline_->shutdown();
            }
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
    QWidget* offlineStatusWidget_ = nullptr;
    QWidget* onlineStatusWidget_ = nullptr;
    QLabel* offlineIconLabel_ = nullptr;
    QLabel* onlineIconLabel_ = nullptr;
    QCheckBox* livePreviewCheckBox_ = nullptr;
    QTimer* statusRefreshTimer_ = nullptr;
    std::function<void()> onOpenAlgorithmManager_;
    std::function<void(bool)> onDownstreamHandoffChanged_;
    inputsource::S01ToS02ContractPublisher contractPublisher_;
    QPushButton* algorithmManagerButton_ = nullptr;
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
    bool pipelineLocked_ = false;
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
    inputsource::DownstreamHandoffGate downstreamHandoffGate_;
#endif
    QDoubleSpinBox* activeRangeSpinBox_ = nullptr;
    bool isSeeking_ = false;
    bool downstreamHandoffActive_ = false;
    bool downstreamHandoffStatusActive_ = false;
    std::optional<framecore::StandardFrame> latestSourceFrame_;
    framecore::SourceDescriptor latestSourceDescriptor_;
    QString latestSourceLabel_;
    bool latestSourceConnected_ = false;
    std::uint64_t latestRecordedVideoFrameNumber_ = 0;

    bool downstreamHandoffIsActive() const
    {
#ifdef _WIN32
        return downstreamHandoffActive_;
#else
        return downstreamHandoffGate_.isActive();
#endif
    }

    void notifyDownstreamHandoffStateChanged()
    {
        if (onDownstreamHandoffChanged_)
            onDownstreamHandoffChanged_(downstreamHandoffIsActive());
    }

    bool canStopSource() const { return !downstreamHandoffIsActive() && !pipelineLocked_; }
    bool canChangeSource() const { return !downstreamHandoffIsActive() && !pipelineLocked_; }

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

#ifdef _WIN32
    void requestRecordedSeek(double targetMilliseconds,
                             double rangeStartMilliseconds,
                             double rangeEndMilliseconds,
                             bool updateRange = false,
                             bool readAfter = true,
                             std::function<void()> completion = {},
                             bool resumePlaybackAfter = false)
    {
        if (!capturePipeline_ || !recordedIsOpen() ||
            !std::isfinite(rangeStartMilliseconds) ||
            !std::isfinite(rangeEndMilliseconds) ||
            rangeStartMilliseconds < 0.0 ||
            rangeEndMilliseconds <= rangeStartMilliseconds)
            return;

        const double safeTarget = std::clamp(targetMilliseconds,
            rangeStartMilliseconds,
            std::max(rangeStartMilliseconds, rangeEndMilliseconds - 0.001));
        pendingSeekTargetMilliseconds_ = safeTarget;
        pendingRangeUpdate_ = updateRange;
        startPlaybackAfterSeek_ = resumePlaybackAfter;
        pendingRangeStartMilliseconds_ = rangeStartMilliseconds;
        pendingRangeEndMilliseconds_ = rangeEndMilliseconds;
        pendingSeekCompletion_ = std::move(completion);
        capturePipeline_->seek(
            static_cast<std::uint64_t>(safeTarget * 1.0e6),
            static_cast<std::uint64_t>(rangeStartMilliseconds * 1.0e6),
            static_cast<std::uint64_t>(rangeEndMilliseconds * 1.0e6),
            readAfter);
    }

    void handlePipelineEvent(inputsource::CapturePipeline::Event event)
    {
        if (event.type == inputsource::CapturePipeline::EventType::Initialized)
        {
            if (!event.message.isEmpty())
                statusLabel_->setText(event.message);
            return;
        }
        if (event.epoch != pipelineRequestEpoch_)
            return;

        switch (event.type)
        {
        case inputsource::CapturePipeline::EventType::Opened:
            pipelineSourceOpen_ = true;
            pipelineSourceActive_ = true;
            latestSourceDescriptor_ = event.sourceDescriptor;
            latestSourceLabel_ = event.sourceLabel;
            latestSourceFrame_.reset();
            latestSourceConnected_ = false;
            latestRecordedVideoFrameNumber_ = 0;
            sourcePlaying_ = false;

            if (event.sourceLabel == QStringLiteral("Recorded"))
            {
                const auto& info = event.openInfo;
                if (info.durationNanoseconds == 0 || info.width <= 0 || info.height <= 0)
                {
                    statusLabel_->setText(
                        "Recorded worker opened the file but returned invalid duration or dimensions.");
                    pipelineRequestEpoch_ = capturePipeline_->stop();
                    break;
                }
                recordedDurationSeconds_ =
                    static_cast<double>(info.durationNanoseconds) / 1.0e9;
                recordedFps_ = (std::isfinite(info.fps) && info.fps >= 1.0 && info.fps <= 240.0)
                    ? info.fps : 30.0;
                recordedPositionMilliseconds_ = 0.0;
                recordedRangeStartMilliseconds_ = 0.0;
                recordedRangeEndMilliseconds_ = recordedDurationSeconds_ * 1000.0;
                startTimeSpinBox_->setRange(0.0, recordedDurationSeconds_);
                endTimeSpinBox_->setRange(0.0, recordedDurationSeconds_);
                startTimeSpinBox_->setValue(0.0);
                endTimeSpinBox_->setValue(recordedDurationSeconds_);
                videoInfoLabel_->setText(QString("%1 × %2 | %3 FPS | %4 s")
                    .arg(info.width).arg(info.height)
                    .arg(recordedFps_, 0, 'f', 2)
                    .arg(recordedDurationSeconds_, 0, 'f', 2));
                timelineSlider_->setValue(0);
                timelineSlider_->setTimelineDuration(recordedDurationSeconds_);
                updateTimelineMarkers();
                setRecordedControlsEnabled(recordedOption_->isChecked());
                capturePipeline_->requestFrame();
                statusLabel_->setText(
                    "Recorded video loaded in the isolated worker and paused. Press Play for preview.");
            }
            else
            {
                setRecordedControlsEnabled(false);
                startSourcePlayback(30);
                statusLabel_->setText(event.sourceLabel + QStringLiteral(" capture worker opened."));
            }

            cameraCombo_->setEnabled(false);
            refreshCamerasButton_->setEnabled(false);
            directWindowCombo_->setEnabled(false);
            refreshWindowsButton_->setEnabled(false);
            updateStopButtonState();
            updatePlaybackButtonState();
            updateDownstreamHandoffButtonState();
            break;

        case inputsource::CapturePipeline::EventType::SeekCompleted:
            recordedPositionMilliseconds_ =
                static_cast<double>(event.seekTargetNanoseconds) / 1.0e6;
            if (pendingRangeUpdate_)
            {
                recordedRangeStartMilliseconds_ = pendingRangeStartMilliseconds_;
                recordedRangeEndMilliseconds_ = pendingRangeEndMilliseconds_;
                startTimeSpinBox_->setValue(recordedRangeStartMilliseconds_ / 1000.0);
                endTimeSpinBox_->setValue(recordedRangeEndMilliseconds_ / 1000.0);
                pendingRangeUpdate_ = false;
            }
            setSliderToCurrentPosition();
            updateTimelineMarkers();
            if (pendingSeekCompletion_)
            {
                auto completion = std::move(pendingSeekCompletion_);
                completion();
            }
            if (startPlaybackAfterSeek_)
            {
                startPlaybackAfterSeek_ = false;
                const int interval = std::clamp(
                    static_cast<int>(std::lround(1000.0 / validatedRecordedFps())), 1, 1000);
                startSourcePlayback(interval);
                playPauseButton_->setText("Pause");
                updateDownstreamHandoffStatusFromPlayback();
            }
            break;

        case inputsource::CapturePipeline::EventType::Frame:
        {
            std::uint64_t presentationSequence = 0;
            if (event.frame)
            {
                auto frame = std::move(*event.frame);
                showFrame(frame, event.sourceDescriptor, event.sourceLabel, true);
                latestSourceFrame_ = std::move(frame);
                presentationSequence = latestSourceFrame_->sequence;
                latestRecordedVideoFrameNumber_ =
                    latestSourceFrame_->displayFrameNumber;
                if (event.sourceLabel == QStringLiteral("Recorded"))
                {
                    if (latestSourceFrame_->mediaTimestamp &&
                        latestSourceFrame_->mediaTimestamp->isValid())
                    {
                        recordedPositionMilliseconds_ =
                            static_cast<double>(latestSourceFrame_->mediaTimestamp->value.count()) / 1.0e6;
                    }
                    else if (recordedFps_ > 0.0)
                    {
                        recordedPositionMilliseconds_ =
                            static_cast<double>(latestRecordedVideoFrameNumber_ - 1) *
                            1000.0 / recordedFps_;
                    }
                    if (!isSeeking_ && !activeRangeSpinBox_)
                        setSliderToCurrentPosition();
                    statusLabel_->setText(QString("Recorded | Position: %1 s | Range: %2–%3 s | Frame %4")
                        .arg(recordedPositionMilliseconds_ / 1000.0, 0, 'f', 3)
                        .arg(recordedRangeStartMilliseconds_ / 1000.0, 0, 'f', 3)
                        .arg(recordedRangeEndMilliseconds_ / 1000.0, 0, 'f', 3)
                        .arg(latestRecordedVideoFrameNumber_));
                    if (restoreRangeAfterPreview_)
                    {
                        restoreRangeAfterPreview_ = false;
                        requestRecordedSeek(recordedRangeStartMilliseconds_,
                            recordedRangeStartMilliseconds_, recordedRangeEndMilliseconds_,
                            false, false);
                    }
                }
            }
            const bool previousHandoffState = downstreamHandoffActive_;
            downstreamHandoffActive_ = event.downstreamHandoffActive;
            if (previousHandoffState != downstreamHandoffActive_)
                notifyDownstreamHandoffStateChanged();
            setSourceSelectionEnabled(!downstreamHandoffActive_);
            if (!event.message.isEmpty())
                statusLabel_->setText(QStringLiteral("Adaptor: ") + event.message);
            updateDownstreamHandoffButtonState();
            updateDownstreamHandoffStatusFromPlayback();
            updatePlaybackButtonState();
            if (capturePipeline_ && presentationSequence != 0)
                capturePipeline_->acknowledgeFrame(event.epoch, presentationSequence);
            break;
        }

        case inputsource::CapturePipeline::EventType::EndOfStream:
            recordedPositionMilliseconds_ = recordedRangeEndMilliseconds_;
            pauseSourcePlayback();
            playPauseButton_->setText("Play");
            setSliderToCurrentPosition();
            updateDownstreamHandoffStatusFromPlayback();
            updatePlaybackButtonState();
            updateStopButtonState();
            statusLabel_->setText("End of selected video range. Press Play to replay the range.");
            break;

        case inputsource::CapturePipeline::EventType::SourceLost:
        case inputsource::CapturePipeline::EventType::Error:
            pauseSourcePlayback();
            pendingSeekCompletion_ = {};
            pendingRangeUpdate_ = false;
            startPlaybackAfterSeek_ = false;
            restoreRangeAfterPreview_ = false;
            statusLabel_->setText(event.message.isEmpty()
                ? "Capture worker reported a source failure."
                : event.message);
            break;

        case inputsource::CapturePipeline::EventType::Stopped:
            pipelineSourceOpen_ = false;
            pipelineSourceActive_ = false;
            sourcePlaying_ = false;
            recordedFilePath_.clear();
            recordedDurationSeconds_ = 0.0;
            recordedFps_ = 30.0;
            recordedPositionMilliseconds_ = 0.0;
            recordedRangeStartMilliseconds_ = 0.0;
            recordedRangeEndMilliseconds_ = 0.0;
            pendingSeekCompletion_ = {};
            pendingRangeUpdate_ = false;
            startPlaybackAfterSeek_ = false;
            restoreRangeAfterPreview_ = false;
            latestSourceFrame_.reset();
            latestSourceConnected_ = false;
            latestSourceDescriptor_ = {};
            latestSourceLabel_.clear();
            latestRecordedVideoFrameNumber_ = 0;
            updateDownstreamHandoffButtonState();
            setRecordedControlsEnabled(false);
            timelineSlider_->setValue(0);
            startTimeSpinBox_->setRange(0.0, 0.0);
            endTimeSpinBox_->setRange(0.0, 0.0);
            startTimeSpinBox_->setValue(0.0);
            endTimeSpinBox_->setValue(0.0);
            applyRangeButton_->setEnabled(false);
            videoInfoLabel_->setText("No video loaded.");
            setSourceSelectionEnabled(true);
            updatePlaybackButtonState();
            updateStopButtonState();
            updateDownstreamHandoffStatusFromPlayback();
            previewLabel_->setPixmap(QPixmap());
            previewLabel_->setText("Select an input source. Use Browse to load a recorded video.");
            statusLabel_->setText("Input source stopped. Adaptor data and results are retained.");
            break;

        case inputsource::CapturePipeline::EventType::ShutdownComplete:
            pipelineShutdownComplete_ = true;
            pipelineThread_.quit();
            break;

        case inputsource::CapturePipeline::EventType::ShutdownFailed:
            pipelineLocked_ = true;
            {
                const bool previousHandoffState = downstreamHandoffActive_;
                downstreamHandoffActive_ = event.downstreamHandoffActive;
                if (previousHandoffState != downstreamHandoffActive_)
                    notifyDownstreamHandoffStateChanged();
            }
            statusLabel_->setText(QString("Capture worker shutdown failed; source access remains locked: %1")
                .arg(event.message));
            pipelineShutdownComplete_ = false;
            setSourceSelectionEnabled(false);
            updateDownstreamHandoffButtonState();
            updatePlaybackButtonState();
            updateStopButtonState();
            break;

        case inputsource::CapturePipeline::EventType::DownstreamHandoffUpdated:
        {
            const bool previousHandoffState = downstreamHandoffActive_;
            downstreamHandoffActive_ = event.downstreamHandoffActive;
            if (previousHandoffState != downstreamHandoffActive_)
                notifyDownstreamHandoffStateChanged();
            setSourceSelectionEnabled(!downstreamHandoffActive_);
            if (!event.message.isEmpty())
                statusLabel_->setText(event.message);
            updateDownstreamHandoffStatusFromPlayback();
            updateDownstreamHandoffButtonState();
            break;
        }
        }
    }
#endif

    bool directSourceActive() const
    {
#ifdef _WIN32
        return pipelineSourceActive_ &&
            activeSourceType_ == captureipc::WorkerSourceType::DirectWindow;
#else
        return false;
#endif
    }

    bool anySourceActive() const
    {
#ifdef _WIN32
        return pipelineSourceActive_;
#else
        return webcamSourceActive() ||
            (recordedSessionExists() && (!recordedIsOpen() || sourcePlaybackActive())) ||
            directSourceActive();
#endif
    }

    void updateStopButtonState()
    {
        if (stopButton_)
            stopButton_->setEnabled(canStopSource() && anySourceActive());
    }

    void setSourceSelectionEnabled(bool enabled)
    {
        enabled = enabled && canChangeSource();
        directOption_->setEnabled(enabled);
        recordedOption_->setEnabled(enabled);
        webcamOption_->setEnabled(enabled);
        directWindowCombo_->setEnabled(enabled && directOption_->isChecked());
        refreshWindowsButton_->setEnabled(enabled && directOption_->isChecked());
        cameraCombo_->setEnabled(enabled && webcamOption_->isChecked() && !cameras_.empty());
        refreshCamerasButton_->setEnabled(enabled && webcamOption_->isChecked());
        browseVideoButton_->setEnabled(enabled && recordedOption_->isChecked() && !anySourceActive());
        updateDownstreamHandoffButtonState();
        updatePlaybackButtonState();
        updateStopButtonState();
    }

    void updateDownstreamHandoffStatusWidgets()
    {
        if (offlineStatusWidget_)
            offlineStatusWidget_->setVisible(!downstreamHandoffStatusActive_);
        if (onlineStatusWidget_)
            onlineStatusWidget_->setVisible(downstreamHandoffStatusActive_);
    }

    void updateDownstreamHandoffStatus(bool active)
    {
        downstreamHandoffStatusActive_ = active;
        updateDownstreamHandoffStatusWidgets();
    }

    void updateDownstreamHandoffStatusFromPlayback()
    {
        updateDownstreamHandoffStatus(downstreamHandoffIsActive() && sourcePlaybackActive());
    }

    void updateDownstreamHandoffButtonState()
    {
        if (!confirmButton_) return;
        const bool forwarding = downstreamHandoffIsActive();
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
            available = directSourceActive();
            if (!available) available = directWindowCombo_->currentIndex() >= 0 &&
                directWindowCombo_->currentIndex() < static_cast<int>(windows_.size());
#endif
            break;
        case 2: available = recordedIsOpen(); break;
        case 3:
            available = webcamSourceActive();
            if (!available) available = cameraCombo_->currentIndex() >= 0 &&
                cameraCombo_->currentIndex() < static_cast<int>(cameras_.size());
            break;
        default: break;
        }
        playPauseButton_->setEnabled(available && !pipelineLocked_);
        playPauseButton_->setText(sourcePlaybackActive() ? "Pause" : "Play");
    }

#ifndef _WIN32
    bool beginDownstreamSession()
    {
        if (contractPublisher_.hasActiveSession())
            return true;
        const auto result = contractPublisher_.beginSession(
            latestSourceDescriptor_, latestSourceLabel_.toStdString());
        if (!result.succeeded())
        {
            statusLabel_->setText(QStringLiteral("Downstream handoff could not start: %1")
                .arg(QString::fromStdString(result.message)));
            return false;
        }
        return true;
    }

    void endDownstreamSession(
        rod::contracts::s01s02::SessionEndReasonV1 reason)
    {
        if (contractPublisher_.hasActiveSession())
            (void)contractPublisher_.endSession(reason);
    }

    bool publishFrameToDownstream(
        const framecore::StandardFrame& sourceFrame,
        const framecore::SourceDescriptor& sourceDescriptor)
    {
        if (!downstreamHandoffGate_.isActive() || !beginDownstreamSession())
            return false;

        std::uint64_t streamSequence = 0;
        if (!downstreamHandoffGate_.nextSequence(streamSequence))
        {
            downstreamHandoffGate_.deactivate();
            endDownstreamSession(
                rod::contracts::s01s02::SessionEndReasonV1::UserStopped);
            setSourceSelectionEnabled(true);
            updateDownstreamHandoffButtonState();
            updateDownstreamHandoffStatus(false);
            statusLabel_->setText("Downstream sequence exhausted; handoff paused.");
            return false;
        }

        framecore::StandardFrame forwardedFrame = sourceFrame;
        downstreamHandoffGate_.stampFrame(forwardedFrame, streamSequence);
        const auto result = contractPublisher_.publishFrame(
            forwardedFrame, sourceDescriptor);
        if (!result.succeeded())
        {
            downstreamHandoffGate_.rollbackSequence(streamSequence);
            statusLabel_->setText(QStringLiteral("Downstream frame was rejected: %1")
                .arg(QString::fromStdString(result.message)));
            return false;
        }
        return true;
    }
#endif

    void submitLatestFrameToDownstream()
    {
#ifdef _WIN32
        if (capturePipeline_ && latestSourceFrame_ && latestSourceConnected_)
            capturePipeline_->setDownstreamHandoffActive(true);
#else
        if (latestSourceFrame_ && latestSourceConnected_ &&
            downstreamHandoffGate_.isActive())
            (void)publishFrameToDownstream(*latestSourceFrame_, latestSourceDescriptor_);
#endif
    }

    void toggleDownstreamHandoff()
    {
#ifdef _WIN32
        if (pipelineLocked_ && !downstreamHandoffIsActive())
        {
            QMessageBox::warning(this, "Capture Worker Locked",
                "The previous worker could not be confirmed terminated. New capture and downstream handoff activation are disabled.");
            return;
        }
        if (downstreamHandoffIsActive())
        {
            if (capturePipeline_)
                capturePipeline_->setDownstreamHandoffActive(false);
            downstreamHandoffActive_ = false;
            setSourceSelectionEnabled(true);
            updateDownstreamHandoffButtonState();
            updateDownstreamHandoffStatusFromPlayback();
            notifyDownstreamHandoffStateChanged();
            statusLabel_->setText("Downstream handoff paused. Source selection is unlocked; previously received data is retained.");
            return;
        }
        if (!latestSourceFrame_ || !latestSourceConnected_)
        {
            QMessageBox::information(this, "Downstream Input",
                "Start the selected source and wait for its first preview frame before activating downstream handoff.");
            return;
        }
        if (!capturePipeline_)
            return;
        capturePipeline_->setDownstreamHandoffActive(true);
        downstreamHandoffActive_ = true;
        setSourceSelectionEnabled(false);
        updateDownstreamHandoffButtonState();
        updateDownstreamHandoffStatusFromPlayback();
        notifyDownstreamHandoffStateChanged();
        statusLabel_->setText("Downstream handoff active. Deactivate it before changing the source.");
#else
        if (downstreamHandoffGate_.isActive())
        {
            downstreamHandoffGate_.deactivate();
            endDownstreamSession(
                rod::contracts::s01s02::SessionEndReasonV1::UserStopped);
            setSourceSelectionEnabled(true);
            updateDownstreamHandoffButtonState();
            updateDownstreamHandoffStatusFromPlayback();
            notifyDownstreamHandoffStateChanged();
            statusLabel_->setText("Downstream handoff paused. Source selection is unlocked; previously received data is retained.");
            return;
        }
        if (!latestSourceFrame_ || !latestSourceConnected_)
        {
            QMessageBox::information(this, "Downstream Input",
                "Start the selected source and wait for its first preview frame before activating downstream handoff.");
            return;
        }
        if (!downstreamHandoffGate_.activate())
            return;
        setSourceSelectionEnabled(false);
        submitLatestFrameToDownstream();
        updateDownstreamHandoffButtonState();
        updateDownstreamHandoffStatusFromPlayback();
        notifyDownstreamHandoffStateChanged();
        statusLabel_->setText("Downstream handoff active. Deactivate it before changing the source.");
#endif
    }

    void openAlgorithmManagerWindow()
    {
        if (!downstreamHandoffIsActive() || !onOpenAlgorithmManager_)
            return;

        onOpenAlgorithmManager_();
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
            browseVideoButton_->setEnabled(canChangeSource()
                && !anySourceActive() && recordedOption_ && recordedOption_->isChecked());
        timelineSlider_->setEnabled(hasVideo);
        startTimeSpinBox_->setEnabled(hasVideo);
        endTimeSpinBox_->setEnabled(hasVideo);
        applyRangeButton_->setEnabled(hasVideo);
        updatePlaybackButtonState();
    }

    void discoverCameras()
    {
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
        if (!canChangeSource() || !capturePipeline_)
            return;
        const int selectedIndex = cameraCombo_->currentIndex();
        if (selectedIndex < 0 || selectedIndex >= static_cast<int>(cameras_.size()))
        {
            QMessageBox::warning(this, "No Camera", "No camera is available. Refresh the camera list.");
            updatePlaybackButtonState();
            return;
        }

        const auto& camera = cameras_[static_cast<std::size_t>(selectedIndex)];
        captureipc::SourceConfiguration configuration;
        configuration.type = captureipc::WorkerSourceType::WebcamDevice;
        configuration.cameraIndex = camera.index;
        configuration.cameraBackend = camera.backend;
        configuration.webcamSymbolicLinkUtf8 = camera.symbolicLink;
        activeSourceType_ = captureipc::WorkerSourceType::WebcamDevice;
        pipelineSourceActive_ = true;
        pipelineSourceOpen_ = false;
        sourcePlaying_ = false;
        recordedFilePath_.clear();
        latestSourceFrame_.reset();
        latestSourceConnected_ = false;
        previewLabel_->setText("Starting isolated webcam capture worker...");
        statusLabel_->setText("Starting Webcam worker; no in-process fallback is available.");
        cameraCombo_->setEnabled(false);
        refreshCamerasButton_->setEnabled(false);
        directWindowCombo_->setEnabled(false);
        refreshWindowsButton_->setEnabled(false);
        setRecordedControlsEnabled(false);
        pipelineRequestEpoch_ = capturePipeline_->open(
            std::move(configuration), QStringLiteral("WEBCam"));
        updateStopButtonState();
        updatePlaybackButtonState();
#else
        if (webcamSource_ && webcamSource_->isOpened())
        {
            startSourcePlayback(30);
            playPauseButton_->setText("Pause");
            updateStopButtonState();
            updatePlaybackButtonState();
            updateDownstreamHandoffStatusFromPlayback();
            statusLabel_->setText("WEBCam preview running.");
            return;
        }
        if (!canChangeSource())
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
            startSourcePlayback(30);
            playPauseButton_->setText("Pause");
            updatePlaybackButtonState();
            updateDownstreamHandoffStatusFromPlayback();
        }
        catch (const std::exception& error)
        {
            stopCamera();
            QMessageBox::critical(this, "Camera Error",
                QString("Could not start webcam:\n%1").arg(QString::fromLocal8Bit(error.what())));
        }
#endif
    }

    void startDirect()
    {
#ifndef _WIN32
        QMessageBox::information(this, "Direct Capture",
            "Direct capture uses Windows Graphics Capture and is available on Windows only.");
        return;
#else
        if (!canChangeSource() || !capturePipeline_)
            return;
        const int selectedIndex = directWindowCombo_->currentIndex();
        if (selectedIndex < 0 || selectedIndex >= static_cast<int>(windows_.size()))
        {
            QMessageBox::warning(this, "No Window", "No window is available. Click Refresh Windows.");
            updatePlaybackButtonState();
            return;
        }

        captureipc::SourceConfiguration configuration;
        QString identityError;
        const HWND hwnd = windows_[static_cast<std::size_t>(selectedIndex)].handle;
        if (!makeDirectWindowConfiguration(hwnd, configuration, identityError))
        {
            discoverWindows();
            QMessageBox::warning(this, "Window Identity Unavailable", identityError);
            return;
        }

        activeSourceType_ = captureipc::WorkerSourceType::DirectWindow;
        pipelineSourceActive_ = true;
        pipelineSourceOpen_ = false;
        sourcePlaying_ = false;
        recordedFilePath_.clear();
        latestSourceFrame_.reset();
        latestSourceConnected_ = false;
        previewLabel_->setText("Starting isolated Direct capture worker...");
        statusLabel_->setText("Starting Direct worker with a verified HWND/process identity snapshot.");
        directWindowCombo_->setEnabled(false);
        refreshWindowsButton_->setEnabled(false);
        cameraCombo_->setEnabled(false);
        refreshCamerasButton_->setEnabled(false);
        setRecordedControlsEnabled(false);
        pipelineRequestEpoch_ = capturePipeline_->open(
            std::move(configuration), QStringLiteral("Direct"));
        updateStopButtonState();
        updatePlaybackButtonState();
#endif
    }

    void browseRecorded()
    {
        if (!canChangeSource())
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
#ifndef _WIN32
        if (webcamSourceActive() || directSourceActive())
        {
            QMessageBox::warning(this, "Input Source Busy",
                "Stop the active input source before loading a recorded video.");
            return;
        }
#endif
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
        if (!canChangeSource())
            return;
#ifdef _WIN32
        if (!capturePipeline_)
            return;
        const QByteArray utf8Path = filePath.toUtf8();
        captureipc::SourceConfiguration configuration;
        configuration.type = captureipc::WorkerSourceType::RecordedFile;
        configuration.filePathUtf8.assign(
            utf8Path.constData(), static_cast<std::size_t>(utf8Path.size()));

        activeSourceType_ = captureipc::WorkerSourceType::RecordedFile;
        pipelineSourceActive_ = true;
        pipelineSourceOpen_ = false;
        sourcePlaying_ = false;
        recordedFilePath_ = filePath;
        recordedDurationSeconds_ = 0.0;
        recordedFps_ = 30.0;
        recordedPositionMilliseconds_ = 0.0;
        recordedRangeStartMilliseconds_ = 0.0;
        recordedRangeEndMilliseconds_ = 0.0;
        restoreRangeAfterPreview_ = false;
        pendingSeekCompletion_ = {};
        latestSourceFrame_.reset();
        latestSourceConnected_ = false;
        latestRecordedVideoFrameNumber_ = 0;
        activeRangeSpinBox_ = nullptr;
        previewLabel_->setText("Opening video in the isolated capture worker...");
        statusLabel_->setText("Starting Recorded worker; no in-process fallback is available.");
        setRecordedControlsEnabled(false);
        cameraCombo_->setEnabled(false);
        refreshCamerasButton_->setEnabled(false);
        directWindowCombo_->setEnabled(false);
        refreshWindowsButton_->setEnabled(false);
        pipelineRequestEpoch_ = capturePipeline_->open(
            std::move(configuration), QStringLiteral("Recorded"));
        updateStopButtonState();
        updatePlaybackButtonState();
#else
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
            updateDownstreamHandoffStatus(false);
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
        if (sourcePlaybackActive())
        {
            pauseSourcePlayback();
            playPauseButton_->setText("Play");
            updateDownstreamHandoffStatusFromPlayback();
            statusLabel_->setText("Input source paused.");
            updatePlaybackButtonState();
            updateStopButtonState();
            return;
        }

        switch (sourceGroup_->checkedId())
        {
        case 1:
            if (directSourceActive())
            {
                startSourcePlayback(30);
                playPauseButton_->setText("Pause");
                updateDownstreamHandoffStatusFromPlayback();
            }
            else
                startDirect();
            return;
        case 2:
            if (!recordedIsOpen())
            {
#ifdef _WIN32
                if (pipelineSourceActive_ &&
                    activeSourceType_ == captureipc::WorkerSourceType::RecordedFile)
                    statusLabel_->setText("Recorded worker is still opening.");
                else
#endif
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
                    false, true, {}, true);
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
            startSourcePlayback(std::clamp(
                static_cast<int>(std::lround(1000.0 / validatedRecordedFps())), 1, 1000));
            playPauseButton_->setText("Pause");
            updateStopButtonState();
            updateDownstreamHandoffStatusFromPlayback();
            statusLabel_->setText("Recorded preview playing.");
            updatePlaybackButtonState();
            return;
        case 3:
            if (webcamSourceActive())
            {
                startSourcePlayback(30);
                playPauseButton_->setText("Pause");
                updateDownstreamHandoffStatusFromPlayback();
            }
            else
                startCamera();
            return;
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
        pauseSourcePlayback();
        playPauseButton_->setText("Play");
        updateDownstreamHandoffStatusFromPlayback();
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
        pauseSourcePlayback();
        playPauseButton_->setText("Play");
        updateDownstreamHandoffStatusFromPlayback();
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
        // Capture and frame normalization are owned by CapturePipeline's thread.
        return;
#else
        if (recordedSource_) { showNextRecordedFrame(); return; }
        if (!webcamSource_ || !webcamSource_->isOpened())
        {
            endDownstreamSession(rod::contracts::s01s02::SessionEndReasonV1::SourceLost);
            updateDownstreamHandoffStatus(false);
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
            updateDownstreamHandoffButtonState();
            updateDownstreamHandoffStatusFromPlayback();
        }
        catch (const std::exception& error)
        {
            stopCamera();
            QMessageBox::critical(this, "Video Error",
                QString("Could not process the video frame:\n%1").arg(QString::fromLocal8Bit(error.what())));
        }
#endif
    }

    void showNextRecordedFrame()
    {
#ifdef _WIN32
        if (capturePipeline_)
            capturePipeline_->requestFrame();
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
                endDownstreamSession(rod::contracts::s01s02::SessionEndReasonV1::EndOfStream);
                frameTimer_->stop();
                playPauseButton_->setText("Play");
                setSliderToCurrentPosition();
                updateDownstreamHandoffStatusFromPlayback();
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
            updateDownstreamHandoffButtonState();
            if (!isSeeking_ && !activeRangeSpinBox_)
                setSliderToCurrentPosition();
            const double pos = recordedSource_->positionMilliseconds() / 1000.0;
            statusLabel_->setText(QString("Recorded | Position: %1 s | Range: %2–%3 s | Frame %4")
                .arg(pos, 0, 'f', 3)
                .arg(recordedSource_->rangeStartMilliseconds() / 1000.0, 0, 'f', 3)
                .arg(recordedSource_->rangeEndMilliseconds() / 1000.0, 0, 'f', 3)
                .arg(latestRecordedVideoFrameNumber_));
            updateDownstreamHandoffStatusFromPlayback();
        }
        catch (const std::exception& error)
        {
            frameTimer_->stop();
            playPauseButton_->setText("Play");
            updateDownstreamHandoffStatusFromPlayback();
            updatePlaybackButtonState();
            QMessageBox::critical(this, "Video Error",
                QString("Could not process recorded video frame:\n%1").arg(QString::fromLocal8Bit(error.what())));
        }
#endif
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
#ifndef _WIN32
        if (downstreamHandoffGate_.isActive() &&
            !publishFrameToDownstream(standardFrame, sourceDescriptor))
            updateDownstreamHandoffButtonState();
#endif
        renderPreviewFrame(standardFrame);
        if (sourceLabel != "Recorded")
        {
            statusLabel_->setText(QString("%1 | %2 x %3 | Frame %4")
                .arg(sourceLabel).arg(image.cols).arg(image.rows)
                .arg(standardFrame.displayFrameNumber));
        }
    }



    void completeDownstreamHandoffReset(bool wasForwarding, bool resumeForwarding = true)
    {
#ifdef _WIN32
        if (capturePipeline_)
            capturePipeline_->resetDownstreamHandoff();
        updateDownstreamHandoffButtonState();
        updateDownstreamHandoffStatusFromPlayback();
        statusLabel_->setText(wasForwarding && resumeForwarding
            ? "Downstream stream reset; forwarding resumed from sequence 1"
            : "Downstream input reset; forwarding remains inactive");
#else
        if (wasForwarding)
            endDownstreamSession(
                rod::contracts::s01s02::SessionEndReasonV1::UserStopped);
        downstreamHandoffGate_.resetSequence();
        if (resumeForwarding && wasForwarding &&
            latestSourceFrame_ && latestSourceConnected_)
        {
            if (!beginDownstreamSession() ||
                !publishFrameToDownstream(*latestSourceFrame_, latestSourceDescriptor_))
                statusLabel_->setText("Downstream stream reset could not be completed.");
        }
        setSourceSelectionEnabled(!downstreamHandoffGate_.isActive());
        updateDownstreamHandoffButtonState();
        updateDownstreamHandoffStatusFromPlayback();
        if (wasForwarding && resumeForwarding)
            statusLabel_->setText("Downstream stream reset; forwarding resumed from sequence 1");
        else
            statusLabel_->setText("Downstream input reset; forwarding remains inactive");
#endif
    }

    void resetDownstreamHandoff()
    {
        const bool wasForwarding = downstreamHandoffIsActive();
        completeDownstreamHandoffReset(wasForwarding);
    }

    void stopCamera()
    {
#ifdef _WIN32
        if (capturePipeline_ && pipelineSourceActive_ &&
            activeSourceType_ == captureipc::WorkerSourceType::WebcamDevice)
        {
            pauseSourcePlayback();
            pipelineRequestEpoch_ = capturePipeline_->stop();
        }
#else
        if (webcamSource_)
        {
            endDownstreamSession(rod::contracts::s01s02::SessionEndReasonV1::UserStopped);
            webcamSource_->close();
            webcamSource_.reset();
        }
        if (frameTimer_ && !recordedIsOpen() && !directSourceActive()) frameTimer_->stop();
        const bool selected = webcamOption_ && webcamOption_->isChecked();
        if (cameraCombo_) cameraCombo_->setEnabled(selected && !anySourceActive());
        if (refreshCamerasButton_) refreshCamerasButton_->setEnabled(selected && !anySourceActive());
        updateStopButtonState();
        if (!recordedIsOpen() && !directSourceActive())
        {
            latestSourceFrame_.reset();
            latestSourceConnected_ = false;
            updateDownstreamHandoffButtonState();
            if (previewLabel_)
            {
                previewLabel_->setPixmap(QPixmap());
                previewLabel_->setText(selected ? "Camera stopped. Press Play to start preview."
                                                : "Select an input source. Use Browse to load a recorded video.");
            }
            if (statusLabel_) statusLabel_->setText("Ready");
        }
        if (playPauseButton_) { playPauseButton_->setText("Play"); updatePlaybackButtonState(); }
        updateDownstreamHandoffStatusFromPlayback();
#endif
    }

    void stopRecordedStream()
    {
        pauseSourcePlayback();
        if (playPauseButton_) playPauseButton_->setText("Play");
        updatePlaybackButtonState();
        updateStopButtonState();
        updateDownstreamHandoffStatusFromPlayback();
        statusLabel_->setText(
            "Recorded playback stopped. The loaded video, preview position and Adaptor data are retained.");
    }

    void stopRecorded()
    {
#ifdef _WIN32
        if (capturePipeline_ && pipelineSourceActive_ &&
            activeSourceType_ == captureipc::WorkerSourceType::RecordedFile)
        {
            pauseSourcePlayback();
            pipelineRequestEpoch_ = capturePipeline_->stop();
        }
#else
        if (recordedSource_)
        {
            endDownstreamSession(rod::contracts::s01s02::SessionEndReasonV1::UserStopped);
            recordedSource_->close();
            recordedSource_.reset();
        }
        if (frameTimer_ && !webcamSource_ && !directSourceActive()) frameTimer_->stop();
        latestSourceFrame_.reset();
        latestSourceConnected_ = false;
        updateDownstreamHandoffButtonState();
        latestSourceDescriptor_ = {};
        latestSourceLabel_.clear();
        latestRecordedVideoFrameNumber_ = 0;
        activeRangeSpinBox_ = nullptr;
        isSeeking_ = false;
        if (playPauseButton_) playPauseButton_->setText("Play");
        if (timelineSlider_) { timelineSlider_->setEnabled(false); timelineSlider_->setValue(0); timelineSlider_->setTimelineDuration(0.0); }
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
        updateDownstreamHandoffStatusFromPlayback();
#endif
    }

    void stopDirect()
    {
#ifdef _WIN32
        if (capturePipeline_ && pipelineSourceActive_ &&
            activeSourceType_ == captureipc::WorkerSourceType::DirectWindow)
        {
            pauseSourcePlayback();
            pipelineRequestEpoch_ = capturePipeline_->stop();
        }
#else
        if (frameTimer_ && !webcamSourceActive() && !recordedIsOpen())
            frameTimer_->stop();
        const bool selected = directOption_ && directOption_->isChecked();
        if (directWindowCombo_) directWindowCombo_->setEnabled(selected && !anySourceActive());
        if (refreshWindowsButton_) refreshWindowsButton_->setEnabled(selected && !anySourceActive());
        updateStopButtonState();
        if (!webcamSourceActive() && !recordedIsOpen())
        {
            latestSourceFrame_.reset();
            latestSourceConnected_ = false;
            updateDownstreamHandoffButtonState();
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
        updateDownstreamHandoffStatusFromPlayback();
#endif
    }
};

namespace input_source_ui
{

MainWindowHandle createMainWindow(
    std::function<void()> onOpenAlgorithmManager,
    std::function<void(bool)> onDownstreamHandoffChanged,
    inputsource::S01ToS02ContractPublisher::EventHandler publishEvent)
{
    auto* window = new MainWindow(
        std::move(onOpenAlgorithmManager),
        std::move(onDownstreamHandoffChanged),
        std::move(publishEvent));
    QPointer<MainWindow> windowGuard(window);

    MainWindowHandle handle;
    handle.window = window;
    handle.resetDownstreamHandoff = [windowGuard]()
    {
        if (windowGuard)
            windowGuard->resetDownstreamHandoffFromApplication();
    };
    return handle;
}

} // namespace input_source_ui

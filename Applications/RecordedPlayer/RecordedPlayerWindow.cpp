#include "RecordedPlayerWindow.h"

#include "RecordedFrameSource.h"

#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPainter>
#include <QPolygon>
#include <QPushButton>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
class TimeRangeSlider final : public QSlider
{
public:
    explicit TimeRangeSlider(QWidget *parent = nullptr)
        : QSlider(Qt::Horizontal, parent)
    {
        setMinimumHeight(24);
    }

    void setRangeMarkers(double startFraction, double endFraction,
                         int activeMarker)
    {
        startFraction_ = std::clamp(startFraction, 0.0, 1.0);
        endFraction_ = std::clamp(endFraction, 0.0, 1.0);
        activeMarker_ = activeMarker;
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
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

        const auto drawMarker = [&](double fraction, const QColor &color,
                                    bool active)
        {
            const int x = groove.left() + static_cast<int>(
                std::lround(fraction * (groove.width() - 1)));
            const int tipY = groove.center().y() + 1;
            QPolygon triangle;
            triangle << QPoint(x, tipY)
                     << QPoint(x - 6, tipY - 9)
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
    int activeMarker_ = 0; // 0 = none, 1 = start, 2 = end
};
} // namespace

RecordedPlayerWindow::RecordedPlayerWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle("Recorded Video Player");
    resize(1000, 740);

    auto *centralWidget = new QWidget(this);
    auto *mainLayout = new QVBoxLayout(centralWidget);
    auto *buttonLayout = new QHBoxLayout();
    auto *rangeLayout = new QFormLayout();

    openButton_ = new QPushButton("Open Video...", centralWidget);
    playButton_ = new QPushButton("Play", centralWidget);
    playButton_->setEnabled(false);

    buttonLayout->addWidget(openButton_);
    buttonLayout->addWidget(playButton_);
    buttonLayout->addStretch();

    startTimeSpinBox_ = new QDoubleSpinBox(centralWidget);
    startTimeSpinBox_->setDecimals(3);
    startTimeSpinBox_->setRange(0.0, 0.0);
    startTimeSpinBox_->setSuffix(" s");
    startTimeSpinBox_->setEnabled(false);
    startTimeSpinBox_->setToolTip(
        "Start time in seconds. Select this field, then drag the timeline slider "
        "to choose the start time.");

    endTimeSpinBox_ = new QDoubleSpinBox(centralWidget);
    endTimeSpinBox_->setDecimals(3);
    endTimeSpinBox_->setRange(0.0, 0.0);
    endTimeSpinBox_->setSuffix(" s");
    endTimeSpinBox_->setEnabled(false);
    endTimeSpinBox_->setToolTip(
        "End time in seconds (exclusive). Select this field, then drag the "
        "timeline slider to choose the end time.");

    applyRangeButton_ = new QPushButton("Apply Range", centralWidget);
    applyRangeButton_->setEnabled(false);

    rangeLayout->addRow("Start time:", startTimeSpinBox_);
    rangeLayout->addRow("End time:", endTimeSpinBox_);
    rangeLayout->addRow(applyRangeButton_);

    videoLabel_ = new QLabel("Open a video file to begin.", centralWidget);
    videoLabel_->setAlignment(Qt::AlignCenter);
    videoLabel_->setMinimumSize(640, 360);
    videoLabel_->setStyleSheet(
        "QLabel { background-color: #202020; color: white; }");
    videoLabel_->setScaledContents(false);

    positionSlider_ = new TimeRangeSlider(centralWidget);
    positionSlider_->setRange(0, 1000);
    positionSlider_->setEnabled(false);
    positionSlider_->setToolTip(
        "Drag to seek within the applied range. To edit a range endpoint, "
        "select the Start time or End time field first.");

    infoLabel_ = new QLabel("No video loaded.", centralWidget);
    statusLabel_ = new QLabel("Ready.", centralWidget);

    mainLayout->addLayout(buttonLayout);
    mainLayout->addLayout(rangeLayout);
    mainLayout->addWidget(videoLabel_, 1);
    mainLayout->addWidget(positionSlider_);
    mainLayout->addWidget(infoLabel_);
    mainLayout->addWidget(statusLabel_);

    setCentralWidget(centralWidget);

    playbackTimer_ = new QTimer(this);
    playbackTimer_->setTimerType(Qt::PreciseTimer);

    // Focusing either time field arms the timeline slider to select that endpoint.
    startTimeSpinBox_->installEventFilter(this);
    endTimeSpinBox_->installEventFilter(this);

    connect(startTimeSpinBox_, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, [this](double) { updateTimelineMarkers(); });
    connect(endTimeSpinBox_, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, [this](double) { updateTimelineMarkers(); });

    connect(openButton_, &QPushButton::clicked,
            this, &RecordedPlayerWindow::openVideo);
    connect(playButton_, &QPushButton::clicked,
            this, &RecordedPlayerWindow::togglePlayback);
    connect(applyRangeButton_, &QPushButton::clicked,
            this, &RecordedPlayerWindow::applyRange);
    connect(playbackTimer_, &QTimer::timeout,
            this, &RecordedPlayerWindow::updateFrame);

    connect(positionSlider_, &QSlider::sliderPressed,
            this, [this]() { isSeeking_ = true; });

    connect(positionSlider_, &QSlider::sliderReleased,
            this, [this]() {
                isSeeking_ = false;

                if (activeRangeSpinBox_ && source_ && source_->isOpened())
                {
                    const double durationMs =
                        source_->durationSeconds() * 1000.0;
                    const double selectedMs =
                        durationMs * positionSlider_->value() /
                        positionSlider_->maximum();

                    activeRangeSpinBox_->setValue(selectedMs / 1000.0);
                    const QString endpoint =
                        activeRangeSpinBox_ == startTimeSpinBox_
                            ? "Start time"
                            : "End time";

                    activeRangeSpinBox_ = nullptr;
                    updateTimelineMarkers();
                    setSliderToCurrentPosition();

                    statusLabel_->setText(
                        QString("%1 set to %2 s. Press Apply Range to confirm.")
                            .arg(endpoint)
                            .arg(selectedMs / 1000.0, 0, 'f', 3));
                    return;
                }

                seekVideo(positionSlider_->value());
            });

    connect(positionSlider_, &QSlider::sliderMoved,
            this, [this](int position) {
                if (activeRangeSpinBox_ && source_ && source_->isOpened())
                {
                    const double durationMs =
                        source_->durationSeconds() * 1000.0;
                    const double selectedMs =
                        durationMs * position / positionSlider_->maximum();

                    activeRangeSpinBox_->setValue(selectedMs / 1000.0);

                    const QString endpoint =
                        activeRangeSpinBox_ == startTimeSpinBox_
                            ? "Start time"
                            : "End time";
                    statusLabel_->setText(
                        QString("Choosing %1: %2 s")
                            .arg(endpoint)
                            .arg(selectedMs / 1000.0, 0, 'f', 3));
                    return;
                }

                statusLabel_->setText(
                    QString("Selected position: %1%")
                        .arg(position * 100.0 / positionSlider_->maximum(),
                             0, 'f', 1));
            });
}

bool RecordedPlayerWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::FocusIn &&
        (watched == startTimeSpinBox_ || watched == endTimeSpinBox_) &&
        source_ && source_->isOpened())
    {
        playbackTimer_->stop();
        playButton_->setText("Play");

        activeRangeSpinBox_ = qobject_cast<QDoubleSpinBox *>(watched);

        const double durationMs = source_->durationSeconds() * 1000.0;
        const double selectedMs = activeRangeSpinBox_->value() * 1000.0;
        const int sliderPosition = durationMs > 0.0
            ? std::clamp(
                  static_cast<int>(std::lround(
                      selectedMs / durationMs * positionSlider_->maximum())),
                  0, positionSlider_->maximum())
            : 0;

        // In endpoint-selection mode the slider represents the whole video.
        positionSlider_->setValue(sliderPosition);

        const QString endpoint =
            activeRangeSpinBox_ == startTimeSpinBox_
                ? "Start time"
                : "End time";
        updateTimelineMarkers();
        statusLabel_->setText(
            QString("Timeline selection: drag the slider to set %1.")
                .arg(endpoint));
    }

    return QMainWindow::eventFilter(watched, event);
}

RecordedPlayerWindow::~RecordedPlayerWindow()
{
    if (playbackTimer_)
        playbackTimer_->stop();

    if (source_)
    {
        source_->close();
        delete source_;
        source_ = nullptr;
    }
}

void RecordedPlayerWindow::openVideo()
{
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        "Open Video",
        QDir::homePath(),
        "Video files (*.mp4 *.avi *.mov *.mkv *.m4v *.wmv);;All files (*)");

    if (filePath.isEmpty())
        return;

    playbackTimer_->stop();
    activeRangeSpinBox_ = nullptr;

    if (source_)
    {
        source_->close();
        delete source_;
        source_ = nullptr;
    }

    const QByteArray utf8Path = filePath.toUtf8();
    auto *newSource = new recorded::RecordedFrameSource(
        std::string(utf8Path.constData(),
                    static_cast<std::size_t>(utf8Path.size())));

    if (!newSource->open())
    {
        delete newSource;
        QMessageBox::warning(
            this,
            "Unable to Open Video",
            "The selected file could not be opened.\n\n"
            "The file may be unsupported, damaged, or missing a compatible codec.");
        statusLabel_->setText("Failed to open video.");
        return;
    }

    source_ = newSource;
    updateVideoInfo();

    const double duration = source_->durationSeconds();
    startTimeSpinBox_->setRange(0.0, duration);
    endTimeSpinBox_->setRange(0.0, duration);
    startTimeSpinBox_->setValue(0.0);
    endTimeSpinBox_->setValue(duration);
    updateTimelineMarkers();
    startTimeSpinBox_->setEnabled(duration > 0.0);
    endTimeSpinBox_->setEnabled(duration > 0.0);
    applyRangeButton_->setEnabled(duration > 0.0);

    positionSlider_->setValue(0);
    positionSlider_->setEnabled(duration > 0.0);
    playButton_->setEnabled(true);
    playButton_->setText("Play");

    // Default selected segment is the entire video.
    source_->setRangeMilliseconds(0.0, duration * 1000.0);
    source_->seekMilliseconds(0.0);
    updateFrame();
    statusLabel_->setText("Video loaded. Select a range, then press Apply Range.");
}

void RecordedPlayerWindow::togglePlayback()
{
    if (!source_ || !source_->isOpened())
        return;

    activeRangeSpinBox_ = nullptr;
    setSliderToCurrentPosition();

    if (playbackTimer_->isActive())
    {
        playbackTimer_->stop();
        playButton_->setText("Play");
        statusLabel_->setText("Paused.");
        return;
    }

    const double rangeStart = source_->rangeStartMilliseconds();
    const double rangeEnd = source_->rangeEndMilliseconds();
    const double position = source_->positionMilliseconds();

    if (position < rangeStart || position >= rangeEnd)
    {
        source_->seekMilliseconds(rangeStart);
        updateFrame();
    }

    double fps = source_->fps();
    if (!std::isfinite(fps) || fps < 1.0 || fps > 240.0)
        fps = 30.0;

    const int intervalMs = std::clamp(
        static_cast<int>(std::lround(1000.0 / fps)), 1, 1000);

    playbackTimer_->start(intervalMs);
    playButton_->setText("Pause");
    statusLabel_->setText("Playing selected range.");
}

void RecordedPlayerWindow::updateFrame()
{
    if (!source_ || !source_->isOpened())
        return;

    framecore::RawFrame frame;
    if (!source_->read(frame) || frame.image.empty())
    {
        playbackTimer_->stop();
        playButton_->setText("Play");
        statusLabel_->setText("End of selected range.");
        return;
    }

    cv::Mat displayImage;
    if (frame.image.channels() == 3)
        cv::cvtColor(frame.image, displayImage, cv::COLOR_BGR2RGB);
    else if (frame.image.channels() == 4)
        cv::cvtColor(frame.image, displayImage, cv::COLOR_BGRA2RGBA);
    else if (frame.image.channels() == 1)
        cv::cvtColor(frame.image, displayImage, cv::COLOR_GRAY2RGB);
    else
    {
        statusLabel_->setText("Unsupported video frame format.");
        playbackTimer_->stop();
        return;
    }

    QImage image;
    if (displayImage.channels() == 4)
    {
        image = QImage(displayImage.data, displayImage.cols, displayImage.rows,
                       static_cast<qsizetype>(displayImage.step),
                       QImage::Format_RGBA8888).copy();
    }
    else
    {
        image = QImage(displayImage.data, displayImage.cols, displayImage.rows,
                       static_cast<qsizetype>(displayImage.step),
                       QImage::Format_RGB888).copy();
    }

    videoLabel_->setPixmap(
        QPixmap::fromImage(image).scaled(
            videoLabel_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));

    if (!isSeeking_ && !activeRangeSpinBox_)
        setSliderToCurrentPosition();

    const double rangeStart = source_->rangeStartMilliseconds();
    const double rangeEnd = source_->rangeEndMilliseconds();
    const double position = source_->positionMilliseconds();

    statusLabel_->setText(
        QString("Position: %1 s | Applied range: %2–%3 s")
            .arg(position / 1000.0, 0, 'f', 3)
            .arg(rangeStart / 1000.0, 0, 'f', 3)
            .arg(rangeEnd / 1000.0, 0, 'f', 3));
}

void RecordedPlayerWindow::seekVideo(int position)
{
    if (!source_ || !source_->isOpened())
        return;

    const double durationMs = source_->durationSeconds() * 1000.0;
    const double rangeStart = source_->rangeStartMilliseconds();
    const double rangeEnd = source_->rangeEndMilliseconds();
    const double targetMs = std::clamp(
        durationMs * position / positionSlider_->maximum(),
        rangeStart, rangeEnd);

    if (!source_->seekMilliseconds(targetMs))
    {
        statusLabel_->setText("Unable to seek to the selected position.");
        return;
    }

    updateFrame();
}

void RecordedPlayerWindow::setSliderToCurrentPosition()
{
    if (!source_ || !source_->isOpened())
        return;

    const double durationMs = source_->durationSeconds() * 1000.0;
    if (durationMs <= 0.0)
    {
        positionSlider_->setValue(0);
        return;
    }

    const double position = source_->positionMilliseconds();
    const int sliderPosition = std::clamp(
        static_cast<int>(std::lround(
            position / durationMs * positionSlider_->maximum())),
        0, positionSlider_->maximum());

    positionSlider_->setValue(sliderPosition);
}

void RecordedPlayerWindow::updateTimelineMarkers()
{
    if (!source_ || !source_->isOpened())
        return;

    auto *timeline = static_cast<TimeRangeSlider *>(positionSlider_);
    const double durationMs = source_->durationSeconds() * 1000.0;
    if (durationMs <= 0.0)
        return;

    const double startMs = startTimeSpinBox_->value() * 1000.0;
    const double endMs = endTimeSpinBox_->value() * 1000.0;
    const int activeMarker = activeRangeSpinBox_ == startTimeSpinBox_ ? 1
                           : activeRangeSpinBox_ == endTimeSpinBox_ ? 2
                                                                    : 0;

    timeline->setRangeMarkers(startMs / durationMs, endMs / durationMs,
                              activeMarker);
}

void RecordedPlayerWindow::applyRange()
{
    if (!source_ || !source_->isOpened())
        return;

    const double startMs = startTimeSpinBox_->value() * 1000.0;
    const double endMs = endTimeSpinBox_->value() * 1000.0;

    if (endMs <= startMs)
    {
        QMessageBox::warning(
            this, "Invalid Range",
            "End time must be greater than start time.");
        return;
    }

    playbackTimer_->stop();
    playButton_->setText("Play");
    activeRangeSpinBox_ = nullptr;
    updateTimelineMarkers();

    if (!source_->setRangeMilliseconds(startMs, endMs))
    {
        QMessageBox::warning(
            this, "Invalid Range",
            "The selected range is invalid or outside the video duration.");
        return;
    }

    positionSlider_->setValue(0);
    if (!source_->seekMilliseconds(startMs))
    {
        statusLabel_->setText("Could not seek to the selected start time.");
        return;
    }

    updateFrame();
    statusLabel_->setText(
        QString("Range applied: %1–%2 s. Only frames in this range will be read.")
            .arg(startMs / 1000.0, 0, 'f', 3)
            .arg(endMs / 1000.0, 0, 'f', 3));
}

void RecordedPlayerWindow::updateVideoInfo()
{
    if (!source_)
    {
        infoLabel_->setText("No video loaded.");
        return;
    }

    infoLabel_->setText(
        QString("%1 × %2 | FPS: %3 | Duration: %4 s\nFile: %5")
            .arg(source_->width())
            .arg(source_->height())
            .arg(source_->fps(), 0, 'f', 2)
            .arg(source_->durationSeconds(), 0, 'f', 2)
            .arg(QString::fromUtf8(source_->filePath().c_str())));
}

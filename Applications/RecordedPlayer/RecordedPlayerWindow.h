#pragma once

#include <QMainWindow>
#include <QString>

class QLabel;
class QPushButton;
class QSlider;
class QTimer;
class QDoubleSpinBox;
class QEvent;
class QObject;

namespace recorded
{
class RecordedFrameSource;
}

class RecordedPlayerWindow final : public QMainWindow
{
    Q_OBJECT

public:
    explicit RecordedPlayerWindow(QWidget *parent = nullptr);
    ~RecordedPlayerWindow() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void openVideo();
    void togglePlayback();
    void updateFrame();
    void seekVideo(int position);
    void applyRange();
    void updateVideoInfo();
    void setSliderToCurrentPosition();
    void updateTimelineMarkers();

    recorded::RecordedFrameSource *source_ = nullptr;

    QLabel *videoLabel_ = nullptr;
    QLabel *infoLabel_ = nullptr;
    QLabel *statusLabel_ = nullptr;

    QPushButton *openButton_ = nullptr;
    QPushButton *playButton_ = nullptr;
    QPushButton *applyRangeButton_ = nullptr;
    QDoubleSpinBox *startTimeSpinBox_ = nullptr;
    QDoubleSpinBox *endTimeSpinBox_ = nullptr;
    QSlider *positionSlider_ = nullptr;

    QTimer *playbackTimer_ = nullptr;

    // Non-null while the timeline slider is being used to choose a range endpoint.
    QDoubleSpinBox *activeRangeSpinBox_ = nullptr;
    bool isSeeking_ = false;
};

#include <QApplication>
#include <QComboBox>
#include <QImage>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QWidget>
#include <QPixmap>
#include <QCloseEvent>

#include "WebcamCapture.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <memory>
#include <vector>

class WebcamSelectorWindow final : public QMainWindow
{
public:
    explicit WebcamSelectorWindow(QWidget* parent = nullptr)
        : QMainWindow(parent)
    {
        setWindowTitle("Webcam Selector");
        resize(1000, 650);

        auto* central = new QWidget(this);
        auto* mainLayout = new QVBoxLayout(central);
        auto* controlsLayout = new QHBoxLayout();

        cameraList_ = new QComboBox(central);

        refreshButton_ = new QPushButton("Refresh Cameras", central);
        openButton_ = new QPushButton("Open Selected", central);
        stopButton_ = new QPushButton("Stop Preview", central);

        controlsLayout->addWidget(new QLabel("Available cameras:", central));
        controlsLayout->addWidget(cameraList_, 1);
        controlsLayout->addWidget(refreshButton_);
        controlsLayout->addWidget(openButton_);
        controlsLayout->addWidget(stopButton_);

        previewLabel_ = new QLabel("Select a camera and click Open Selected", central);
        previewLabel_->setAlignment(Qt::AlignCenter);
        previewLabel_->setMinimumSize(640, 400);
        previewLabel_->setStyleSheet(
            "QLabel { background-color: #202020; color: white; "
            "border: 1px solid #555; }");

        mainLayout->addLayout(controlsLayout);
        mainLayout->addWidget(previewLabel_, 1);

        setCentralWidget(central);

        previewTimer_ = new QTimer(this);
        previewTimer_->setInterval(33);

        connect(refreshButton_, &QPushButton::clicked,
                this, [this]() { refreshCameras(); });

        connect(openButton_, &QPushButton::clicked,
                this, [this]() { openSelectedCamera(); });

        connect(stopButton_, &QPushButton::clicked,
                this, [this]() { stopPreview(); });

        connect(previewTimer_, &QTimer::timeout,
                this, [this]() { updatePreview(); });

        refreshCameras();
    }

    ~WebcamSelectorWindow() override
    {
        previewTimer_->stop();

        if (capture_) {
            capture_->release();
        }
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QMainWindow::resizeEvent(event);
        displayLastFrame();
    }

private:
    QComboBox* cameraList_ = nullptr;
    QPushButton* refreshButton_ = nullptr;
    QPushButton* openButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;
    QLabel* previewLabel_ = nullptr;
    QTimer* previewTimer_ = nullptr;

    std::vector<WebcamCapture::CameraInfo> cameras_;
    // Missed-scan counters are aligned with cameras_.
    std::vector<int> missedScans_;
    std::unique_ptr<WebcamCapture> capture_;
    QImage lastFrame_;

    void refreshCameras()
    {
        const int previouslySelectedCamera =
            cameraList_->currentIndex() >= 0 &&
            cameraList_->currentIndex() < static_cast<int>(cameras_.size())
                ? cameras_[cameraList_->currentIndex()].index
                : -1;

        stopPreview();
        previewLabel_->setText("Searching for cameras...");
        statusBar()->showMessage("Discovering available cameras...");

        QApplication::setOverrideCursor(Qt::WaitCursor);
        const auto discovered = WebcamCapture::discover();
        QApplication::restoreOverrideCursor();

        const auto previousCameras = cameras_;
        const auto previousMisses = missedScans_;

        cameras_.clear();
        missedScans_.clear();

        // Keep existing cameras on the first missed scan. Remove them only
        // after two consecutive scans fail to discover their camera index.
        for (std::size_t i = 0; i < previousCameras.size(); ++i) {
            const auto& previous = previousCameras[i];

            const auto found = std::find_if(
                discovered.begin(),
                discovered.end(),
                [&previous](const WebcamCapture::CameraInfo& camera) {
                    return camera.index == previous.index;
                });

            if (found != discovered.end()) {
                cameras_.push_back(*found);
                missedScans_.push_back(0);
                continue;
            }

            const int oldMisses =
                i < previousMisses.size() ? previousMisses[i] : 0;
            const int newMisses = oldMisses + 1;

            if (newMisses < 2) {
                cameras_.push_back(previous);
                missedScans_.push_back(newMisses);
            }
        }

        // Add cameras that were not in the previous list.
        for (const auto& camera : discovered) {
            const auto existed = std::find_if(
                previousCameras.begin(),
                previousCameras.end(),
                [&camera](const WebcamCapture::CameraInfo& previous) {
                    return previous.index == camera.index;
                });

            if (existed == previousCameras.end()) {
                cameras_.push_back(camera);
                missedScans_.push_back(0);
            }
        }

        cameraList_->clear();

        for (const auto& camera : cameras_) {
            const QString label = QString(
                "Camera %1 | %2 | %3 x %4")
                .arg(camera.index)
                .arg(QString::fromStdString(camera.backendName))
                .arg(camera.width)
                .arg(camera.height);

            cameraList_->addItem(label);
        }

        int selectedRow = -1;
        for (std::size_t i = 0; i < cameras_.size(); ++i) {
            if (cameras_[i].index == previouslySelectedCamera) {
                selectedRow = static_cast<int>(i);
                break;
            }
        }

        if (selectedRow < 0 && !cameras_.empty()) {
            selectedRow = 0;
        }

        cameraList_->setCurrentIndex(selectedRow);
        openButton_->setEnabled(!cameras_.empty());

        if (cameras_.empty()) {
            previewLabel_->setText("No cameras found.");
            statusBar()->showMessage("No cameras detected.");
        } else {
            const auto pendingRemoval = std::count_if(
                missedScans_.begin(),
                missedScans_.end(),
                [](int misses) { return misses > 0; });

            QString message = QString("Available cameras: %1")
                .arg(cameras_.size());

            if (pendingRemoval > 0) {
                message += QString(
                    " | %1 camera(s) missed one scan; will be removed "
                    "if absent in the next scan.")
                    .arg(pendingRemoval);
            }

            statusBar()->showMessage(message);
        }
    }

    void openSelectedCamera()
    {
        const int selectedIndex = cameraList_->currentIndex();

        if (selectedIndex < 0 ||
            selectedIndex >= static_cast<int>(cameras_.size())) {
            QMessageBox::information(
                this, "Webcam Selector", "Please select a camera first.");
            return;
        }

        stopPreview();

        capture_ = std::make_unique<WebcamCapture>();

        if (!capture_->open(cameras_[selectedIndex])) {
            capture_.reset();

            QMessageBox::warning(
                this,
                "Camera Error",
                "Could not open the selected camera.\n"
                "Close other applications using the camera and try again.");

            statusBar()->showMessage("Failed to open the selected camera.");
            return;
        }

        lastFrame_ = QImage();

        statusBar()->showMessage(
            QString("Camera %1 opened. %2 x %3")
                .arg(capture_->getCameraIndex())
                .arg(capture_->getWidth())
                .arg(capture_->getHeight()));

        previewTimer_->start();
    }

    void updatePreview()
    {
        if (!capture_ || !capture_->isOpened()) {
            previewTimer_->stop();
            return;
        }

        cv::Mat frame;

        if (!capture_->read(frame) || frame.empty()) {
            statusBar()->showMessage("Waiting for a camera frame...");
            return;
        }

        cv::Mat rgbFrame;
        cv::cvtColor(frame, rgbFrame, cv::COLOR_BGR2RGB);

        lastFrame_ = QImage(
            rgbFrame.data,
            rgbFrame.cols,
            rgbFrame.rows,
            static_cast<qsizetype>(rgbFrame.step),
            QImage::Format_RGB888).copy();

        displayLastFrame();
    }

    void displayLastFrame()
    {
        if (lastFrame_.isNull()) {
            return;
        }

        previewLabel_->setPixmap(
            QPixmap::fromImage(lastFrame_).scaled(
                previewLabel_->size(),
                Qt::KeepAspectRatio,
                Qt::SmoothTransformation));
    }

    void stopPreview()
    {
        previewTimer_->stop();

        if (capture_) {
            capture_->release();
            capture_.reset();
        }

        lastFrame_ = QImage();
        previewLabel_->clear();
        previewLabel_->setText("Select a camera and click Open Selected");

        if (cameraList_->count() > 0) {
            statusBar()->showMessage("Preview stopped.");
        }
    }
};

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    WebcamSelectorWindow window;
    window.show();

    return app.exec();
}

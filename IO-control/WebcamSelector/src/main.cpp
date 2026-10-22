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
#include <QResizeEvent>

#include "WebcamCapture.h"

#include <opencv2/imgproc.hpp>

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
        if (capture_)
            capture_->release();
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
    std::unique_ptr<WebcamCapture> capture_;
    QImage lastFrame_;

    static bool sameDevice(
        const WebcamCapture::CameraInfo& left,
        const WebcamCapture::CameraInfo& right)
    {
        // Prefer provider-issued identity. The numeric index is only a
        // fallback for platforms whose backend has no stable device ID.
        if (!left.symbolicLink.empty() || !right.symbolicLink.empty())
            return !left.symbolicLink.empty() &&
                   left.symbolicLink == right.symbolicLink;
        return left.index == right.index && left.backend == right.backend;
    }

    void refreshCameras()
    {
        int previousRow = cameraList_->currentIndex();
        bool hadPreviousSelection =
            previousRow >= 0 && previousRow < static_cast<int>(cameras_.size());
        WebcamCapture::CameraInfo previousSelection;
        if (hadPreviousSelection)
            previousSelection = cameras_[static_cast<std::size_t>(previousRow)];

        stopPreview();
        previewLabel_->setText("Searching for cameras...");
        statusBar()->showMessage("Discovering available cameras...");

        QApplication::setOverrideCursor(Qt::WaitCursor);
        const auto discovered = WebcamCapture::discover();
        QApplication::restoreOverrideCursor();

        // The provider's current enumeration is authoritative. Do not retain
        // entries that disappeared from it; doing so can leave disconnected
        // devices visible indefinitely when OpenCV reports stale indices.
        cameras_ = discovered;

        cameraList_->clear();
        for (const auto& camera : cameras_)
        {
            QString label;
            const QString name = QString::fromStdString(camera.displayName);
            if (!name.isEmpty())
                label = name;
            else
                label = QString("Camera %1").arg(camera.index);

            label += QString(" | %1").arg(
                QString::fromStdString(camera.backendName));

            if (camera.width > 0 && camera.height > 0)
                label += QString(" | %1 x %2").arg(camera.width).arg(camera.height);
            else
                label += " | resolution available after opening";

            cameraList_->addItem(label);
        }

        int selectedRow = -1;
        if (hadPreviousSelection)
        {
            for (std::size_t i = 0; i < cameras_.size(); ++i)
            {
                if (sameDevice(cameras_[i], previousSelection))
                {
                    selectedRow = static_cast<int>(i);
                    break;
                }
            }
        }

        if (selectedRow < 0 && !cameras_.empty())
            selectedRow = 0;

        cameraList_->setCurrentIndex(selectedRow);
        openButton_->setEnabled(!cameras_.empty());

        if (cameras_.empty())
        {
            previewLabel_->setText("No cameras found.");
            statusBar()->showMessage("No cameras detected.");
        }
        else
        {
            statusBar()->showMessage(
                QString("Available cameras: %1").arg(cameras_.size()));
        }
    }

    void openSelectedCamera()
    {
        const int selectedIndex = cameraList_->currentIndex();
        if (selectedIndex < 0 ||
            selectedIndex >= static_cast<int>(cameras_.size()))
        {
            QMessageBox::information(
                this, "Webcam Selector", "Please select a camera first.");
            return;
        }

        stopPreview();
        capture_ = std::make_unique<WebcamCapture>();

        if (!capture_->open(cameras_[static_cast<std::size_t>(selectedIndex)]))
        {
            capture_.reset();
            statusBar()->showMessage(
                "Could not open the selected camera. Refresh the list and try again.");
            QMessageBox::warning(
                this,
                "Camera Error",
                "Could not open the selected camera.\n"
                "The device may have been disconnected or is being used by another application.\n"
                "Refresh the camera list and try again.");
            return;
        }

        lastFrame_ = QImage();
        statusBar()->showMessage(
            QString("Camera opened. %1 x %2")
                .arg(capture_->getWidth())
                .arg(capture_->getHeight()));
        previewTimer_->start();
    }

    void updatePreview()
    {
        if (!capture_ || !capture_->isOpened())
        {
            previewTimer_->stop();
            return;
        }

        cv::Mat frame;
        if (!capture_->read(frame) || frame.empty())
        {
            statusBar()->showMessage(
                "No frame received. The camera may have been disconnected.");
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
        if (lastFrame_.isNull())
            return;

        previewLabel_->setPixmap(
            QPixmap::fromImage(lastFrame_).scaled(
                previewLabel_->size(),
                Qt::KeepAspectRatio,
                Qt::SmoothTransformation));
    }

    void stopPreview()
    {
        previewTimer_->stop();
        if (capture_)
        {
            capture_->release();
            capture_.reset();
        }

        lastFrame_ = QImage();
        previewLabel_->clear();
        previewLabel_->setText("Select a camera and click Open Selected");

        if (cameraList_->count() > 0)
            statusBar()->showMessage("Preview stopped.");
    }
};

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    WebcamSelectorWindow window;
    window.show();
    return app.exec();
}

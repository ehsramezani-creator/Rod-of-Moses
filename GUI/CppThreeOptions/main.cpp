#include <QApplication>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QRadioButton>
#include <QPushButton>
#include <QMessageBox>
#include <QButtonGroup>
#include <QComboBox>
#include <QTimer>
#include <QImage>
#include <QPixmap>
#include <QCloseEvent>
#include <QGroupBox>
#include <QSizePolicy>

#include "WebcamFrameSource.h"
#include "FrameManager.h"

#include <opencv2/core.hpp>

#include <cstdint>
#include <exception>
#include <memory>
#include <vector>

class MainWindow final : public QWidget
{
public:
    explicit MainWindow(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setWindowTitle("CppThreeOptions");
        resize(1000, 720);
        setMinimumSize(700, 500);

        auto* mainLayout = new QVBoxLayout(this);

        auto* title = new QLabel("Select Input Source");
        title->setStyleSheet(
            "font-size: 18px; font-weight: bold;"
        );
        mainLayout->addWidget(title);

        auto* sourceGroupBox = new QGroupBox("Input Source");
        auto* sourceLayout = new QHBoxLayout(sourceGroupBox);

        sourceGroup_ = new QButtonGroup(this);

        directOption_ = new QRadioButton("Direct");
        tightVncOption_ = new QRadioButton("TightVNC");
        webcamOption_ = new QRadioButton("WEBCam");

        sourceGroup_->addButton(directOption_, 1);
        sourceGroup_->addButton(tightVncOption_, 2);
        sourceGroup_->addButton(webcamOption_, 3);

        sourceLayout->addWidget(directOption_);
        sourceLayout->addWidget(tightVncOption_);
        sourceLayout->addWidget(webcamOption_);

        mainLayout->addWidget(sourceGroupBox);

        auto* cameraLayout = new QHBoxLayout();

        cameraLayout->addWidget(
            new QLabel("Camera:")
        );

        cameraCombo_ = new QComboBox();
        cameraCombo_->setMinimumWidth(300);
        cameraLayout->addWidget(cameraCombo_, 1);

        refreshButton_ = new QPushButton("Refresh Cameras");
        cameraLayout->addWidget(refreshButton_);

        mainLayout->addLayout(cameraLayout);

        previewLabel_ = new QLabel(
            "Select WEBCam and click Confirm to start."
        );

        previewLabel_->setAlignment(Qt::AlignCenter);
        previewLabel_->setMinimumSize(480, 300);
        previewLabel_->setSizePolicy(
            QSizePolicy::Expanding,
            QSizePolicy::Expanding
        );

        previewLabel_->setStyleSheet(
            "QLabel {"
            "  background-color: #202020;"
            "  color: white;"
            "  border: 1px solid #606060;"
            "}"
        );

        mainLayout->addWidget(previewLabel_, 1);

        statusLabel_ = new QLabel("Ready");
        mainLayout->addWidget(statusLabel_);

        auto* buttonLayout = new QHBoxLayout();

        confirmButton_ = new QPushButton("Confirm");
        stopButton_ = new QPushButton("Stop Camera");
        stopButton_->setEnabled(false);

        buttonLayout->addWidget(confirmButton_);
        buttonLayout->addWidget(stopButton_);
        buttonLayout->addStretch();

        mainLayout->addLayout(buttonLayout);

        frameTimer_ = new QTimer(this);
        frameTimer_->setInterval(30);

        connect(
            refreshButton_,
            &QPushButton::clicked,
            this,
            [this]()
            {
                discoverCameras();
            }
        );

        connect(
            webcamOption_,
            &QRadioButton::toggled,
            this,
            [this](bool checked)
            {
                cameraCombo_->setEnabled(checked);
                refreshButton_->setEnabled(checked);

                if (!checked)
                    stopCamera();
            }
        );

        connect(
            confirmButton_,
            &QPushButton::clicked,
            this,
            [this]()
            {
                confirmSelection();
            }
        );

        connect(
            stopButton_,
            &QPushButton::clicked,
            this,
            [this]()
            {
                stopCamera();
            }
        );

        connect(
            frameTimer_,
            &QTimer::timeout,
            this,
            [this]()
            {
                updatePreview();
            }
        );

        cameraCombo_->setEnabled(false);
        refreshButton_->setEnabled(false);

        discoverCameras();
    }

    ~MainWindow() override
    {
        stopCamera();
    }

protected:
    void closeEvent(QCloseEvent* event) override
    {
        stopCamera();
        event->accept();
    }

private:
    QButtonGroup* sourceGroup_ = nullptr;

    QRadioButton* directOption_ = nullptr;
    QRadioButton* tightVncOption_ = nullptr;
    QRadioButton* webcamOption_ = nullptr;

    QComboBox* cameraCombo_ = nullptr;
    QPushButton* refreshButton_ = nullptr;
    QPushButton* confirmButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;

    QLabel* previewLabel_ = nullptr;
    QLabel* statusLabel_ = nullptr;

    QTimer* frameTimer_ = nullptr;

    std::vector<WebcamCapture::CameraInfo> cameras_;

    std::unique_ptr<framecore::WebcamFrameSource> webcamSource_;

    framecore::FrameManager frameManager_;

    std::uint64_t frameSequence_ = 0;

    void discoverCameras()
    {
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

            QMessageBox::critical(
                this,
                "Camera Error",
                QString("Could not discover cameras:\n%1")
                    .arg(QString::fromLocal8Bit(error.what()))
            );

            return;
        }

        QApplication::restoreOverrideCursor();

        for (const auto& camera : cameras_)
        {
            const QString description =
                QString("Camera %1 — %2 — %3x%4")
                    .arg(camera.index)
                    .arg(QString::fromStdString(camera.backendName))
                    .arg(camera.width)
                    .arg(camera.height);

            cameraCombo_->addItem(
                description,
                camera.index
            );
        }

        if (cameras_.empty())
        {
            statusLabel_->setText("No camera detected.");

            previewLabel_->setText(
                "No webcam detected.\n"
                "Connect a camera and click Refresh Cameras."
            );

            return;
        }

        statusLabel_->setText(
            QString("%1 camera(s) detected.")
                .arg(cameras_.size())
        );
    }

    void confirmSelection()
    {
        if (sourceGroup_->checkedId() == -1)
        {
            QMessageBox::warning(
                this,
                "No Selection",
                "Select an input source."
            );
            return;
        }

        switch (sourceGroup_->checkedId())
        {
        case 1:
            stopCamera();

            QMessageBox::information(
                this,
                "Input Source",
                "Direct selected.\n"
                "Direct capture integration is not started here."
            );
            break;

        case 2:
            stopCamera();

            QMessageBox::information(
                this,
                "Input Source",
                "TightVNC selected.\n"
                "TightVNC integration is not started here."
            );
            break;

        case 3:
            startCamera();
            break;

        default:
            break;
        }
    }

    void startCamera()
    {
        stopCamera();

        const int selectedIndex = cameraCombo_->currentIndex();

        if (selectedIndex < 0 ||
            selectedIndex >= static_cast<int>(cameras_.size()))
        {
            QMessageBox::warning(
                this,
                "No Camera",
                "No camera is available. Refresh the camera list."
            );
            return;
        }

        try
        {
            webcamSource_ =
                std::make_unique<framecore::WebcamFrameSource>(
                    cameras_[static_cast<std::size_t>(selectedIndex)]
                );

            if (!webcamSource_->open())
            {
                webcamSource_.reset();

                statusLabel_->setText("Could not open the camera.");

                QMessageBox::critical(
                    this,
                    "Camera Error",
                    "Could not open the selected webcam."
                );

                return;
            }

            frameSequence_ = 0;

            previewLabel_->setText("Starting video...");
            statusLabel_->setText("WEBCam running.");

            cameraCombo_->setEnabled(false);
            refreshButton_->setEnabled(false);
            confirmButton_->setEnabled(false);
            stopButton_->setEnabled(true);

            frameTimer_->start();
        }
        catch (const std::exception& error)
        {
            stopCamera();

            QMessageBox::critical(
                this,
                "Camera Error",
                QString("Could not start webcam:\n%1")
                    .arg(QString::fromLocal8Bit(error.what()))
            );
        }
    }

    void updatePreview()
    {
        if (!webcamSource_ || !webcamSource_->isOpened())
        {
            stopCamera();
            statusLabel_->setText("Camera is not available.");
            return;
        }

        try
        {
            framecore::RawFrame rawFrame;

            if (!webcamSource_->read(rawFrame))
            {
                statusLabel_->setText(
                    "Waiting for a frame from the camera..."
                );
                return;
            }

            ++frameSequence_;

            const framecore::StandardFrame standardFrame =
                frameManager_.process(
                    rawFrame,
                    webcamSource_->name(),
                    frameSequence_
                );

            if (!standardFrame.isValid())
            {
                statusLabel_->setText("Invalid frame received.");
                return;
            }

            const cv::Mat& image = standardFrame.image;

            // StandardFrame contains 8-bit, three-channel BGR pixels.
            QImage frameImage(
                image.data,
                image.cols,
                image.rows,
                static_cast<qsizetype>(image.step),
                QImage::Format_BGR888
            );

            // Detach from OpenCV-owned memory before the next capture.
            const QImage ownedImage = frameImage.copy();

            previewLabel_->setPixmap(
                QPixmap::fromImage(ownedImage).scaled(
                    previewLabel_->size(),
                    Qt::KeepAspectRatio,
                    Qt::SmoothTransformation
                )
            );

            statusLabel_->setText(
                QString("WEBCam | %1 x %2 | Frame %3")
                    .arg(image.cols)
                    .arg(image.rows)
                    .arg(frameSequence_)
            );
        }
        catch (const std::exception& error)
        {
            frameTimer_->stop();

            statusLabel_->setText("Frame processing failed.");

            QMessageBox::critical(
                this,
                "Video Error",
                QString("Could not process the video frame:\n%1")
                    .arg(QString::fromLocal8Bit(error.what()))
            );

            stopCamera();
        }
    }

    void stopCamera()
    {
        if (frameTimer_)
            frameTimer_->stop();

        if (webcamSource_)
        {
            webcamSource_->close();
            webcamSource_.reset();
        }

        if (cameraCombo_)
        {
            const bool webcamSelected =
                webcamOption_ && webcamOption_->isChecked();

            cameraCombo_->setEnabled(webcamSelected);

            if (refreshButton_)
                refreshButton_->setEnabled(webcamSelected);
        }

        if (confirmButton_)
            confirmButton_->setEnabled(true);

        if (stopButton_)
            stopButton_->setEnabled(false);

        if (previewLabel_)
        {
            previewLabel_->setPixmap(QPixmap());

            if (webcamOption_ && webcamOption_->isChecked())
            {
                previewLabel_->setText(
                    "Camera stopped.\n"
                    "Click Confirm to start the preview."
                );
            }
            else
            {
                previewLabel_->setText(
                    "Select WEBCam and click Confirm to start."
                );
            }
        }

        if (statusLabel_)
            statusLabel_->setText("Ready");
    }
};

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    MainWindow window;
    window.show();

    return app.exec();
}

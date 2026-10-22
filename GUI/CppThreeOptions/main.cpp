#include <QApplication>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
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

#include "WebcamFrameSource.h"
#include "RecordedFrameSource.h"
#include "FrameManager.h"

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

#include <cstdint>
#include <exception>
#include <memory>
#include <vector>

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
        setWindowTitle("CppThreeOptions");
        resize(1000, 720);
        setMinimumSize(700, 500);

        auto* mainLayout = new QVBoxLayout(this);

        auto* title = new QLabel("Select Input Source");
        title->setStyleSheet("font-size: 18px; font-weight: bold;");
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

        auto* directLayout = new QHBoxLayout();
        directLayout->addWidget(new QLabel("Window:"));
        directWindowCombo_ = new QComboBox();
        directWindowCombo_->setMinimumWidth(300);
        directLayout->addWidget(directWindowCombo_, 1);
        refreshWindowsButton_ = new QPushButton("Refresh Windows");
        directLayout->addWidget(refreshWindowsButton_);
        mainLayout->addLayout(directLayout);

        auto* cameraLayout = new QHBoxLayout();
        cameraLayout->addWidget(new QLabel("Camera:"));
        cameraCombo_ = new QComboBox();
        cameraCombo_->setMinimumWidth(300);
        cameraLayout->addWidget(cameraCombo_, 1);
        refreshCamerasButton_ = new QPushButton("Refresh Cameras");
        cameraLayout->addWidget(refreshCamerasButton_);
        mainLayout->addLayout(cameraLayout);

        previewLabel_ = new QLabel(
            "Select Direct or WEBCam and click Confirm to start.");
        previewLabel_->setAlignment(Qt::AlignCenter);
        previewLabel_->setMinimumSize(480, 300);
        previewLabel_->setSizePolicy(
            QSizePolicy::Expanding,
            QSizePolicy::Expanding);
        previewLabel_->setStyleSheet(
            "QLabel { background-color: #202020; color: white; "
            "border: 1px solid #606060; }");
        mainLayout->addWidget(previewLabel_, 1);

        statusLabel_ = new QLabel("Ready");
        mainLayout->addWidget(statusLabel_);

        auto* buttonLayout = new QHBoxLayout();
        confirmButton_ = new QPushButton("Confirm");
        stopButton_ = new QPushButton("Stop");
        stopButton_->setEnabled(false);
        buttonLayout->addWidget(confirmButton_);
        buttonLayout->addWidget(stopButton_);
        buttonLayout->addStretch();
        mainLayout->addLayout(buttonLayout);

        frameTimer_ = new QTimer(this);
        frameTimer_->setInterval(30);

        connect(refreshCamerasButton_, &QPushButton::clicked,
                this, [this]() { discoverCameras(); });
        connect(refreshWindowsButton_, &QPushButton::clicked,
                this, [this]() { discoverWindows(); });

        connect(webcamOption_, &QRadioButton::toggled,
                this, [this](bool checked)
        {
            cameraCombo_->setEnabled(checked);
            refreshCamerasButton_->setEnabled(checked);
            if (!checked)
                stopCamera();
        });

        connect(tightVncOption_, &QRadioButton::toggled,
                this, [this](bool checked)
        {
            if (!checked)
                stopRecorded();
        });

        connect(directOption_, &QRadioButton::toggled,
                this, [this](bool checked)
        {
            directWindowCombo_->setEnabled(checked);
            refreshWindowsButton_->setEnabled(checked);
            if (!checked)
                stopDirect();
        });

        connect(confirmButton_, &QPushButton::clicked,
                this, [this]() { confirmSelection(); });
        connect(stopButton_, &QPushButton::clicked,
                this, [this]()
        {
            stopCamera();
            stopDirect();
            stopRecorded();
            statusLabel_->setText("Stopped");
        });
        connect(frameTimer_, &QTimer::timeout,
                this, [this]() { updatePreview(); });

        cameraCombo_->setEnabled(false);
        refreshCamerasButton_->setEnabled(false);
        directWindowCombo_->setEnabled(false);
        refreshWindowsButton_->setEnabled(false);

        discoverCameras();
#ifdef _WIN32
        discoverWindows();
#else
        directWindowCombo_->addItem("Available on Windows only");
#endif
    }

    ~MainWindow() override
    {
        stopCamera();
        stopDirect();
        stopRecorded();
    }

protected:
    void closeEvent(QCloseEvent* event) override
    {
        stopCamera();
        stopDirect();
        stopRecorded();
        event->accept();
    }

private:
    QButtonGroup* sourceGroup_ = nullptr;
    QRadioButton* directOption_ = nullptr;
    QRadioButton* tightVncOption_ = nullptr;
    QRadioButton* webcamOption_ = nullptr;

    QComboBox* directWindowCombo_ = nullptr;
    QPushButton* refreshWindowsButton_ = nullptr;
    QComboBox* cameraCombo_ = nullptr;
    QPushButton* refreshCamerasButton_ = nullptr;
    QPushButton* confirmButton_ = nullptr;
    QPushButton* stopButton_ = nullptr;
    QLabel* previewLabel_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QTimer* frameTimer_ = nullptr;

    std::vector<WebcamCapture::CameraInfo> cameras_;
    std::unique_ptr<framecore::WebcamFrameSource> webcamSource_;
    std::unique_ptr<recorded::RecordedFrameSource> recordedSource_;
#ifdef _WIN32
    std::vector<WindowEntry> windows_;
    std::unique_ptr<framecore::DirectFrameSource> directSource_;
#endif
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
                this, "Camera Error",
                QString("Could not discover cameras:\n%1")
                    .arg(QString::fromLocal8Bit(error.what())));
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
            cameraCombo_->addItem(description, camera.index);
        }

        if (cameras_.empty())
        {
            statusLabel_->setText("No camera detected.");
            if (webcamOption_->isChecked())
                previewLabel_->setText(
                    "No webcam detected. Connect a camera and click Refresh Cameras.");
            return;
        }

        statusLabel_->setText(
            QString("%1 camera(s) detected.").arg(cameras_.size()));
    }

    void discoverWindows()
    {
#ifdef _WIN32
        stopDirect();
        directWindowCombo_->clear();
        windows_.clear();

        EnumWindows(
            enumerateTopLevelWindows,
            reinterpret_cast<LPARAM>(&windows_));

        for (const auto& window : windows_)
        {
            directWindowCombo_->addItem(
                window.title,
                QVariant::fromValue<qulonglong>(
                    reinterpret_cast<quintptr>(window.handle)));
        }

        statusLabel_->setText(
            QString("%1 window(s) detected.").arg(windows_.size()));
#else
        directWindowCombo_->clear();
        directWindowCombo_->addItem("Direct capture is available on Windows only");
        statusLabel_->setText("Direct capture is available on Windows only.");
#endif
    }

    void confirmSelection()
    {
        const int selectedSource = sourceGroup_->checkedId();
        if (selectedSource == -1)
        {
            QMessageBox::warning(this, "No Selection", "Select an input source.");
            return;
        }

        switch (selectedSource)
        {
        case 1:
            startDirect();
            break;
        case 2:
            startRecorded();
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
        stopDirect();
        stopRecorded();
        stopCamera();

        const int selectedIndex = cameraCombo_->currentIndex();
        if (selectedIndex < 0 ||
            selectedIndex >= static_cast<int>(cameras_.size()))
        {
            QMessageBox::warning(
                this, "No Camera",
                "No camera is available. Refresh the camera list.");
            return;
        }

        try
        {
            webcamSource_ =
                std::make_unique<framecore::WebcamFrameSource>(
                    cameras_[static_cast<std::size_t>(selectedIndex)]);

            if (!webcamSource_->open())
            {
                webcamSource_.reset();
                statusLabel_->setText("Could not open the camera.");
                QMessageBox::critical(
                    this, "Camera Error",
                    "Could not open the selected webcam.");
                return;
            }

            frameSequence_ = 0;
            previewLabel_->setText("Starting video...");
            statusLabel_->setText("WEBCam running.");
            cameraCombo_->setEnabled(false);
            refreshCamerasButton_->setEnabled(false);
            directWindowCombo_->setEnabled(false);
            refreshWindowsButton_->setEnabled(false);
            confirmButton_->setEnabled(false);
            stopButton_->setEnabled(true);
            frameTimer_->start();
        }
        catch (const std::exception& error)
        {
            stopCamera();
            QMessageBox::critical(
                this, "Camera Error",
                QString("Could not start webcam:\n%1")
                    .arg(QString::fromLocal8Bit(error.what())));
        }
    }

    void startDirect()
    {
        stopRecorded();
#ifndef _WIN32
        QMessageBox::information(
            this, "Direct Capture",
            "Direct capture uses Windows Graphics Capture and is available on Windows only.");
        return;
#else
        stopCamera();
        stopDirect();

        const int selectedIndex = directWindowCombo_->currentIndex();
        if (selectedIndex < 0 ||
            selectedIndex >= static_cast<int>(windows_.size()))
        {
            QMessageBox::warning(
                this, "No Window",
                "No window is available. Click Refresh Windows.");
            return;
        }

        const HWND hwnd = windows_[static_cast<std::size_t>(selectedIndex)].handle;
        if (!IsWindow(hwnd))
        {
            discoverWindows();
            QMessageBox::warning(
                this, "Window Unavailable",
                "The selected window no longer exists. Select it again.");
            return;
        }

        try
        {
            directSource_ =
                std::make_unique<framecore::DirectFrameSource>(hwnd);

            if (!directSource_->open())
            {
                directSource_.reset();
                statusLabel_->setText("Could not start Direct capture.");
                QMessageBox::critical(
                    this, "Direct Capture Error",
                    "Could not start Windows Graphics Capture. "
                    "Check Windows support and the selected window.");
                return;
            }

            frameSequence_ = 0;
            previewLabel_->setText("Starting Direct capture...");
            statusLabel_->setText("Direct capture running.");
            directWindowCombo_->setEnabled(false);
            refreshWindowsButton_->setEnabled(false);
            cameraCombo_->setEnabled(false);
            refreshCamerasButton_->setEnabled(false);
            confirmButton_->setEnabled(false);
            stopButton_->setEnabled(true);
            frameTimer_->start();
        }
        catch (const std::exception& error)
        {
            stopDirect();
            QMessageBox::critical(
                this, "Direct Capture Error",
                QString("Could not start Direct capture:\n%1")
                    .arg(QString::fromLocal8Bit(error.what())));
        }
        catch (...)
        {
            stopDirect();
            QMessageBox::critical(
                this, "Direct Capture Error",
                "An unexpected error occurred while starting Direct capture.");
        }
#endif
    }

    void startRecorded()
    {
        stopCamera();
        stopDirect();
        stopRecorded();

        const QString filePath = QFileDialog::getOpenFileName(
            this,
            "Select Recorded Video",
            QString(),
            "Video Files (*.mp4 *.avi *.mkv *.mov *.wmv);;All Files (*.*)");

        if (filePath.isEmpty())
        {
            statusLabel_->setText("Video selection cancelled.");
            return;
        }

        try
        {
            recordedSource_ = std::make_unique<recorded::RecordedFrameSource>(
                filePath.toStdString());

            if (!recordedSource_->open())
            {
                recordedSource_.reset();
                statusLabel_->setText("Could not open the selected video.");
                QMessageBox::critical(
                    this, "Video Error",
                    "Could not open the selected video file. "
                    "Check that the file is valid and supported by OpenCV.");
                return;
            }

            frameSequence_ = 0;
            previewLabel_->setText("Starting recorded video...");
            statusLabel_->setText(
                QString("Recorded video running | %1 x %2 | %3 FPS")
                    .arg(recordedSource_->width())
                    .arg(recordedSource_->height())
                    .arg(recordedSource_->fps(), 0, 'f', 2));
            cameraCombo_->setEnabled(false);
            refreshCamerasButton_->setEnabled(false);
            directWindowCombo_->setEnabled(false);
            refreshWindowsButton_->setEnabled(false);
            confirmButton_->setEnabled(false);
            stopButton_->setEnabled(true);
            frameTimer_->start();
        }
        catch (const std::exception& error)
        {
            stopRecorded();
            QMessageBox::critical(
                this, "Video Error",
                QString("Could not start recorded video:\n%1")
                    .arg(QString::fromLocal8Bit(error.what())));
        }
    }

    void updatePreview()
    {
        if (recordedSource_)
        {
            updateRecordedPreview();
            return;
        }

#ifdef _WIN32
        if (directSource_)
        {
            updateDirectPreview();
            return;
        }
#endif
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
                statusLabel_->setText("Waiting for a frame from the camera...");
                return;
            }

            ++frameSequence_;
            const framecore::StandardFrame standardFrame =
                frameManager_.process(rawFrame, webcamSource_->name(), frameSequence_);

            if (!standardFrame.isValid())
            {
                statusLabel_->setText("Invalid frame received.");
                return;
            }

            showFrame(standardFrame, "WEBCam");
        }
        catch (const std::exception& error)
        {
            stopCamera();
            QMessageBox::critical(
                this, "Video Error",
                QString("Could not process the video frame:\n%1")
                    .arg(QString::fromLocal8Bit(error.what())));
        }
    }

    void updateRecordedPreview()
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
                stopRecorded();
                statusLabel_->setText("Recorded video playback finished.");
                previewLabel_->setText("Playback finished. Click Confirm to select another video.");
                return;
            }

            ++frameSequence_;
            const framecore::StandardFrame standardFrame =
                frameManager_.process(
                    rawFrame, recordedSource_->name(), frameSequence_);

            if (!standardFrame.isValid())
            {
                statusLabel_->setText("Invalid recorded video frame received.");
                return;
            }

            showFrame(standardFrame, "Recorded (TightVNC option)");
        }
        catch (const std::exception& error)
        {
            stopRecorded();
            QMessageBox::critical(
                this, "Video Error",
                QString("Could not process recorded video frame:\n%1")
                    .arg(QString::fromLocal8Bit(error.what())));
        }
    }

#ifdef _WIN32
    void updateDirectPreview()
    {
        if (!directSource_ || !directSource_->isOpened())
        {
            stopDirect();
            statusLabel_->setText("Direct capture is not available.");
            return;
        }

        if (!IsWindow(windows_[static_cast<std::size_t>(
                directWindowCombo_->currentIndex())].handle))
        {
            stopDirect();
            statusLabel_->setText("Direct capture stopped: selected window closed.");
            return;
        }

        try
        {
            framecore::RawFrame rawFrame;
            if (!directSource_->read(rawFrame))
                return; // The next frame may not have arrived yet.

            ++frameSequence_;
            const framecore::StandardFrame standardFrame =
                frameManager_.process(rawFrame, directSource_->name(), frameSequence_);

            if (!standardFrame.isValid())
            {
                statusLabel_->setText("Invalid Direct frame received.");
                return;
            }

            showFrame(standardFrame, "Direct");
        }
        catch (const std::exception& error)
        {
            stopDirect();
            QMessageBox::critical(
                this, "Direct Capture Error",
                QString("Could not process Direct frame:\n%1")
                    .arg(QString::fromLocal8Bit(error.what())));
        }
        catch (...)
        {
            stopDirect();
            QMessageBox::critical(
                this, "Direct Capture Error",
                "An unexpected error occurred while processing a Direct frame.");
        }
    }
#endif

    void showFrame(const framecore::StandardFrame& standardFrame,
                   const QString& sourceLabel)
    {
        const cv::Mat& image = standardFrame.image;
        QImage frameImage(
            image.data,
            image.cols,
            image.rows,
            static_cast<qsizetype>(image.step),
            QImage::Format_BGR888);

        const QImage ownedImage = frameImage.copy();
        previewLabel_->setPixmap(
            QPixmap::fromImage(ownedImage).scaled(
                previewLabel_->size(),
                Qt::KeepAspectRatio,
                Qt::SmoothTransformation));

        statusLabel_->setText(
            QString("%1 | %2 x %3 | Frame %4")
                .arg(sourceLabel)
                .arg(image.cols)
                .arg(image.rows)
                .arg(frameSequence_));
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

        const bool webcamSelected = webcamOption_ && webcamOption_->isChecked();
        if (cameraCombo_)
            cameraCombo_->setEnabled(webcamSelected && !directSourceActive());
        if (refreshCamerasButton_)
            refreshCamerasButton_->setEnabled(webcamSelected && !directSourceActive());

        if (confirmButton_)
            confirmButton_->setEnabled(true);
        if (stopButton_)
            stopButton_->setEnabled(false);

        if (previewLabel_ && !directSourceActive())
        {
            previewLabel_->setPixmap(QPixmap());
            previewLabel_->setText(webcamSelected
                ? "Camera stopped. Click Confirm to start the preview."
                : "Select Direct or WEBCam and click Confirm to start.");
        }

        if (statusLabel_ && !directSourceActive())
            statusLabel_->setText("Ready");
    }

    void stopRecorded()
    {
        if (recordedSource_)
        {
            recordedSource_->close();
            recordedSource_.reset();
        }

        if (frameTimer_ && !webcamSource_ && !directSourceActive())
            frameTimer_->stop();

        const bool recordedSelected =
            tightVncOption_ && tightVncOption_->isChecked();
        if (confirmButton_)
            confirmButton_->setEnabled(true);
        if (stopButton_ && !webcamSource_ && !directSourceActive())
            stopButton_->setEnabled(false);

        if (previewLabel_ && !webcamSource_ && !directSourceActive())
        {
            previewLabel_->setPixmap(QPixmap());
            previewLabel_->setText(recordedSelected
                ? "Select TightVNC and click Confirm to choose a video file."
                : "Select Direct or WEBCam and click Confirm to start.");
        }

        if (statusLabel_ && !webcamSource_ && !directSourceActive())
            statusLabel_->setText("Ready");
    }

    bool directSourceActive() const
    {
#ifdef _WIN32
        return static_cast<bool>(directSource_);
#else
        return false;
#endif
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
        if (frameTimer_ && !webcamSource_)
            frameTimer_->stop();

        const bool directSelected = directOption_ && directOption_->isChecked();
        if (directWindowCombo_)
            directWindowCombo_->setEnabled(directSelected);
        if (refreshWindowsButton_)
            refreshWindowsButton_->setEnabled(directSelected);

        if (confirmButton_)
            confirmButton_->setEnabled(true);
        if (stopButton_ && !webcamSource_)
            stopButton_->setEnabled(false);

        if (previewLabel_ && !webcamSource_)
        {
            previewLabel_->setPixmap(QPixmap());
            previewLabel_->setText(directSelected
                ? "Select a window and click Confirm to start Direct capture."
                : "Select Direct or WEBCam and click Confirm to start.");
        }

        if (statusLabel_ && !webcamSource_)
            statusLabel_->setText("Ready");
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
        QMessageBox::critical(
            nullptr, "Windows Runtime Error",
            QString::fromWCharArray(error.message().c_str()));
        return 1;
    }
#endif

    QApplication app(argc, argv);
    MainWindow window;
    window.show();
    return app.exec();
}

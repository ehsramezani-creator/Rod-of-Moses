#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <QApplication>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QComboBox>
#include <QMessageBox>
#include <QTimer>
#include <QImage>
#include <QPixmap>

#include "FrameManager.h"
#include "FramePipeline.h"

#include <opencv2/core.hpp>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace winrt;
using namespace winrt::Windows::Graphics;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;

struct DirectCaptureWindowEntry
{
    HWND handle;
    QString title;
};

static BOOL CALLBACK enumerateWindows(HWND hwnd, LPARAM parameter)
{
    auto *windows =
        reinterpret_cast<std::vector<DirectCaptureWindowEntry> *>(parameter);

    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr)
        return TRUE;

    int length = GetWindowTextLengthW(hwnd);

    if (length <= 0)
        return TRUE;

    std::wstring title(static_cast<size_t>(length) + 1, L'\0');

    int copied = GetWindowTextW(
        hwnd,
        title.data(),
        length + 1
    );

    if (copied > 0)
    {
        title.resize(static_cast<size_t>(copied));

        windows->push_back({
            hwnd,
            QString::fromWCharArray(title.c_str())
        });
    }

    return TRUE;
}

class CaptureWindow : public QWidget
{
public:
    CaptureWindow()
    {
        setWindowTitle("WoWDirectCapture");
        resize(1000, 700);

        auto *layout = new QVBoxLayout(this);

        auto *title = new QLabel(
            "World of Warcraft - Live Capture"
        );

        title->setStyleSheet(
            "font-size: 18px; font-weight: bold;"
        );

        layout->addWidget(title);

        auto *selectionLayout = new QHBoxLayout();

        m_windowCombo = new QComboBox();

        auto *refreshButton = new QPushButton(
            "Refresh Windows"
        );

        selectionLayout->addWidget(m_windowCombo, 1);
        selectionLayout->addWidget(refreshButton);

        layout->addLayout(selectionLayout);

        m_preview = new QLabel(
            "Select a window and press Start Capture"
        );

        m_preview->setAlignment(Qt::AlignCenter);
        m_preview->setMinimumSize(640, 360);
        m_preview->setStyleSheet(
            "QLabel {"
            "background-color: #202020;"
            "color: white;"
            "border: 1px solid #555;"
            "}"
        );

        layout->addWidget(m_preview, 1);

        auto *buttonLayout = new QHBoxLayout();

        m_startButton = new QPushButton("Start Capture");
        m_stopButton = new QPushButton("Stop Capture");

        m_stopButton->setEnabled(false);

        buttonLayout->addWidget(m_startButton);
        buttonLayout->addWidget(m_stopButton);

        layout->addLayout(buttonLayout);

        m_status = new QLabel("Status: Ready");
        layout->addWidget(m_status);

        m_timer.setInterval(33);

        connect(
            refreshButton,
            &QPushButton::clicked,
            this,
            [this]() {
                refreshWindows();
            }
        );

        connect(
            m_startButton,
            &QPushButton::clicked,
            this,
            [this]() {
                startCapture();
            }
        );

        connect(
            m_stopButton,
            &QPushButton::clicked,
            this,
            [this]() {
                stopCapture();
            }
        );

        connect(
            &m_timer,
            &QTimer::timeout,
            this,
            [this]() {
                processFrame();
            }
        );

        refreshWindows();
    }

    ~CaptureWindow() override
    {
        stopCapture();
    }

private:
    QComboBox *m_windowCombo = nullptr;
    QLabel *m_preview = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_startButton = nullptr;
    QPushButton *m_stopButton = nullptr;

    QTimer m_timer;

    framecore::FrameManager m_frameManager;
    framecore::FramePipeline m_framePipeline{2};
    std::uint64_t m_frameSequence = 0;

    GraphicsCaptureItem m_item{ nullptr };
    Direct3D11CaptureFramePool m_framePool{ nullptr };
    GraphicsCaptureSession m_session{ nullptr };

    winrt::com_ptr<ID3D11Device> m_d3dDevice;
    winrt::com_ptr<ID3D11DeviceContext> m_d3dContext;
    winrt::com_ptr<ID3D11Texture2D> m_stagingTexture;

    IDirect3DDevice m_winrtDevice{ nullptr };

    UINT m_stagingWidth = 0;
    UINT m_stagingHeight = 0;

    bool m_capturing = false;

    void refreshWindows()
    {
        m_windowCombo->clear();

        std::vector<DirectCaptureWindowEntry> windows;

        EnumWindows(
            enumerateWindows,
            reinterpret_cast<LPARAM>(&windows)
        );

        for (const auto &window : windows)
        {
            m_windowCombo->addItem(
                window.title,
                QVariant::fromValue<qulonglong>(
                    reinterpret_cast<quintptr>(
                        window.handle
                    )
                )
            );
        }

        m_status->setText(
            QString("Status: %1 windows found")
                .arg(windows.size())
        );
    }

    void startCapture()
    {
        if (m_capturing)
            return;

        if (!GraphicsCaptureSession::IsSupported())
        {
            QMessageBox::critical(
                this,
                "Capture Not Supported",
                "Windows Graphics Capture is not supported "
                "on this system."
            );

            return;
        }

        if (m_windowCombo->currentIndex() < 0)
        {
            QMessageBox::warning(
                this,
                "No Window",
                "Select a window first."
            );

            return;
        }

        HWND hwnd = reinterpret_cast<HWND>(
            static_cast<quintptr>(
                m_windowCombo->currentData().toULongLong()
            )
        );

        if (!IsWindow(hwnd))
        {
            QMessageBox::warning(
                this,
                "Invalid Window",
                "The selected window no longer exists."
            );

            refreshWindows();
            return;
        }

        try
        {
            createD3DDevice();

            auto factory =
                winrt::get_activation_factory<
                    GraphicsCaptureItem,
                    IGraphicsCaptureItemInterop
                >();

            check_hresult(
                factory->CreateForWindow(
                    hwnd,
                    winrt::guid_of<GraphicsCaptureItem>(),
                    winrt::put_abi(m_item)
                )
            );

            auto size = m_item.Size();

            if (size.Width <= 0 || size.Height <= 0)
            {
                throw winrt::hresult_error(
                    E_FAIL,
                    L"The selected window has no usable size."
                );
            }

            m_framePool =
                Direct3D11CaptureFramePool::Create(
                    m_winrtDevice,
                    DirectXPixelFormat::B8G8R8A8UIntNormalized,
                    2,
                    size
                );

            m_session = m_framePool.CreateCaptureSession(m_item);

            m_session.StartCapture();

            m_capturing = true;

            m_startButton->setEnabled(false);
            m_stopButton->setEnabled(true);
            m_windowCombo->setEnabled(false);

            m_status->setText("Status: Capturing");

            m_timer.start();
        }
        catch (const winrt::hresult_error &error)
        {
            stopCapture();

            QMessageBox::critical(
                this,
                "Capture Error",
                QString::fromWCharArray(
                    error.message().c_str()
                )
            );
        }
        catch (...)
        {
            stopCapture();

            QMessageBox::critical(
                this,
                "Capture Error",
                "An unexpected error occurred."
            );
        }
    }

    void createD3DDevice()
    {
        D3D_FEATURE_LEVEL featureLevel{};

        HRESULT result = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,
            0,
            D3D11_SDK_VERSION,
            m_d3dDevice.put(),
            &featureLevel,
            m_d3dContext.put()
        );

        if (FAILED(result))
        {
            winrt::check_hresult(result);
        }

        auto dxgiDevice =
            m_d3dDevice.as<IDXGIDevice>();

        winrt::com_ptr<IInspectable> inspectable;

        winrt::check_hresult(
            CreateDirect3D11DeviceFromDXGIDevice(
                dxgiDevice.get(),
                inspectable.put()
            )
        );

        m_winrtDevice = inspectable.as<IDirect3DDevice>();
    }

    void processFrame()
    {
        if (!m_capturing)
            return;

        if (!m_item || !IsWindow(
                reinterpret_cast<HWND>(
                    static_cast<quintptr>(
                        m_windowCombo->currentData().toULongLong()
                    )
                )
            ))
        {
            stopCapture();

            m_status->setText(
                "Status: Capture stopped - window unavailable"
            );

            return;
        }

        try
        {
            auto frame = m_framePool.TryGetNextFrame();

            if (!frame)
                return;

            auto access =
                frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();

            winrt::com_ptr<ID3D11Texture2D> sourceTexture;

            winrt::check_hresult(
                access->GetInterface(
                    __uuidof(ID3D11Texture2D),
                    sourceTexture.put_void()
                )
            );

            D3D11_TEXTURE2D_DESC description{};

            sourceTexture->GetDesc(&description);

            if (description.Width == 0 ||
                description.Height == 0)
            {
                return;
            }

            if (!m_stagingTexture ||
                m_stagingWidth != description.Width ||
                m_stagingHeight != description.Height)
            {
                m_stagingTexture = nullptr;

                description.Usage = D3D11_USAGE_STAGING;
                description.BindFlags = 0;
                description.CPUAccessFlags =
                    D3D11_CPU_ACCESS_READ;
                description.MiscFlags = 0;

                winrt::check_hresult(
                    m_d3dDevice->CreateTexture2D(
                        &description,
                        nullptr,
                        m_stagingTexture.put()
                    )
                );

                m_stagingWidth = description.Width;
                m_stagingHeight = description.Height;
            }

            m_d3dContext->CopyResource(
                m_stagingTexture.get(),
                sourceTexture.get()
            );

            D3D11_MAPPED_SUBRESOURCE mapped{};

            HRESULT result = m_d3dContext->Map(
                m_stagingTexture.get(),
                0,
                D3D11_MAP_READ,
                0,
                &mapped
            );

            if (FAILED(result))
                return;

            // Copy the mapped BGRA image into owned memory before
            // unmapping the Direct3D staging texture.
            cv::Mat bgra(
                static_cast<int>(m_stagingHeight),
                static_cast<int>(m_stagingWidth),
                CV_8UC4,
                mapped.pData,
                static_cast<size_t>(mapped.RowPitch)
            );

            cv::Mat ownedBgra = bgra.clone();

            m_d3dContext->Unmap(
                m_stagingTexture.get(),
                0
            );

            if (ownedBgra.empty())
                return;

            // Create a timestamped raw frame and standardize it.
            framecore::RawFrame rawFrame;
            rawFrame.image = std::move(ownedBgra);
            rawFrame.capturedAt =
                std::chrono::steady_clock::now();

            auto standardFrame = m_frameManager.process(
                rawFrame,
                "Direct",
                ++m_frameSequence
            );

            // Pass the standardized frame through the bounded pipeline.
            if (!m_framePipeline.push(std::move(standardFrame)))
                return;

            framecore::StandardFrame outputFrame;

            if (!m_framePipeline.tryPop(outputFrame) ||
                !outputFrame.isValid())
            {
                return;
            }

            // FrameCore output is 8-bit, three-channel BGR.
            QImage image(
                outputFrame.image.data,
                outputFrame.image.cols,
                outputFrame.image.rows,
                static_cast<qsizetype>(outputFrame.image.step),
                QImage::Format_BGR888
            );

            if (!image.isNull())
            {
                m_preview->setPixmap(
                    QPixmap::fromImage(image.copy()).scaled(
                        m_preview->size(),
                        Qt::KeepAspectRatio,
                        Qt::SmoothTransformation
                    )
                );

                m_status->setText(
                    QString("Status: Capturing | %1 x %2 | Frame %3")
                        .arg(outputFrame.image.cols)
                        .arg(outputFrame.image.rows)
                        .arg(outputFrame.sequence)
                );
            }
        }
        catch (const winrt::hresult_error &error)
        {
            stopCapture();

            QMessageBox::warning(
                this,
                "Capture Error",
                QString::fromWCharArray(
                    error.message().c_str()
                )
            );
        }
        catch (...)
        {
            stopCapture();

            QMessageBox::warning(
                this,
                "Capture Error",
                "An unexpected error occurred while "
                "processing a frame."
            );
        }
    }

    void stopCapture()
    {
        m_timer.stop();

        m_capturing = false;

        try
        {
            if (m_session)
                m_session.Close();

            if (m_framePool)
                m_framePool.Close();
        }
        catch (...)
        {
        }

        m_session = nullptr;
        m_framePool = nullptr;
        m_item = nullptr;

        m_stagingTexture = nullptr;
        m_stagingWidth = 0;
        m_stagingHeight = 0;

        m_winrtDevice = nullptr;
        m_d3dContext = nullptr;
        m_d3dDevice = nullptr;

        if (m_startButton)
            m_startButton->setEnabled(true);

        if (m_stopButton)
            m_stopButton->setEnabled(false);

        if (m_windowCombo)
            m_windowCombo->setEnabled(true);

        if (m_status)
            m_status->setText("Status: Stopped");
    }
};

int main(int argc, char *argv[])
{
    try
    {
        winrt::init_apartment(
            winrt::apartment_type::single_threaded
        );

        QApplication app(argc, argv);

        CaptureWindow window;
        window.show();

        return app.exec();
    }
    catch (const winrt::hresult_error &error)
    {
        MessageBoxW(
            nullptr,
            error.message().c_str(),
            L"WoWDirectCapture",
            MB_OK | MB_ICONERROR
        );

        return 1;
    }
}

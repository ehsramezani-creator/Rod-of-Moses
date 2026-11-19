#include "DirectFrameSource.h"

#ifdef _WIN32

#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <opencv2/core.hpp>

#include <chrono>
#include <string>
#include <vector>
#include <utility>

namespace
{
class ScopedTextureUnmap final
{
public:
    ScopedTextureUnmap(ID3D11DeviceContext* context, ID3D11Texture2D* texture) noexcept
        : context_(context), texture_(texture)
    {
    }

    ~ScopedTextureUnmap()
    {
        if (context_ && texture_)
            context_->Unmap(texture_, 0);
    }

    ScopedTextureUnmap(const ScopedTextureUnmap&) = delete;
    ScopedTextureUnmap& operator=(const ScopedTextureUnmap&) = delete;

private:
    ID3D11DeviceContext* context_ = nullptr;
    ID3D11Texture2D* texture_ = nullptr;
};
} // namespace

namespace framecore
{
using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;

DirectFrameSource::DirectFrameSource(HWND window)
    : window_(window)
{
}

DirectFrameSource::~DirectFrameSource()
{
    close();
}

bool DirectFrameSource::open()
{
    if (opened_)
        return true;

    if (!window_ || !IsWindow(window_) || !GraphicsCaptureSession::IsSupported())
        return false;

    try
    {
        createD3DDevice();

        auto factory = get_activation_factory<
            GraphicsCaptureItem,
            IGraphicsCaptureItemInterop>();

        check_hresult(factory->CreateForWindow(
            window_,
            guid_of<GraphicsCaptureItem>(),
            put_abi(item_)));

        const auto size = item_.Size();
        if (size.Width <= 0 || size.Height <= 0)
            throw hresult_error(E_FAIL, L"The selected window has no usable size.");

        framePool_ = Direct3D11CaptureFramePool::Create(
            winrtDevice_,
            DirectXPixelFormat::B8G8R8A8UIntNormalized,
            2,
            size);
        framePoolWidth_ = size.Width;
        framePoolHeight_ = size.Height;

        session_ = framePool_.CreateCaptureSession(item_);
        session_.StartCapture();
        opened_ = true;
        return true;
    }
    catch (...)
    {
        close();
        return false;
    }
}

void DirectFrameSource::createD3DDevice()
{
    D3D_FEATURE_LEVEL featureLevel{};
    check_hresult(D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,
        0,
        D3D11_SDK_VERSION,
        d3dDevice_.put(),
        &featureLevel,
        d3dContext_.put()));

    auto dxgiDevice = d3dDevice_.as<IDXGIDevice>();
    com_ptr<IInspectable> inspectable;

    check_hresult(CreateDirect3D11DeviceFromDXGIDevice(
        dxgiDevice.get(),
        inspectable.put()));

    winrtDevice_ = inspectable.as<IDirect3DDevice>();
}

bool DirectFrameSource::ensureStagingTexture(ID3D11Texture2D* sourceTexture)
{
    if (!sourceTexture || !d3dDevice_)
        return false;

    D3D11_TEXTURE2D_DESC description{};
    sourceTexture->GetDesc(&description);

    if (description.Width == 0 || description.Height == 0)
        return false;

    if (stagingTexture_ &&
        stagingWidth_ == description.Width &&
        stagingHeight_ == description.Height)
    {
        return true;
    }

    stagingTexture_ = nullptr;
    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    description.MiscFlags = 0;

    check_hresult(d3dDevice_->CreateTexture2D(
        &description,
        nullptr,
        stagingTexture_.put()));

    stagingWidth_ = description.Width;
    stagingHeight_ = description.Height;
    return true;
}

bool DirectFrameSource::read(RawFrame& frame)
{
    if (!opened_ || !IsWindow(window_))
        return false;

    try
    {
        auto capturedFrame = framePool_.TryGetNextFrame();
        if (!capturedFrame)
            return false;

        const auto contentSize = capturedFrame.ContentSize();
        if (contentSize.Width <= 0 || contentSize.Height <= 0)
            return false;

        if (contentSize.Width != framePoolWidth_ ||
            contentSize.Height != framePoolHeight_)
        {
            framePool_.Recreate(
                winrtDevice_,
                DirectXPixelFormat::B8G8R8A8UIntNormalized,
                2,
                contentSize);
            framePoolWidth_ = contentSize.Width;
            framePoolHeight_ = contentSize.Height;
            stagingTexture_ = nullptr;
            stagingWidth_ = 0;
            stagingHeight_ = 0;
            // Discard the frame that triggered recreation. The next frame
            // will be acquired from the pool configured for the new geometry.
            return false;
        }

        auto access = capturedFrame.Surface().as<
            ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();

        com_ptr<ID3D11Texture2D> sourceTexture;
        check_hresult(access->GetInterface(
            __uuidof(ID3D11Texture2D),
            sourceTexture.put_void()));

        if (!ensureStagingTexture(sourceTexture.get()))
            return false;

        d3dContext_->CopyResource(stagingTexture_.get(), sourceTexture.get());

        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT mapResult = d3dContext_->Map(
            stagingTexture_.get(), 0, D3D11_MAP_READ, 0, &mapped);

        if (FAILED(mapResult))
            return false;

        ScopedTextureUnmap unmap(d3dContext_.get(), stagingTexture_.get());
        cv::Mat mappedBgra(
            static_cast<int>(stagingHeight_),
            static_cast<int>(stagingWidth_),
            CV_8UC4,
            mapped.pData,
            static_cast<size_t>(mapped.RowPitch));

        cv::Mat ownedBgra = mappedBgra.clone();

        if (ownedBgra.empty())
            return false;

        frame.image = std::move(ownedBgra);
        frame.capturedAt = std::chrono::steady_clock::now();
        return true;
    }
    catch (...)
    {
        return false;
    }
}

bool DirectFrameSource::isOpened() const
{
    return opened_;
}

void DirectFrameSource::close() noexcept
{
    opened_ = false;

    try
    {
        if (session_)
            session_.Close();
        if (framePool_)
            framePool_.Close();
    }
    catch (...)
    {
    }

    session_ = nullptr;
    framePool_ = nullptr;
    item_ = nullptr;
    stagingTexture_ = nullptr;
    stagingWidth_ = 0;
    stagingHeight_ = 0;
    framePoolWidth_ = 0;
    framePoolHeight_ = 0;
    winrtDevice_ = nullptr;
    d3dContext_ = nullptr;
    d3dDevice_ = nullptr;
}

std::string DirectFrameSource::name() const
{
    return "Direct";
}

SourceDescriptor DirectFrameSource::descriptor() const
{
    SourceDescriptor result;
    result.displayName = name();
    if (window_ && IsWindow(window_))
    {
        const int length = GetWindowTextLengthW(window_);
        if (length > 0)
        {
            std::wstring title(static_cast<std::size_t>(length) + 1, L'\0');
            const int copied = GetWindowTextW(window_, title.data(), length + 1);
            if (copied > 0)
            {
                title.resize(static_cast<std::size_t>(copied));
                const int bytes = WideCharToMultiByte(CP_UTF8, 0, title.data(),
                    copied, nullptr, 0, nullptr, nullptr);
                if (bytes > 0)
                {
                    result.displayName.resize(static_cast<std::size_t>(bytes));
                    WideCharToMultiByte(CP_UTF8, 0, title.data(), copied,
                        result.displayName.data(), bytes, nullptr, nullptr);
                }
            }
        }
    }
    result.sourceKind = SourceKind::ScreenCapture;
    result.connectionKind = ConnectionKind::LocalDevice;
    result.backendId = "Windows.Graphics.Capture";
    result.available = window_ && IsWindow(window_);
    if (result.available)
    {
        DWORD processId = 0;
        GetWindowThreadProcessId(window_, &processId);
        result.sourceId = "windows-hwnd:" + std::to_string(processId) + ":" +
            std::to_string(reinterpret_cast<std::uintptr_t>(window_));
    }
    // HWND values are transient and may be reused after a window closes.
    // The source-session generation, not this identifier, separates reopenings.
    result.identityStable = false;
    return result;
}

} // namespace framecore

#endif // _WIN32

#include "DirectCaptureSession.h"

#ifdef _WIN32

#include <windows.graphics.capture.interop.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>

namespace framecore
{
using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;

DirectCaptureSession::~DirectCaptureSession()
{
    close();
}

void DirectCaptureSession::open(
    HWND window,
    IDirect3DDevice device,
    const std::shared_ptr<DirectDiagnostics>& diagnostics)
{
    close();
    if (!window || !IsWindow(window) || !device || !diagnostics)
        throw hresult_invalid_argument();

    if (!GraphicsCaptureSession::IsSupported())
        throw hresult_error(HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));

    diagnostics_ = diagnostics;
    auto factory = get_activation_factory<
        GraphicsCaptureItem,
        IGraphicsCaptureItemInterop>();

    check_hresult(factory->CreateForWindow(
        window,
        guid_of<GraphicsCaptureItem>(),
        put_abi(item_)));

    const auto frameSize = item_.Size();
    if (frameSize.Width <= 0 || frameSize.Height <= 0)
        throw hresult_error(E_FAIL, L"The selected window has no usable size.");

    framePool_ = Direct3D11CaptureFramePool::CreateFreeThreaded(
        device,
        DirectXPixelFormat::B8G8R8A8UIntNormalized,
        2,
        frameSize);

    const auto diagnosticsSnapshot = diagnostics_;
    frameArrivedToken_ = framePool_.FrameArrived(
        [diagnosticsSnapshot](const auto&, const auto&) noexcept
        {
            diagnosticsSnapshot->framesArrived.fetch_add(1, std::memory_order_relaxed);
        });

    session_ = framePool_.CreateCaptureSession(item_);
    session_.StartCapture();
}

Direct3D11CaptureFrame DirectCaptureSession::tryGetNextFrame()
{
    if (!framePool_)
        return nullptr;

    if (diagnostics_)
    {
        detail::ScopedOperationTimer timer(diagnostics_->tryGetNextFrame);
        return framePool_.TryGetNextFrame();
    }
    return framePool_.TryGetNextFrame();
}

winrt::Windows::Graphics::SizeInt32 DirectCaptureSession::size() const
{
    if (!item_)
        return {};
    return item_.Size();
}

void DirectCaptureSession::recreate(IDirect3DDevice device, SizeInt32 frameSize)
{
    if (!framePool_ || !device ||
        frameSize.Width <= 0 || frameSize.Height <= 0)
    {
        throw hresult_invalid_argument();
    }

    if (diagnostics_)
    {
        detail::ScopedOperationTimer timer(diagnostics_->framePoolRecreate);
        framePool_.Recreate(
            device,
            DirectXPixelFormat::B8G8R8A8UIntNormalized,
            2,
            frameSize);
        return;
    }

    framePool_.Recreate(
        device,
        DirectXPixelFormat::B8G8R8A8UIntNormalized,
        2,
        frameSize);
}

bool DirectCaptureSession::isOpen() const noexcept
{
    return static_cast<bool>(session_) && static_cast<bool>(framePool_);
}

void DirectCaptureSession::close() noexcept
{
    if (framePool_ && frameArrivedToken_.value)
    {
        try
        {
            if (diagnostics_)
            {
                detail::ScopedOperationTimer timer(diagnostics_->frameArrivedUnregister);
                framePool_.FrameArrived(frameArrivedToken_);
            }
            else
            {
                framePool_.FrameArrived(frameArrivedToken_);
            }
        }
        catch (const hresult_error& error)
        {
            if (diagnostics_)
                diagnostics_->lastCleanupError.store(
                    error.code().value, std::memory_order_relaxed);
        }
        catch (...)
        {
            if (diagnostics_)
                diagnostics_->lastCleanupError.store(E_FAIL, std::memory_order_relaxed);
        }
    }
    frameArrivedToken_ = {};

    if (session_)
    {
        try
        {
            if (diagnostics_)
            {
                detail::ScopedOperationTimer timer(diagnostics_->sessionClose);
                session_.Close();
            }
            else
            {
                session_.Close();
            }
        }
        catch (const hresult_error& error)
        {
            if (diagnostics_)
                diagnostics_->lastCleanupError.store(
                    error.code().value, std::memory_order_relaxed);
        }
        catch (...)
        {
            if (diagnostics_)
                diagnostics_->lastCleanupError.store(E_FAIL, std::memory_order_relaxed);
        }
    }

    if (framePool_)
    {
        try
        {
            if (diagnostics_)
            {
                detail::ScopedOperationTimer timer(diagnostics_->framePoolClose);
                framePool_.Close();
            }
            else
            {
                framePool_.Close();
            }
        }
        catch (const hresult_error& error)
        {
            if (diagnostics_)
                diagnostics_->lastCleanupError.store(
                    error.code().value, std::memory_order_relaxed);
        }
        catch (...)
        {
            if (diagnostics_)
                diagnostics_->lastCleanupError.store(E_FAIL, std::memory_order_relaxed);
        }
    }

    session_ = nullptr;
    framePool_ = nullptr;
    item_ = nullptr;
    diagnostics_.reset();
}

} // namespace framecore

#endif // _WIN32

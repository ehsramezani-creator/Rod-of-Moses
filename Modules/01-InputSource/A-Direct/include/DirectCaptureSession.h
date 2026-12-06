#pragma once

#ifdef _WIN32

#include "DirectDiagnostics.h"

#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <memory>

namespace framecore
{

// Owns the Windows Graphics Capture item, frame pool, and capture session.
class DirectCaptureSession final
{
public:
    DirectCaptureSession() = default;
    ~DirectCaptureSession();

    DirectCaptureSession(const DirectCaptureSession&) = delete;
    DirectCaptureSession& operator=(const DirectCaptureSession&) = delete;

    void open(
        HWND window,
        winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice device,
        const std::shared_ptr<DirectDiagnostics>& diagnostics);

    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame tryGetNextFrame();
    winrt::Windows::Graphics::SizeInt32 size() const;
    void recreate(
        winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice device,
        winrt::Windows::Graphics::SizeInt32 size);
    bool isOpen() const noexcept;
    void close() noexcept;

private:
    void unregisterFrameArrived() noexcept;
    void closeSession() noexcept;
    void closeFramePool() noexcept;
    void recordCleanupError(HRESULT error) noexcept;

    std::shared_ptr<DirectDiagnostics> diagnostics_;
    winrt::event_token frameArrivedToken_{};
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem item_{nullptr};
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool framePool_{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session_{nullptr};
};

} // namespace framecore

#endif // _WIN32

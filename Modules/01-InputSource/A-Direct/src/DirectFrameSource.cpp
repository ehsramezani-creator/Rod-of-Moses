#include "DirectFrameSource.h"

#ifdef _WIN32

#include <windows.graphics.directx.direct3d11.interop.h>
#include <dxgi.h>
#include <winrt/Windows.Foundation.h>

#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <atomic>
#include <cassert>
#include <chrono>
#include <string>
#include <utility>

namespace framecore
{
using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;

namespace
{
std::atomic<std::uint64_t> nextCaptureSessionId{1};
}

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
    detail::ScopedOperationTimer operationTimer(diagnostics_->open);
    if (opened_)
        return true;

    diagnostics_->lastReadStage.store(0, std::memory_order_relaxed);
    diagnostics_->lastError.store(S_OK, std::memory_order_relaxed);
    diagnostics_->lastOpenError.store(S_OK, std::memory_order_relaxed);
    diagnostics_->lastCleanupError.store(S_OK, std::memory_order_relaxed);

    if (!window_ || !IsWindow(window_))
    {
        diagnostics_->lastOpenError.store(E_INVALIDARG, std::memory_order_relaxed);
        return false;
    }

    try
    {
        deviceManager_.create();
        assert(deviceManager_.nativeDevice() != nullptr);
        assert(deviceManager_.immediateContext() != nullptr);
        if (!deviceManager_.nativeDevice() ||
            !deviceManager_.immediateContext() ||
            !deviceManager_.winrtDevice())
        {
            throw hresult_error(E_FAIL, L"Direct3D device initialization was incomplete.");
        }

        captureSession_.open(window_, deviceManager_.winrtDevice(), diagnostics_);
        assert(captureSession_.isOpen());
        if (!captureSession_.isOpen())
            throw hresult_error(E_FAIL, L"Windows Graphics Capture session did not open.");

        const auto initialSize = captureSession_.size();
        if (initialSize.Width <= 0 || initialSize.Height <= 0)
            throw hresult_error(E_FAIL, L"The selected window has no usable size.");

        framePoolWidth_ = initialSize.Width;
        framePoolHeight_ = initialSize.Height;
        captureSessionId_ = "windows-capture-session:" +
            std::to_string(GetCurrentProcessId()) + ":" +
            std::to_string(nextCaptureSessionId.fetch_add(1, std::memory_order_relaxed));

        opened_ = true;
        return true;
    }
    catch (const hresult_error& error)
    {
        diagnostics_->lastOpenError.store(error.code().value, std::memory_order_relaxed);
        close();
        return false;
    }
    catch (...)
    {
        diagnostics_->lastOpenError.store(E_FAIL, std::memory_order_relaxed);
        close();
        return false;
    }
}

bool DirectFrameSource::read(RawFrame& frame)
{
    detail::ScopedOperationTimer operationTimer(diagnostics_->read);
    frame.mediaTimestamp.reset();
    if (!opened_ || !IsWindow(window_))
        return false;

    if (!captureSession_.isOpen() ||
        !deviceManager_.nativeDevice() ||
        !deviceManager_.immediateContext())
    {
        diagnostics_->lastError.store(E_UNEXPECTED, std::memory_order_relaxed);
        diagnostics_->lastReadStage.store(7, std::memory_order_relaxed);
        return false;
    }

    assert(captureSession_.isOpen());
    assert(deviceManager_.nativeDevice() != nullptr);
    diagnostics_->lastReadStage.store(1, std::memory_order_relaxed);
    try
    {
        if (readback_.consumePending(
                deviceManager_.immediateContext(), frame, *diagnostics_))
        {
            return true;
        }

        queueNextFrameReadback();
        return false;
    }
    catch (const hresult_error& error)
    {
        diagnostics_->lastError.store(error.code().value, std::memory_order_relaxed);
        diagnostics_->lastReadStage.store(7, std::memory_order_relaxed);
        return false;
    }
    catch (...)
    {
        diagnostics_->lastError.store(E_FAIL, std::memory_order_relaxed);
        diagnostics_->lastReadStage.store(8, std::memory_order_relaxed);
        return false;
    }
}

void DirectFrameSource::queueNextFrameReadback()
{
    auto capturedFrame = captureSession_.tryGetNextFrame();
    if (!capturedFrame)
        return;

    diagnostics_->lastReadStage.store(2, std::memory_order_relaxed);
    const auto contentSize = capturedFrame.ContentSize();
    if (contentSize.Width <= 0 || contentSize.Height <= 0)
    {
        diagnostics_->lastError.store(E_INVALIDARG, std::memory_order_relaxed);
        return;
    }

    if (contentSize.Width != framePoolWidth_ ||
        contentSize.Height != framePoolHeight_)
    {
        capturedFrame.Close();
        captureSession_.recreate(deviceManager_.winrtDevice(), contentSize);
        framePoolWidth_ = contentSize.Width;
        framePoolHeight_ = contentSize.Height;
        readback_.reset();
        return;
    }

    diagnostics_->lastReadStage.store(3, std::memory_order_relaxed);
    auto access = capturedFrame.Surface().as<
        ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();

    com_ptr<ID3D11Texture2D> sourceTexture;
    check_hresult(access->GetInterface(
        __uuidof(ID3D11Texture2D),
        sourceTexture.put_void()));

    std::size_t slotIndex = 0;
    if (!readback_.ensureSlot(
            deviceManager_.nativeDevice(), sourceTexture.get(), slotIndex, *diagnostics_))
    {
        return;
    }

    diagnostics_->lastReadStage.store(4, std::memory_order_relaxed);
    readback_.queueCopy(
        deviceManager_.immediateContext(),
        sourceTexture.get(),
        slotIndex,
        *diagnostics_);
    diagnostics_->lastReadStage.store(5, std::memory_order_relaxed);
}

bool DirectFrameSource::isOpened() const
{
    if (!opened_ || !window_ || !IsWindow(window_))
        return false;

    const int lastStage = diagnostics_->lastReadStage.load(std::memory_order_relaxed);
    return lastStage != 7 && lastStage != 8;
}

void DirectFrameSource::close() noexcept
{
    detail::ScopedOperationTimer operationTimer(diagnostics_->close);
    opened_ = false;
    captureSessionId_.clear();

    captureSession_.close();
    readback_.reset();
    deviceManager_.reset();
    framePoolWidth_ = 0;
    framePoolHeight_ = 0;
}

std::string DirectFrameSource::name() const
{
    return "Direct";
}

SourceDescriptor DirectFrameSource::descriptor() const
{
    SourceDescriptor result;
    result.displayName = name();

    const bool windowAvailable = window_ && IsWindow(window_);
    if (windowAvailable)
    {
        const int length = GetWindowTextLengthW(window_);
        if (length > 0)
        {
            std::wstring title(static_cast<std::size_t>(length) + 1, L'\0');
            const int copied = GetWindowTextW(window_, title.data(), length + 1);
            if (copied > 0)
            {
                title.resize(static_cast<std::size_t>(copied));
                const int bytes = WideCharToMultiByte(
                    CP_UTF8, 0, title.data(), copied, nullptr, 0, nullptr, nullptr);
                if (bytes > 0)
                {
                    std::string converted(static_cast<std::size_t>(bytes), '\0');
                    const int written = WideCharToMultiByte(
                        CP_UTF8,
                        0,
                        title.data(),
                        copied,
                        converted.data(),
                        bytes,
                        nullptr,
                        nullptr);
                    if (written == bytes)
                        result.displayName = std::move(converted);
                }
            }
        }
    }

    result.sourceKind = SourceKind::ScreenCapture;
    result.connectionKind = ConnectionKind::LocalDevice;
    result.backendId = "Windows.Graphics.Capture";
    result.available = windowAvailable;
    if (result.available)
        result.sourceId = captureSessionId_;
    result.identityStable = false;
    return result;
}

std::string DirectFrameSource::diagnosticSummary() const
{
    return diagnostics_->summary();
}

} // namespace framecore

#endif // _WIN32

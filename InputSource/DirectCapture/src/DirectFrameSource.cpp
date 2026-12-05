#include "DirectFrameSource.h"
#include "ScopedTextureUnmap.h"
#include "Diagnostics.h"

#ifdef _WIN32

#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <dxgi.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <opencv2/core.hpp>

#include <chrono>
#include <limits>
#include <algorithm>
#include <atomic>
#include <string>
#include <vector>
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

void DirectFrameSource::setDiagnosticsContext(
    diagnostics::Collector* collector, std::uint64_t requestId,
    std::uint64_t sourceGeneration) noexcept
{
    diagnosticsCollector_ = collector;
    diagnosticsRequestId_ = requestId;
    diagnosticsSourceGeneration_ = sourceGeneration;
}

bool DirectFrameSource::open()
{
    detail::ScopedOperationTimer operationTimer(diagnostics_->open);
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

        // This source is polled by its owning thread; do not require that
        // thread to own a Windows DispatcherQueue for frame delivery.
        framePool_ = Direct3D11CaptureFramePool::CreateFreeThreaded(
            winrtDevice_,
            DirectXPixelFormat::B8G8R8A8UIntNormalized,
            2,
            size);
        framePoolWidth_ = size.Width;
        framePoolHeight_ = size.Height;

        // Count frame notifications independently of polling so a missing
        // FrameArrived signal can be distinguished from readback failures.
        const auto diagnostics = diagnostics_;
        frameArrivedToken_ = framePool_.FrameArrived(
            [diagnostics](const auto&, const auto&) noexcept
            {
                diagnostics->framesArrived.fetch_add(1, std::memory_order_relaxed);
            });

        session_ = framePool_.CreateCaptureSession(item_);
        session_.StartCapture();
        captureSessionId_ = "windows-capture-session:" +
            std::to_string(GetCurrentProcessId()) + ":" +
            std::to_string(nextCaptureSessionId.fetch_add(1, std::memory_order_relaxed));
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

bool DirectFrameSource::ensureStagingTexture(
    ReadbackSlot& slot,
    ID3D11Texture2D* sourceTexture)
{
    if (!sourceTexture || !d3dDevice_)
        return false;

    D3D11_TEXTURE2D_DESC description{};
    sourceTexture->GetDesc(&description);

    if (description.Width == 0 || description.Height == 0)
        return false;

    if (slot.texture &&
        slot.width == description.Width &&
        slot.height == description.Height)
    {
        return true;
    }

    // A slot is recreated only after its previous GPU copy has been consumed.
    if (slot.pending)
        return false;

    slot.texture = nullptr;
    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    description.MiscFlags = 0;

    check_hresult(d3dDevice_->CreateTexture2D(
        &description,
        nullptr,
        slot.texture.put()));

    slot.width = description.Width;
    slot.height = description.Height;
    return true;
}

bool DirectFrameSource::read(RawFrame& frame)
{
    detail::ScopedOperationTimer operationTimer(diagnostics_->read);
    frame.mediaTimestamp.reset();
    if (!opened_ || !IsWindow(window_))
        return false;

    diagnostics_->lastReadStage.store(1, std::memory_order_relaxed);
    try
    {
        // First consume an older GPU copy. Pending slots remain untouched and
        // cannot be overwritten by newer frames until Map succeeds.
        for (auto& slot : readbackSlots_)
        {
            if (!slot.pending || !slot.texture)
                continue;

            D3D11_MAPPED_SUBRESOURCE mapped{};
            HRESULT mapResult = E_FAIL;
            {
                detail::ScopedOperationTimer mapTimer(diagnostics_->readbackMap);
                diagnostics::ScopedStageTimer stageTimer(diagnosticsCollector_, diagnostics::Backend::WindowsGraphicsCapture, diagnostics::Operation::Read, diagnostics::Stage::StagingMap, diagnosticsRequestId_, diagnosticsSourceGeneration_);
                mapResult = detail::tryMapReadbackTexture(
                    d3dContext_.get(), slot.texture.get(), &mapped);
                stageTimer.setOutcome(SUCCEEDED(mapResult) ? diagnostics::Outcome::Completed : diagnostics::Outcome::BackendError, mapResult);
            }
            diagnostics_->lastError.store(mapResult, std::memory_order_relaxed);

            if (mapResult == DXGI_ERROR_WAS_STILL_DRAWING)
                continue;

            if (FAILED(mapResult))
            {
                slot.pending = false;
                diagnostics_->lastReadStage.store(9, std::memory_order_relaxed);
                continue;
            }

            diagnostics::ScopedStageTimer unmapStageTimer(diagnosticsCollector_, diagnostics::Backend::WindowsGraphicsCapture, diagnostics::Operation::Read, diagnostics::Stage::StagingUnmap, diagnosticsRequestId_, diagnosticsSourceGeneration_);
            const bool produced = detail::withMappedTexture(
                d3dContext_.get(),
                slot.texture.get(),
                [] { return true; },
                [&]
                {
                    cv::Mat mappedBgra(
                        static_cast<int>(slot.height),
                        static_cast<int>(slot.width),
                        CV_8UC4,
                        mapped.pData,
                        static_cast<size_t>(mapped.RowPitch));

                    cv::Mat ownedBgra = mappedBgra.clone();
                    if (ownedBgra.empty())
                        return false;

                    frame.image = std::move(ownedBgra);
                    frame.capturedAt = std::chrono::steady_clock::now();
                    return true;
                },
                &diagnostics_->unmap);
            unmapStageTimer.setOutcome(produced ? diagnostics::Outcome::Completed : diagnostics::Outcome::BackendError);
            slot.pending = false;

            if (produced)
            {
                diagnostics_->lastReadStage.store(6, std::memory_order_relaxed);
                return true;
            }

            diagnostics_->lastReadStage.store(10, std::memory_order_relaxed);
        }

        auto capturedFrame = [&]
        {
            detail::ScopedOperationTimer frameTimer(diagnostics_->tryGetNextFrame);
            diagnostics::ScopedStageTimer stageTimer(diagnosticsCollector_, diagnostics::Backend::WindowsGraphicsCapture, diagnostics::Operation::Read, diagnostics::Stage::TryGetNextFrame, diagnosticsRequestId_, diagnosticsSourceGeneration_);
            auto frame = framePool_.TryGetNextFrame();
            stageTimer.setOutcome(frame ? diagnostics::Outcome::Completed : diagnostics::Outcome::NoFrameYet);
            return frame;
        }();
        if (!capturedFrame)
            return false;
        diagnostics_->lastReadStage.store(2, std::memory_order_relaxed);

        const auto contentSize = capturedFrame.ContentSize();
        if (contentSize.Width <= 0 || contentSize.Height <= 0)
            return false;

        if (contentSize.Width != framePoolWidth_ ||
            contentSize.Height != framePoolHeight_)
        {
            capturedFrame.Close();
            {
                detail::ScopedOperationTimer recreateTimer(diagnostics_->framePoolRecreate);
                diagnostics::ScopedStageTimer stageTimer(diagnosticsCollector_, diagnostics::Backend::WindowsGraphicsCapture, diagnostics::Operation::Read, diagnostics::Stage::FramePoolRecreate, diagnosticsRequestId_, diagnosticsSourceGeneration_);
                framePool_.Recreate(
                    winrtDevice_,
                    DirectXPixelFormat::B8G8R8A8UIntNormalized,
                    2,
                    contentSize);
                stageTimer.setOutcome(diagnostics::Outcome::Completed);
            }
            framePoolWidth_ = contentSize.Width;
            framePoolHeight_ = contentSize.Height;
            for (auto& slot : readbackSlots_)
            {
                slot.texture = nullptr;
                slot.width = 0;
                slot.height = 0;
                slot.pending = false;
            }
            return false;
        }

        diagnostics_->lastReadStage.store(3, std::memory_order_relaxed);
        auto access = capturedFrame.Surface().as<
            ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();

        com_ptr<ID3D11Texture2D> sourceTexture;
        check_hresult(access->GetInterface(
            __uuidof(ID3D11Texture2D),
            sourceTexture.put_void()));

        auto freeSlot = std::find_if(
            readbackSlots_.begin(),
            readbackSlots_.end(),
            [](const ReadbackSlot& slot) { return !slot.pending; });
        if (freeSlot == readbackSlots_.end())
            return false;

        if (!ensureStagingTexture(*freeSlot, sourceTexture.get()))
            return false;
        diagnostics_->lastReadStage.store(4, std::memory_order_relaxed);

        {
            detail::ScopedOperationTimer copyTimer(diagnostics_->copyResource);
            diagnostics::ScopedStageTimer stageTimer(diagnosticsCollector_, diagnostics::Backend::WindowsGraphicsCapture, diagnostics::Operation::Read, diagnostics::Stage::CopyResource, diagnosticsRequestId_, diagnosticsSourceGeneration_);
            d3dContext_->CopyResource(freeSlot->texture.get(), sourceTexture.get());
            stageTimer.setOutcome(diagnostics::Outcome::Completed);
        }
        freeSlot->pending = true;
        diagnostics_->lastReadStage.store(5, std::memory_order_relaxed);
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

bool DirectFrameSource::isOpened() const
{
    if (!opened_ || !window_ || !IsWindow(window_))
        return false;

    const int lastStage = diagnostics_->lastReadStage.load(std::memory_order_relaxed);
    // Read stages 7/8 are terminal WinRT/D3D exceptions, not an empty poll.
    return lastStage != 7 && lastStage != 8;
}

void DirectFrameSource::close() noexcept
{
    detail::ScopedOperationTimer operationTimer(diagnostics_->close);
    opened_ = false;
    captureSessionId_.clear();

    if (framePool_ && frameArrivedToken_.value)
    {
        try
        {
            detail::ScopedOperationTimer unregisterTimer(diagnostics_->frameArrivedUnregister);
            diagnostics::ScopedStageTimer stageTimer(diagnosticsCollector_, diagnostics::Backend::WindowsGraphicsCapture, diagnostics::Operation::Close, diagnostics::Stage::FrameArrivedUnregister, diagnosticsRequestId_, diagnosticsSourceGeneration_);
            framePool_.FrameArrived(frameArrivedToken_);
            stageTimer.setOutcome(diagnostics::Outcome::Completed);
        }
        catch (...)
        {
        }
    }
    frameArrivedToken_ = {};

    if (session_)
    {
        try
        {
            detail::ScopedOperationTimer sessionCloseTimer(diagnostics_->sessionClose);
            diagnostics::ScopedStageTimer stageTimer(diagnosticsCollector_, diagnostics::Backend::WindowsGraphicsCapture, diagnostics::Operation::Close, diagnostics::Stage::CaptureSessionClose, diagnosticsRequestId_, diagnosticsSourceGeneration_);
            session_.Close();
            stageTimer.setOutcome(diagnostics::Outcome::Completed);
        }
        catch (...)
        {
        }
    }

    if (framePool_)
    {
        try
        {
            detail::ScopedOperationTimer framePoolCloseTimer(diagnostics_->framePoolClose);
            diagnostics::ScopedStageTimer stageTimer(diagnosticsCollector_, diagnostics::Backend::WindowsGraphicsCapture, diagnostics::Operation::Close, diagnostics::Stage::FramePoolClose, diagnosticsRequestId_, diagnosticsSourceGeneration_);
            framePool_.Close();
            stageTimer.setOutcome(diagnostics::Outcome::Completed);
            const auto arrived = diagnostics_->framesArrived.load(std::memory_order_relaxed);
            diagnostics::recordInstant(diagnosticsCollector_, diagnostics::Backend::WindowsGraphicsCapture, diagnostics::Operation::Close, diagnostics::Stage::FrameArrived, diagnosticsRequestId_, diagnosticsSourceGeneration_, diagnostics::Outcome::Completed, static_cast<std::int64_t>(arrived));
        }
        catch (...)
        {
        }
    }

    session_ = nullptr;
    framePool_ = nullptr;
    item_ = nullptr;
    for (auto& slot : readbackSlots_)
    {
        slot.texture = nullptr;
        slot.width = 0;
        slot.height = 0;
        slot.pending = false;
    }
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
        result.sourceId = captureSessionId_;
    // This identifier is unique per successful open within the process. It is
    // deliberately not a stable physical-window identity.
    result.identityStable = false;
    return result;
}

std::string DirectFrameSource::diagnosticSummary() const
{
    const auto count = diagnostics_->framesArrived.load(std::memory_order_relaxed);
    const auto stage = diagnostics_->lastReadStage.load(std::memory_order_relaxed);
    const auto error = diagnostics_->lastError.load(std::memory_order_relaxed);
    const auto timing = [](const detail::OperationTiming& operation)
    {
        const auto calls = operation.calls.load(std::memory_order_relaxed);
        const auto maxNs = operation.maxDurationNanoseconds.load(std::memory_order_relaxed);
        return std::to_string(calls) + " calls/" + std::to_string(maxNs) + "ns max";
    };

    return "FrameArrived=" + std::to_string(count) +
        "; readStage=" + std::to_string(stage) +
        "; HRESULT=0x" + [] (std::uint32_t value)
        {
            constexpr char digits[] = "0123456789ABCDEF";
            std::string result(8, '0');
            for (int i = 7; i >= 0; --i)
            {
                result[static_cast<std::size_t>(i)] = digits[value & 0xF];
                value >>= 4;
            }
            return result;
        }(static_cast<std::uint32_t>(error)) +
        "; open={" + timing(diagnostics_->open) + "}" +
        "; read={" + timing(diagnostics_->read) + "}" +
        "; TryGetNextFrame={" + timing(diagnostics_->tryGetNextFrame) + "}" +
        "; Map={" + timing(diagnostics_->readbackMap) + "}" +
        "; Unmap={" + timing(diagnostics_->unmap) + "}" +
        "; CopyResource={" + timing(diagnostics_->copyResource) + "}" +
        "; Recreate={" + timing(diagnostics_->framePoolRecreate) + "}" +
        "; FrameArrivedUnregister={" + timing(diagnostics_->frameArrivedUnregister) + "}" +
        "; SessionClose={" + timing(diagnostics_->sessionClose) + "}" +
        "; FramePoolClose={" + timing(diagnostics_->framePoolClose) + "}" +
        "; close={" + timing(diagnostics_->close) + "}";
}

} // namespace framecore

#endif // _WIN32

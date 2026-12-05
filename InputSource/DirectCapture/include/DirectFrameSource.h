#pragma once

#ifdef _WIN32

#include "FrameSource.h"
#include "OperationTiming.h"

#include <windows.h>
#include <d3d11.h>
#include <winrt/base.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

namespace framecore
{

// Captures a selected top-level Windows window through Windows Graphics Capture.
// The caller must initialize the WinRT apartment before using this class.
class DirectFrameSource final : public IFrameSource
{
public:
    explicit DirectFrameSource(HWND window);
    ~DirectFrameSource() override;

    DirectFrameSource(const DirectFrameSource&) = delete;
    DirectFrameSource& operator=(const DirectFrameSource&) = delete;

    bool open() override;
    bool read(RawFrame& frame) override;
    bool isOpened() const override;
    void close() noexcept override;
    std::string name() const override;
    SourceDescriptor descriptor() const override;
    std::string diagnosticSummary() const;
    void setDiagnosticsContext(diagnostics::Collector* collector, std::uint64_t requestId,
                               std::uint64_t sourceGeneration) noexcept override;

private:
    struct Diagnostics
    {
        std::atomic<std::uint64_t> framesArrived{0};
        std::atomic<std::int32_t> lastError{0};
        std::atomic<int> lastReadStage{0};
        detail::OperationTiming open;
        detail::OperationTiming read;
        detail::OperationTiming tryGetNextFrame;
        detail::OperationTiming readbackMap;
        detail::OperationTiming unmap;
        detail::OperationTiming copyResource;
        detail::OperationTiming framePoolRecreate;
        detail::OperationTiming frameArrivedUnregister;
        detail::OperationTiming sessionClose;
        detail::OperationTiming framePoolClose;
        detail::OperationTiming close;
    };

    void createD3DDevice();
    struct ReadbackSlot
    {
        winrt::com_ptr<ID3D11Texture2D> texture;
        UINT width = 0;
        UINT height = 0;
        bool pending = false;
    };

    bool ensureStagingTexture(ReadbackSlot& slot, ID3D11Texture2D* sourceTexture);

    HWND window_ = nullptr;
    bool opened_ = false;
    std::string captureSessionId_;
    std::shared_ptr<Diagnostics> diagnostics_ = std::make_shared<Diagnostics>();
    diagnostics::Collector* diagnosticsCollector_ = nullptr;
    std::uint64_t diagnosticsRequestId_ = 0;
    std::uint64_t diagnosticsSourceGeneration_ = 0;
    winrt::event_token frameArrivedToken_{};

    winrt::Windows::Graphics::Capture::GraphicsCaptureItem item_{nullptr};
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool framePool_{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session_{nullptr};

    winrt::com_ptr<ID3D11Device> d3dDevice_;
    winrt::com_ptr<ID3D11DeviceContext> d3dContext_;
    static constexpr std::size_t ReadbackSlotCount = 3;
    std::array<ReadbackSlot, ReadbackSlotCount> readbackSlots_{};
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice winrtDevice_{nullptr};

    std::int32_t framePoolWidth_ = 0;
    std::int32_t framePoolHeight_ = 0;
};

} // namespace framecore

#endif // _WIN32

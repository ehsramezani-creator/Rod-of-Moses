#pragma once

#ifdef _WIN32

#include "DirectCaptureSession.h"
#include "DirectDeviceManager.h"
#include "DirectDiagnostics.h"
#include "DirectFrameReadback.h"
#include "FrameSource.h"

#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>

namespace framecore
{

// Coordinates the Direct-specific components and implements IFrameSource.
// Capture, D3D device, readback, and diagnostics details live in dedicated types.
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

private:
    void queueNextFrameReadback();

    HWND window_ = nullptr;
    bool opened_ = false;
    std::string captureSessionId_;

    std::shared_ptr<DirectDiagnostics> diagnostics_ =
        std::make_shared<DirectDiagnostics>();

    DirectDeviceManager deviceManager_;
    DirectCaptureSession captureSession_;
    DirectFrameReadback readback_;
    std::int32_t framePoolWidth_ = 0;
    std::int32_t framePoolHeight_ = 0;
};

} // namespace framecore

#endif // _WIN32

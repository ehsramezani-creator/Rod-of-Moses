#pragma once

#include "FrameSource.h"
#include "WebcamCapture.h"

namespace framecore
{

class WebcamFrameSource final : public IFrameSource
{
public:
    explicit WebcamFrameSource(WebcamCapture::CameraInfo camera);
    ~WebcamFrameSource() override;

    WebcamFrameSource(const WebcamFrameSource&) = delete;
    WebcamFrameSource& operator=(const WebcamFrameSource&) = delete;

    bool open() override;
    void setDiagnosticsContext(diagnostics::Collector* collector, std::uint64_t requestId,
                               std::uint64_t sourceGeneration) noexcept override;
    bool read(RawFrame& frame) override;
    bool isOpened() const override;
    void close() noexcept override;
    std::string name() const override;
    SourceDescriptor descriptor() const override;

private:
    WebcamCapture::CameraInfo cameraInfo_;
    WebcamCapture capture_;
};

} // namespace framecore

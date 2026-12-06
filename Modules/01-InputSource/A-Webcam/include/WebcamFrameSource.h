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

    [[nodiscard]] bool open() override;
    [[nodiscard]] bool read(RawFrame& frame) override;
    [[nodiscard]] bool isOpened() const override;
    void close() noexcept override;
    [[nodiscard]] std::string name() const override;
    [[nodiscard]] SourceDescriptor descriptor() const override;
    [[nodiscard]] SourceLifecycleContract lifecycleContract() const override;

private:
    WebcamCapture::CameraInfo cameraInfo_;
    WebcamCapture capture_;
};

} // namespace framecore

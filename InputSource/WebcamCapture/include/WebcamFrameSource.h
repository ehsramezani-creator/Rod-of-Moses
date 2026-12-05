#pragma once

#include "FrameSource.h"
#include "WebcamCapture.h"
#include "WebcamPerspectiveRectifier.h"

namespace framecore
{

class WebcamFrameSource final : public IFrameSource
{
public:
    explicit WebcamFrameSource(
        WebcamCapture::CameraInfo camera,
        std::optional<WebcamPerspectiveCalibrationV1> calibration = std::nullopt);
    ~WebcamFrameSource() override;

    WebcamFrameSource(const WebcamFrameSource&) = delete;
    WebcamFrameSource& operator=(const WebcamFrameSource&) = delete;

    bool open() override;
    bool read(RawFrame& frame) override;
    bool isOpened() const override;
    WebcamCapture::BackendKind backendKind() const noexcept { return capture_.getBackendKind(); }
    void close() noexcept override;
    std::string name() const override;
    SourceDescriptor descriptor() const override;

private:
    WebcamCapture::CameraInfo cameraInfo_;
    std::uint32_t geometryWidth_ = 0;
    std::uint32_t geometryHeight_ = 0;
    std::uint64_t geometryRevision_ = 0;
    std::uint64_t geometryCalibrationRevision_ = 0;
    bool geometryRectified_ = false;
    std::optional<WebcamPerspectiveCalibrationV1> calibration_;
    std::unique_ptr<WebcamPerspectiveRectifier> rectifier_;
    WebcamCapture capture_;
};

} // namespace framecore

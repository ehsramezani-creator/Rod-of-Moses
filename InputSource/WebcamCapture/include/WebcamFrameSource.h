#pragma once

#include "FrameSource.h"
#include "WebcamCapture.h"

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
    bool calibrationPrepared_ = false;
    cv::Mat sourceToRectified_;
    std::array<double, 9> rectifiedToSource_{};
    bool prepareCalibration(std::uint32_t width, std::uint32_t height);
    WebcamCapture capture_;
};

} // namespace framecore

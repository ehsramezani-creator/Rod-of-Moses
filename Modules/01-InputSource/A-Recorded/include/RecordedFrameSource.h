#pragma once

#include "FrameSource.h"

#include <opencv2/videoio.hpp>

#include <cstdint>
#include <string>

namespace recorded
{

class RecordedFrameSource final : public framecore::IFrameSource
{
public:
    explicit RecordedFrameSource(std::string filePath);
    ~RecordedFrameSource() override;

    RecordedFrameSource(const RecordedFrameSource&) = delete;
    RecordedFrameSource& operator=(const RecordedFrameSource&) = delete;

    [[nodiscard]] bool open() override;
    [[nodiscard]] bool read(framecore::RawFrame& frame) override;
    [[nodiscard]] bool isOpened() const override;
    void close() noexcept override;

    std::string name() const override;
    framecore::SourceDescriptor descriptor() const override;
    framecore::SourceLifecycleContract lifecycleContract() const override;

    std::string filePath() const;
    double fps() const;
    int width() const;
    int height() const;
    double durationSeconds() const;
    std::uint64_t frameCount() const;
    double positionMilliseconds() const;

    // Zero-based index of the most recently decoded frame; zero before first read.
    std::uint64_t currentFrameNumber() const;

    [[nodiscard]] bool seekMilliseconds(double milliseconds);

    // Configure the selected half-open media interval [start, end).
    [[nodiscard]] bool setRangeMilliseconds(double startMilliseconds,
                              double endMilliseconds);

    double rangeStartMilliseconds() const;
    double rangeEndMilliseconds() const;

private:
    [[nodiscard]] bool seekMillisecondsInternal(double milliseconds);
    [[nodiscard]] bool reopenAndSeekFrame(double framePosition);

    std::string filePath_;
    cv::VideoCapture capture_;
    double rangeStartMilliseconds_ = 0.0;
    double rangeEndMilliseconds_ = 0.0;
};

} // namespace recorded

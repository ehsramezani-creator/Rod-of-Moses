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

    bool open() override;
    bool read(framecore::RawFrame& frame) override;
    bool isOpened() const override;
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

    bool seekMilliseconds(double milliseconds);

    // Configure the selected half-open media interval [start, end).
    bool setRangeMilliseconds(double startMilliseconds,
                              double endMilliseconds);

    double rangeStartMilliseconds() const;
    double rangeEndMilliseconds() const;

private:
    bool seekMillisecondsInternal(double milliseconds);
    bool reopenAndSeekFrame(double framePosition);

    std::string filePath_;
    cv::VideoCapture capture_;
    double rangeStartMilliseconds_ = 0.0;
    double rangeEndMilliseconds_ = 0.0;
};

} // namespace recorded

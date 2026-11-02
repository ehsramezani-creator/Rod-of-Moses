#pragma once

#include "FrameSource.h"

#include <opencv2/videoio.hpp>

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

    std::string filePath() const;
    double fps() const;
    int width() const;
    int height() const;
    double durationSeconds() const;
    double positionMilliseconds() const;
    bool seekMilliseconds(double milliseconds);

    // Configure the selected segment as [startMilliseconds, endMilliseconds).
    bool setRangeMilliseconds(double startMilliseconds,
                              double endMilliseconds);
    double rangeStartMilliseconds() const;
    double rangeEndMilliseconds() const;

private:
    std::string filePath_;
    cv::VideoCapture capture_;
    double rangeStartMilliseconds_ = 0.0;
    double rangeEndMilliseconds_ = 0.0;
};

} // namespace recorded

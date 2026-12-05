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
    void setDiagnosticsContext(framecore::diagnostics::Collector* collector, std::uint64_t requestId,
                               std::uint64_t sourceGeneration) noexcept override;
    bool read(framecore::RawFrame& frame) override;
    bool isOpened() const override;
    void close() noexcept override;
    std::string name() const override;
    framecore::SourceDescriptor descriptor() const override;
    framecore::SourceLifecycleContract lifecycleContract() const override
    {
        auto contract = framecore::SourceLifecycleContract{};
        // Recorded exposes seekMilliseconds()/setRangeMilliseconds(), so seek
        // must be qualified before this backend can enter bounded lifecycle.
        contract.seek.required = true;
        return contract;
    }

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
    framecore::diagnostics::Collector* diagnosticsCollector_ = nullptr;
    std::uint64_t diagnosticsRequestId_ = 0;
    std::uint64_t diagnosticsSourceGeneration_ = 0;
};

} // namespace recorded

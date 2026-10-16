#pragma once

#include <opencv2/core/mat.hpp>

#include <chrono>
#include <string>

namespace framecore
{

// Image returned by a source before standardization.
// The source must provide an owned or otherwise valid cv::Mat until read() returns.
struct RawFrame
{
    cv::Mat image;
    std::chrono::steady_clock::time_point capturedAt{
        std::chrono::steady_clock::now()
    };
};

// All capture modules implement this interface. Implementations can wrap
// Direct capture, TightVNC, a webcam, or another future image source.
class IFrameSource
{
public:
    virtual ~IFrameSource() = default;

    IFrameSource() = default;
    IFrameSource(const IFrameSource&) = delete;
    IFrameSource& operator=(const IFrameSource&) = delete;

    virtual bool open() = 0;
    virtual bool read(RawFrame& frame) = 0;
    virtual bool isOpened() const = 0;
    virtual void close() noexcept = 0;
    virtual std::string name() const = 0;
};

} // namespace framecore

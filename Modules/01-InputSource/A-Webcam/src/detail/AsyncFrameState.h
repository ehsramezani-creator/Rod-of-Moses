#pragma once

#include <opencv2/core/mat.hpp>

#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <limits>
#include <tuple>
#include <utility>

namespace webcam_detail
{

class AsyncFrameState final
{
public:
    using Clock = std::chrono::steady_clock;

    void setFrameSize(int width, int height, int stride)
    {
        assert(width > 0 && height > 0 &&
            width <= std::numeric_limits<int>::max() / 4 &&
            stride >= width * 4);
        std::lock_guard lock(mutex_);
        if (width <= 0 || height <= 0 ||
            width > std::numeric_limits<int>::max() / 4 ||
            stride < width * 4)
        {
            width_ = 0;
            height_ = 0;
            stride_ = 0;
            return;
        }
        width_ = width;
        height_ = height;
        stride_ = stride;
    }

    [[nodiscard]] std::tuple<int, int, int> frameSize() const
    {
        std::lock_guard lock(mutex_);
        return {width_, height_, stride_};
    }

    [[nodiscard]] bool beginRead()
    {
        std::lock_guard lock(mutex_);
        if (stopping_ || readPending_ || activeCallbacks_ != 0 ||
            endOfStream_ || lastError_ < 0)
        {
            return false;
        }

        readPending_ = true;
        return true;
    }

    void failRead(std::int32_t status)
    {
        std::lock_guard lock(mutex_);
        readPending_ = false;
        if (!stopping_ && status < 0)
        {
            lastError_ = status;
            latestFrame_.release();
            frameCapturedAt_ = {};
            frameAvailable_ = false;
        }
        condition_.notify_all();
    }

    void beginCallback()
    {
        std::lock_guard lock(mutex_);
        ++activeCallbacks_;
    }

    void completeRead(
        cv::Mat frame,
        std::int32_t status,
        bool endOfStream,
        Clock::time_point capturedAt)
    {
        std::lock_guard lock(mutex_);
        readPending_ = false;

        if (!stopping_)
        {
            if (status < 0)
            {
                lastError_ = status;
                latestFrame_.release();
                frameCapturedAt_ = {};
                frameAvailable_ = false;
            }
            else if (endOfStream)
                endOfStream_ = true;
            else if (!frame.empty() && lastError_ >= 0)
            {
                latestFrame_ = std::move(frame);
                frameCapturedAt_ = capturedAt;
                frameAvailable_ = true;
            }
        }

        condition_.notify_all();
    }

    // Device/source failures can arrive independently of a pending sample.
    // Once faulted, discard any frame that must no longer be delivered.
    void completeEventStatus(std::int32_t status)
    {
        std::lock_guard lock(mutex_);
        if (!stopping_ && status < 0)
        {
            lastError_ = status;
            latestFrame_.release();
            frameCapturedAt_ = {};
            frameAvailable_ = false;
        }
        condition_.notify_all();
    }

    void completeFlush()
    {
        std::lock_guard lock(mutex_);
        assert(stopping_);
        readPending_ = false;
        flushCompleted_ = true;
        condition_.notify_all();
    }

    void endCallback()
    {
        std::lock_guard lock(mutex_);
        assert(activeCallbacks_ > 0);
        if (activeCallbacks_ > 0)
            --activeCallbacks_;
        condition_.notify_all();
    }

    [[nodiscard]] bool takeFrame(
        cv::Mat& frame,
        Clock::time_point& capturedAt)
    {
        std::lock_guard lock(mutex_);
        if (lastError_ < 0 || !frameAvailable_)
        {
            latestFrame_.release();
            frameCapturedAt_ = {};
            frameAvailable_ = false;
            return false;
        }

        frame = std::move(latestFrame_);
        capturedAt = frameCapturedAt_;
        frameCapturedAt_ = {};
        frameAvailable_ = false;
        return !frame.empty();
    }

    void beginFlush()
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        flushCompleted_ = false;
        latestFrame_.release();
        frameCapturedAt_ = {};
        frameAvailable_ = false;
        condition_.notify_all();
    }

    void stopWithoutFlush()
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        readPending_ = false;
        flushCompleted_ = true;
        latestFrame_.release();
        frameCapturedAt_ = {};
        frameAvailable_ = false;
        condition_.notify_all();
    }

    void waitForFlush()
    {
        std::unique_lock lock(mutex_);
        condition_.wait(lock, [this]
        {
            return flushCompleted_ && !readPending_ &&
                activeCallbacks_ == 0;
        });
    }

    void waitForReadAndCallbacks()
    {
        std::unique_lock lock(mutex_);
        condition_.wait(lock, [this]
        {
            return !readPending_ && activeCallbacks_ == 0;
        });
    }

    [[nodiscard]] bool canReleaseAfterFlush() const
    {
        std::lock_guard lock(mutex_);
        return flushCompleted_ && !readPending_ && activeCallbacks_ == 0;
    }

    [[nodiscard]] bool isStopping() const
    {
        std::lock_guard lock(mutex_);
        return stopping_;
    }

    [[nodiscard]] bool hasError() const
    {
        std::lock_guard lock(mutex_);
        return lastError_ < 0;
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    cv::Mat latestFrame_;
    Clock::time_point frameCapturedAt_{};
    int width_ = 0;
    int height_ = 0;
    int stride_ = 0;
    std::uint32_t activeCallbacks_ = 0;
    std::int32_t lastError_ = 0;
    bool frameAvailable_ = false;
    bool readPending_ = false;
    bool stopping_ = false;
    bool flushCompleted_ = false;
    bool endOfStream_ = false;
};

} // namespace webcam_detail

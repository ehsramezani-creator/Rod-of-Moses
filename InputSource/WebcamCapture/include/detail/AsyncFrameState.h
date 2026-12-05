#pragma once
#include <opencv2/core/mat.hpp>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <utility>
namespace webcam_detail {
class AsyncFrameState final {
public:
    using Clock = std::chrono::steady_clock;
    void setFrameSize(int width, int height) { std::lock_guard lock(mutex_); width_=width; height_=height; }
    std::pair<int,int> frameSize() const { std::lock_guard lock(mutex_); return {width_,height_}; }
    bool beginRead() {
        std::lock_guard lock(mutex_);
        if(stopping_||readPending_||activeCallbacks_!=0||endOfStream_||lastError_<0) return false;
        readPending_=true; return true;
    }
    void failRead(std::int32_t status) {
        std::lock_guard lock(mutex_); readPending_=false;
        if(!stopping_&&status<0) lastError_=status;
        condition_.notify_all();
    }
    void beginCallback() { std::lock_guard lock(mutex_); ++activeCallbacks_; }
    void completeRead(cv::Mat frame,std::int32_t status,bool endOfStream,Clock::time_point capturedAt) {
        std::lock_guard lock(mutex_); readPending_=false;
        if(!stopping_) {
            if(status<0) lastError_=status;
            else if(endOfStream) endOfStream_=true;
            else if(!frame.empty() && lastError_ >= 0) { latestFrame_=std::move(frame); frameCapturedAt_=capturedAt; frameAvailable_=true; }
        }
        condition_.notify_all();
    }
    // Media Foundation can report device/source failures independently of a
    // pending sample request. Latch failed event status and discard any frame
    // that must not be delivered after the source has faulted.
    void completeEventStatus(std::int32_t status) {
        std::lock_guard lock(mutex_);
        if(!stopping_ && status < 0) {
            lastError_=status;
            latestFrame_.release(); frameCapturedAt_={}; frameAvailable_=false;
        }
        condition_.notify_all();
    }
    void completeFlush() {
        std::lock_guard lock(mutex_); readPending_=false; flushCompleted_=true; condition_.notify_all();
    }
    void endCallback() {
        std::lock_guard lock(mutex_); if(activeCallbacks_>0) --activeCallbacks_; condition_.notify_all();
    }
    bool takeFrame(cv::Mat& frame,Clock::time_point& capturedAt) {
        std::lock_guard lock(mutex_); if(!frameAvailable_) return false;
        frame=std::move(latestFrame_); capturedAt=frameCapturedAt_; frameCapturedAt_={}; frameAvailable_=false;
        return !frame.empty();
    }
    void beginFlush() {
        std::lock_guard lock(mutex_); stopping_=true; flushCompleted_=false;
        latestFrame_.release(); frameCapturedAt_={}; frameAvailable_=false; condition_.notify_all();
    }
    void stopWithoutFlush() {
        std::lock_guard lock(mutex_); stopping_=true; readPending_=false; flushCompleted_=true;
        latestFrame_.release(); frameCapturedAt_={}; frameAvailable_=false; condition_.notify_all();
    }
    void waitForFlush() {
        std::unique_lock lock(mutex_);
        condition_.wait(lock,[this]{return flushCompleted_&&!readPending_&&activeCallbacks_==0;});
    }
    void waitForReadAndCallbacks() {
        std::unique_lock lock(mutex_);
        condition_.wait(lock,[this]{return !readPending_&&activeCallbacks_==0;});
    }
    bool canReleaseAfterFlush() const {
        std::lock_guard lock(mutex_); return flushCompleted_&&!readPending_&&activeCallbacks_==0;
    }
    bool isStopping() const { std::lock_guard lock(mutex_); return stopping_; }
    bool hasError() const { std::lock_guard lock(mutex_); return lastError_ < 0; }
private:
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    cv::Mat latestFrame_;
    Clock::time_point frameCapturedAt_{};
    int width_=0, height_=0;
    std::uint32_t activeCallbacks_=0;
    std::int32_t lastError_=0;
    bool frameAvailable_=false, readPending_=false, stopping_=false, flushCompleted_=false, endOfStream_=false;
};
} // namespace webcam_detail

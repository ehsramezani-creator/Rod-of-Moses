#pragma once
#include <opencv2/core/mat.hpp>
#include <atomic>
namespace framecore::diagnostics { class Collector; }
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <utility>
namespace webcam_detail {
class AsyncFrameState final {
public:
    using Clock = std::chrono::steady_clock;
    void setDiagnosticsContext(framecore::diagnostics::Collector* collector, std::uint64_t requestId, std::uint64_t generation) noexcept { diagnosticsCollector_.store(collector, std::memory_order_relaxed); diagnosticsRequestId_.store(requestId, std::memory_order_relaxed); diagnosticsGeneration_.store(generation, std::memory_order_relaxed); }
    framecore::diagnostics::Collector* diagnosticsCollector() const noexcept { return diagnosticsCollector_.load(std::memory_order_relaxed); }
    std::uint64_t diagnosticsRequestId() const noexcept { return diagnosticsRequestId_.load(std::memory_order_relaxed); }
    std::uint64_t diagnosticsGeneration() const noexcept { return diagnosticsGeneration_.load(std::memory_order_relaxed); }
    void setPendingDiagnosticsRequest(std::uint64_t requestId) noexcept { pendingDiagnosticsRequest_.store(requestId, std::memory_order_relaxed); }
    std::uint64_t pendingDiagnosticsRequest() const noexcept { return pendingDiagnosticsRequest_.load(std::memory_order_relaxed); }
    void setPendingReadClock(std::uint64_t ticks, std::uint64_t frequency, std::uint32_t domain) noexcept { pendingReadTicks_.store(ticks, std::memory_order_relaxed); pendingReadFrequency_.store(frequency, std::memory_order_relaxed); pendingReadDomain_.store(domain, std::memory_order_relaxed); }
    std::uint64_t pendingReadTicks() const noexcept { return pendingReadTicks_.load(std::memory_order_relaxed); }
    std::uint64_t pendingReadFrequency() const noexcept { return pendingReadFrequency_.load(std::memory_order_relaxed); }
    std::uint32_t pendingReadDomain() const noexcept { return pendingReadDomain_.load(std::memory_order_relaxed); }
    void setFlushClock(std::uint64_t ticks, std::uint64_t frequency, std::uint32_t domain) noexcept { flushTicks_.store(ticks, std::memory_order_relaxed); flushFrequency_.store(frequency, std::memory_order_relaxed); flushDomain_.store(domain, std::memory_order_relaxed); }
    std::uint64_t flushTicks() const noexcept { return flushTicks_.load(std::memory_order_relaxed); }
    std::uint64_t flushFrequency() const noexcept { return flushFrequency_.load(std::memory_order_relaxed); }
    std::uint32_t flushDomain() const noexcept { return flushDomain_.load(std::memory_order_relaxed); }
    void clearFlushClock() noexcept { flushTicks_.store(0, std::memory_order_relaxed); flushFrequency_.store(0, std::memory_order_relaxed); flushDomain_.store(0, std::memory_order_relaxed); }
    void setFrameSize(int width, int height) { std::lock_guard lock(mutex_); width_=width; height_=height; }
    std::pair<int,int> frameSize() const { std::lock_guard lock(mutex_); return {width_,height_}; }
    bool beginRead() {
        std::lock_guard lock(mutex_);
        if(stopping_||readPending_||activeCallbacks_!=0||endOfStream_||lastError_<0) return false;
        readPending_=true; return true;
    }
    void failRead(std::int32_t status) {
        std::lock_guard lock(mutex_); readPending_=false; pendingDiagnosticsRequest_.store(0, std::memory_order_relaxed);
        if(!stopping_&&status<0) lastError_=status;
        condition_.notify_all();
    }
    void beginCallback() { std::lock_guard lock(mutex_); ++activeCallbacks_; }
    void completeRead(cv::Mat frame,std::int32_t status,bool endOfStream,Clock::time_point capturedAt) {
        std::lock_guard lock(mutex_); readPending_=false; pendingDiagnosticsRequest_.store(0, std::memory_order_relaxed);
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
        std::lock_guard lock(mutex_); readPending_=false; pendingDiagnosticsRequest_.store(0, std::memory_order_relaxed); flushCompleted_=true; condition_.notify_all();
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
    std::atomic<framecore::diagnostics::Collector*> diagnosticsCollector_{nullptr};
    std::atomic<std::uint64_t> diagnosticsRequestId_{0};
    std::atomic<std::uint64_t> diagnosticsGeneration_{0};
    std::atomic<std::uint64_t> pendingDiagnosticsRequest_{0};
    std::atomic<std::uint64_t> pendingReadTicks_{0};
    std::atomic<std::uint64_t> pendingReadFrequency_{0};
    std::atomic<std::uint32_t> pendingReadDomain_{0};
    std::atomic<std::uint64_t> flushTicks_{0};
    std::atomic<std::uint64_t> flushFrequency_{0};
    std::atomic<std::uint32_t> flushDomain_{0};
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

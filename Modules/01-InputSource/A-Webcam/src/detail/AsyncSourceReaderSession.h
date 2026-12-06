#pragma once

#include "AsyncFrameState.h"

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>

namespace webcam_detail
{

// Narrow seam around the two asynchronous Source Reader operations used by
// the capture lifecycle. Production wraps IMFSourceReader; tests inject a
// deterministic implementation that can control callback completion.
class IAsyncSourceReaderOperations
{
public:
    virtual ~IAsyncSourceReaderOperations() = default;

    [[nodiscard]] virtual std::int32_t readSample() noexcept = 0;
    [[nodiscard]] virtual std::int32_t flush() noexcept = 0;
};

// Owns the operation adapter for at least as long as callbacks may still
// reference its Source Reader. A failed Flush deliberately falls back to
// waiting for the outstanding read and active callbacks; it does not claim
// bounded shutdown or release callback-owned COM state early.
class AsyncSourceReaderSession final
{
public:
    AsyncSourceReaderSession(
        std::shared_ptr<AsyncFrameState> state,
        std::unique_ptr<IAsyncSourceReaderOperations> operations) noexcept;

    ~AsyncSourceReaderSession();

    AsyncSourceReaderSession(const AsyncSourceReaderSession&) = delete;
    AsyncSourceReaderSession& operator=(const AsyncSourceReaderSession&) = delete;

    [[nodiscard]] bool start() noexcept;

    [[nodiscard]] bool read(
        cv::Mat& frame,
        AsyncFrameState::Clock::time_point& capturedAt) noexcept;

    [[nodiscard]] bool isOpened() const noexcept;
    void close() noexcept;

private:
    bool scheduleReadLocked() noexcept;

    mutable std::mutex mutex_;
    std::condition_variable closeCondition_;
    std::shared_ptr<AsyncFrameState> state_;
    std::unique_ptr<IAsyncSourceReaderOperations> operations_;
    bool closing_ = false;
    bool closed_ = false;
};

} // namespace webcam_detail

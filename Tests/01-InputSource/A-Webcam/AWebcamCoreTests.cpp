#include "detail/AsyncFrameState.h"
#include "detail/AsyncSourceReaderSession.h"

#include <cstdlib>
#include <future>
#include <thread>
#include <chrono>
#include <cstdint>
#include <memory>
#include <utility>

namespace
{
    void require(bool condition)
    {
        if (!condition)
            std::abort();
    }

    class SuccessfulOperations final
        : public webcam_detail::IAsyncSourceReaderOperations
    {
    public:
        explicit SuccessfulOperations(
            std::shared_ptr<webcam_detail::AsyncFrameState> state) noexcept
            : state_(std::move(state))
        {
        }

        [[nodiscard]] std::int32_t readSample() noexcept override
        {
            return 0;
        }

        [[nodiscard]] std::int32_t flush() noexcept override
        {
            state_->completeFlush();
            return 0;
        }

    private:
        std::shared_ptr<webcam_detail::AsyncFrameState> state_;
    };

    class FailedFlushOperations final
        : public webcam_detail::IAsyncSourceReaderOperations
    {
    public:
        explicit FailedFlushOperations(
            std::shared_ptr<webcam_detail::AsyncFrameState> state) noexcept
            : state_(std::move(state))
        {
        }

        [[nodiscard]] std::int32_t readSample() noexcept override
        {
            return 0;
        }

        [[nodiscard]] std::int32_t flush() noexcept override
        {
            state_->failRead(-1);
            return -1;
        }

    private:
        std::shared_ptr<webcam_detail::AsyncFrameState> state_;
    };

    class SignaledFlushOperations final
        : public webcam_detail::IAsyncSourceReaderOperations
    {
    public:
        SignaledFlushOperations(
            std::shared_ptr<webcam_detail::AsyncFrameState> state,
            std::promise<void>& flushSignal) noexcept
            : state_(std::move(state)),
              flushSignal_(flushSignal)
        {
        }

        [[nodiscard]] std::int32_t readSample() noexcept override
        {
            return 0;
        }

        [[nodiscard]] std::int32_t flush() noexcept override
        {
            state_->completeFlush();
            flushSignal_.set_value();
            return 0;
        }

    private:
        std::shared_ptr<webcam_detail::AsyncFrameState> state_;
        std::promise<void>& flushSignal_;
    };

    void testFrameDelivery()
    {
        webcam_detail::AsyncFrameState state;
        state.setFrameSize(2, 2, 8);
        require(state.beginRead());

        const auto capturedAt = webcam_detail::AsyncFrameState::Clock::now();
        state.beginCallback();
        cv::Mat expected(2, 2, CV_8UC3);
        state.completeRead(std::move(expected), 0, false, capturedAt);
        state.endCallback();

        cv::Mat actual;
        webcam_detail::AsyncFrameState::Clock::time_point actualTime{};
        require(state.takeFrame(actual, actualTime));
        require(actual.rows == 2);
        require(actual.cols == 2);
        require(actualTime == capturedAt);
    }

    void testFaultDiscardsPendingFrame()
    {
        webcam_detail::AsyncFrameState state;
        state.setFrameSize(2, 2, 8);
        require(state.beginRead());

        cv::Mat frame(2, 2, CV_8UC3);
        state.completeRead(
            std::move(frame), 0, false,
            webcam_detail::AsyncFrameState::Clock::now());
        state.completeEventStatus(-1);

        cv::Mat actual;
        webcam_detail::AsyncFrameState::Clock::time_point capturedAt{};
        require(!state.takeFrame(actual, capturedAt));
        require(actual.empty());
        require(capturedAt == webcam_detail::AsyncFrameState::Clock::time_point{});
        require(state.hasError());
    }

    void testSessionFlushAndClose()
    {
        auto state = std::make_shared<webcam_detail::AsyncFrameState>();
        auto operations = std::make_unique<SuccessfulOperations>(state);
        webcam_detail::AsyncSourceReaderSession session(
            state, std::move(operations));

        require(session.start());
        state->beginCallback();
        cv::Mat frame(2, 2, CV_8UC3);
        state->completeRead(
            std::move(frame), 0, false,
            webcam_detail::AsyncFrameState::Clock::now());
        state->endCallback();

        cv::Mat received;
        webcam_detail::AsyncFrameState::Clock::time_point capturedAt{};
        require(session.read(received, capturedAt));
        require(!received.empty());
        require(session.isOpened());

        session.close();
        require(!session.isOpened());
    }

    void testFlushRequiresCallbackDrain()
    {
        webcam_detail::AsyncFrameState state;
        state.beginCallback();
        state.beginFlush();
        state.completeFlush();

        require(!state.canReleaseAfterFlush());
        state.endCallback();
        require(state.canReleaseAfterFlush());
    }

    void testCloseWaitsForActiveCallback()
    {
        auto state = std::make_shared<webcam_detail::AsyncFrameState>();
        std::promise<void> flushSignal;
        auto flushStarted = flushSignal.get_future();
        auto operations = std::make_unique<SignaledFlushOperations>(
            state, flushSignal);
        webcam_detail::AsyncSourceReaderSession session(
            state, std::move(operations));

        require(session.start());
        state->beginCallback();

        std::thread closeThread([&session]
        {
            session.close();
        });

        flushStarted.wait();
        state->endCallback();
        closeThread.join();
        require(!session.isOpened());
    }

    void testFailedFlushDrainsOutstandingRead()
    {
        auto state = std::make_shared<webcam_detail::AsyncFrameState>();
        auto operations = std::make_unique<FailedFlushOperations>(state);
        webcam_detail::AsyncSourceReaderSession session(
            state, std::move(operations));

        require(session.start());
        session.close();
        require(!session.isOpened());
        require(state->isStopping());
    }
}

int main()
{
    testFrameDelivery();
    testFaultDiscardsPendingFrame();
    testSessionFlushAndClose();
    testFailedFlushDrainsOutstandingRead();
    testCloseWaitsForActiveCallback();
    testFlushRequiresCallbackDrain();
    return 0;
}

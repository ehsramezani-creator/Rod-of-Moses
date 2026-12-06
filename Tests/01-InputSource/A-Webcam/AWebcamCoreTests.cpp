#include "detail/AsyncFrameState.h"
#include "detail/AsyncSourceReaderSession.h"

#include <cstdlib>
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
        assert(state.takeFrame(actual, actualTime));
        assert(actual.rows == 2);
        assert(actual.cols == 2);
        assert(actualTime == capturedAt);
    }

    void testFaultDiscardsPendingFrame()
    {
        webcam_detail::AsyncFrameState state;
        state.setFrameSize(2, 2, 8);
        assert(state.beginRead());

        cv::Mat frame(2, 2, CV_8UC3);
        state.completeRead(
            std::move(frame), 0, false,
            webcam_detail::AsyncFrameState::Clock::now());
        state.completeEventStatus(-1);

        cv::Mat actual;
        webcam_detail::AsyncFrameState::Clock::time_point capturedAt{};
        assert(!state.takeFrame(actual, capturedAt));
        assert(actual.empty());
        assert(capturedAt == webcam_detail::AsyncFrameState::Clock::time_point{});
        assert(state.hasError());
    }

    void testSessionFlushAndClose()
    {
        auto state = std::make_shared<webcam_detail::AsyncFrameState>();
        auto operations = std::make_unique<SuccessfulOperations>(state);
        webcam_detail::AsyncSourceReaderSession session(
            state, std::move(operations));

        assert(session.start());
        state->beginCallback();
        cv::Mat frame(2, 2, CV_8UC3);
        state->completeRead(
            std::move(frame), 0, false,
            webcam_detail::AsyncFrameState::Clock::now());
        state->endCallback();

        cv::Mat received;
        webcam_detail::AsyncFrameState::Clock::time_point capturedAt{};
        assert(session.read(received, capturedAt));
        assert(!received.empty());
        assert(session.isOpened());

        session.close();
        assert(!session.isOpened());
    }

    void testFailedFlushDrainsOutstandingRead()
    {
        auto state = std::make_shared<webcam_detail::AsyncFrameState>();
        auto operations = std::make_unique<FailedFlushOperations>(state);
        webcam_detail::AsyncSourceReaderSession session(
            state, std::move(operations));

        assert(session.start());
        session.close();
        assert(!session.isOpened());
        assert(state->isStopping());
    }
}

int main()
{
    testFrameDelivery();
    testFaultDiscardsPendingFrame();
    testSessionFlushAndClose();
    testFailedFlushDrainsOutstandingRead();
    return 0;
}

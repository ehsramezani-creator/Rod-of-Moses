#include "WebcamCapture.h"
#include "WebcamFrameSource.h"
#include "WebcamPerspectiveRectifier.h"
#include "detail/AsyncFrameState.h"
#include "detail/AsyncSourceReaderCallback.h"
#include "detail/AsyncSourceReaderSession.h"

#include <opencv2/core.hpp>
#include <opencv2/core/mat.hpp>

#include <iostream>
#include <cmath>
#include <chrono>
#include <string>
#include <memory>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

namespace
{
    int failures = 0;

    void check(bool condition, const std::string& description)
    {
        if (condition)
            std::cout << "[PASS] " << description << '\n';
        else
        {
            std::cerr << "[FAIL] " << description << '\n';
            ++failures;
        }
    }

    void testWebcamPerspectiveRectifier()
    {
        constexpr std::uint32_t width = 320;
        constexpr std::uint32_t height = 240;
        cv::Mat source(static_cast<int>(height), static_cast<int>(width), CV_8UC3);
        for (int y = 0; y < source.rows; ++y)
            for (int x = 0; x < source.cols; ++x)
                source.at<cv::Vec3b>(y, x) = cv::Vec3b(
                    static_cast<unsigned char>(x % 251),
                    static_cast<unsigned char>(y % 251),
                    static_cast<unsigned char>((x + y) % 251));

        framecore::WebcamPerspectiveCalibrationV1 identity;
        identity.sourceWidth = width;
        identity.sourceHeight = height;
        identity.revision = 1;
        identity.corners = {0.0, 0.0, static_cast<double>(width), 0.0,
                            static_cast<double>(width), static_cast<double>(height),
                            0.0, static_cast<double>(height)};
        framecore::WebcamPerspectiveRectifier identityRectifier(identity);
        check(identityRectifier.prepare(width, height),
              "Full-frame four-corner calibration prepares an identity rectifier");
        cv::Mat identityOutput;
        check(identityRectifier.rectify(source, identityOutput),
              "Identity perspective rectifier produces an output frame");
        check(identityOutput.size() == source.size() &&
              cv::norm(identityOutput, source, cv::NORM_INF) == 0.0,
              "Identity calibration preserves every source pixel");

        framecore::WebcamPerspectiveCalibrationV1 skewed;
        skewed.sourceWidth = width;
        skewed.sourceHeight = height;
        skewed.revision = 2;
        skewed.corners = {40.0, 30.0, 280.0, 20.0,
                          300.0, 210.0, 20.0, 220.0};
        framecore::WebcamPerspectiveRectifier rectifier(skewed);
        check(rectifier.prepare(width, height),
              "Skewed convex four-corner calibration prepares a perspective transform");
        cv::Mat rectified;
        check(rectifier.rectify(source, rectified) &&
              rectified.size() == source.size() && rectified.type() == source.type(),
              "Perspective correction returns a same-sized image");

        const auto& matrix = rectifier.rectifiedToSource();
        const double outputCorners[4][2] = {
            {0.0, 0.0}, {static_cast<double>(width), 0.0},
            {static_cast<double>(width), static_cast<double>(height)},
            {0.0, static_cast<double>(height)}
        };
        bool cornersMapBack = true;
        for (std::size_t i = 0; i < 4; ++i)
        {
            const double x = outputCorners[i][0];
            const double y = outputCorners[i][1];
            const double denominator = matrix[6] * x + matrix[7] * y + matrix[8];
            const double mappedX = (matrix[0] * x + matrix[1] * y + matrix[2]) / denominator;
            const double mappedY = (matrix[3] * x + matrix[4] * y + matrix[5]) / denominator;
            cornersMapBack = cornersMapBack &&
                std::abs(mappedX - skewed.corners[i * 2]) < 1.0e-4 &&
                std::abs(mappedY - skewed.corners[i * 2 + 1]) < 1.0e-4;
        }
        check(cornersMapBack,
              "Rectified-frame pixel-edge corners map back to the selected camera quadrilateral");

        auto invalid = skewed;
        invalid.corners = {40.0, 30.0, 300.0, 210.0,
                           280.0, 20.0, 20.0, 220.0};
        framecore::WebcamPerspectiveRectifier invalidRectifier(invalid);
        check(!invalidRectifier.prepare(width, height),
              "Crossed four-corner calibration is rejected");
    }

    void testAsyncFrameState()
    {
        using webcam_detail::AsyncFrameState;
        AsyncFrameState state;
        state.setFrameSize(640, 480);
        const auto dimensions = state.frameSize();
        check(dimensions.first == 640 && dimensions.second == 480,
              "Async callback state retains configured frame dimensions");
        check(state.beginRead(), "Async state admits the first outstanding read");
        check(!state.beginRead(), "Async state rejects a second outstanding read");
        const auto capturedAt = AsyncFrameState::Clock::now();
        cv::Mat sample(2, 2, CV_8UC3, cv::Scalar(10, 20, 30));
        state.beginCallback();
        state.completeRead(sample.clone(), 0, false, capturedAt);
        check(!state.beginRead(), "Next read waits until callback quiescence");
        state.endCallback();
        check(state.beginRead(), "Next read is admitted after callback completion");
        state.failRead(-1);
        check(!state.beginRead(), "Immediate Source Reader error stops resubmission");
        cv::Mat delivered;
        AsyncFrameState::Clock::time_point deliveredAt{};
        check(state.takeFrame(delivered, deliveredAt), "Completed callback frame reaches consumer");
        check(!delivered.empty() && deliveredAt == capturedAt,
              "Mailbox preserves callback-arrival timestamp");
        check(!state.takeFrame(delivered, deliveredAt), "Mailbox frame is consumed only once");

        AsyncFrameState stopping;
        check(stopping.beginRead(), "New source state admits its initial read");
        stopping.beginCallback();
        stopping.beginFlush();
        stopping.completeRead(cv::Mat(2, 2, CV_8UC3), 0, false,
                              AsyncFrameState::Clock::now());
        stopping.completeFlush();
        check(!stopping.canReleaseAfterFlush(),
              "Flush acknowledgement alone does not release active callback state");
        stopping.endCallback();
        check(stopping.canReleaseAfterFlush(),
              "Flush plus callback quiescence permits owner-thread release");
        check(!stopping.beginRead(), "Stopping state rejects new read requests");
        check(!stopping.takeFrame(delivered, deliveredAt),
              "Frame completing during stop is not published");

        AsyncFrameState replacement;
        replacement.beginCallback();
        replacement.completeRead(
            cv::Mat(1, 1, CV_8UC3, cv::Scalar(1, 2, 3)),
            0, false, capturedAt);
        replacement.endCallback();
        check(replacement.takeFrame(delivered, deliveredAt) &&
              delivered.rows == 1 && delivered.cols == 1,
              "Replacement source owns an independent callback mailbox");
    }

    void testAsyncMediaEventFailure()
    {
        using webcam_detail::AsyncFrameState;

        AsyncFrameState healthy;
        healthy.beginCallback();
        healthy.completeEventStatus(0);
        healthy.endCallback();
        check(!healthy.hasError() && healthy.beginRead(),
              "Successful Media Foundation event status keeps the reader usable");
        healthy.failRead(-1);

        AsyncFrameState failedDuringRead;
        check(failedDuringRead.beginRead(),
              "Reader has one outstanding request before a media event failure");
        failedDuringRead.beginCallback(); // OnReadSample is still active.
        failedDuringRead.beginCallback(); // OnEvent may overlap it.
        failedDuringRead.completeEventStatus(-1);
        failedDuringRead.endCallback();
        failedDuringRead.completeRead(
            cv::Mat(2, 2, CV_8UC3, cv::Scalar(10, 20, 30)),
            0, false, AsyncFrameState::Clock::now());
        failedDuringRead.endCallback();

        cv::Mat delivered;
        AsyncFrameState::Clock::time_point deliveredAt{};
        check(failedDuringRead.hasError(),
              "Failed Media Foundation event status is latched in the source state");
        check(!failedDuringRead.beginRead(),
              "A failed media event prevents another Source Reader request");
        check(!failedDuringRead.takeFrame(delivered, deliveredAt),
              "A successful sample callback cannot publish after a fatal media event");

        AsyncFrameState queuedFrame;
        queuedFrame.beginRead();
        queuedFrame.beginCallback();
        queuedFrame.completeRead(
            cv::Mat(2, 2, CV_8UC3, cv::Scalar(1, 2, 3)),
            0, false, AsyncFrameState::Clock::now());
        queuedFrame.endCallback();
        queuedFrame.beginCallback();
        queuedFrame.completeEventStatus(-1);
        queuedFrame.endCallback();
        check(!queuedFrame.takeFrame(delivered, deliveredAt),
              "A fatal media event discards a frame already waiting in the mailbox");
    }


    class FakeSourceReaderOperations final
        : public webcam_detail::IAsyncSourceReaderOperations
    {
    public:
        FakeSourceReaderOperations(
            std::shared_ptr<webcam_detail::AsyncFrameState> state,
            std::shared_ptr<std::atomic<bool>> destroyed,
            std::int32_t readStatus = 0,
            std::int32_t flushStatus = 0,
            bool acknowledgeFlush = false)
            : state_(std::move(state)),
              destroyed_(std::move(destroyed)),
              readStatus_(readStatus),
              flushStatus_(flushStatus),
              acknowledgeFlush_(acknowledgeFlush)
        {
        }

        ~FakeSourceReaderOperations() override
        {
            destroyed_->store(true, std::memory_order_release);
        }

        std::int32_t readSample() noexcept override
        {
            ++readCalls;
            return readStatus_;
        }

        std::int32_t flush() noexcept override
        {
            ++flushCalls;
            {
                std::lock_guard lock(mutex_);
                flushCalled_ = true;
            }
            condition_.notify_all();

            if (acknowledgeFlush_)
            {
                state_->beginCallback();
                state_->completeFlush();
                state_->endCallback();
            }
            return flushStatus_;
        }

        bool waitForFlushCall()
        {
            std::unique_lock lock(mutex_);
            return condition_.wait_for(
                lock, std::chrono::seconds(2),
                [this] { return flushCalled_; });
        }

        std::atomic<int> readCalls{0};
        std::atomic<int> flushCalls{0};

    private:
        std::shared_ptr<webcam_detail::AsyncFrameState> state_;
        std::shared_ptr<std::atomic<bool>> destroyed_;
        const std::int32_t readStatus_;
        const std::int32_t flushStatus_;
        const bool acknowledgeFlush_;
        std::mutex mutex_;
        std::condition_variable condition_;
        bool flushCalled_ = false;
    };

    void testInjectableSourceReaderSession()
    {
        using webcam_detail::AsyncFrameState;
        using webcam_detail::AsyncSourceReaderSession;

        auto state = std::make_shared<AsyncFrameState>();
        auto destroyed = std::make_shared<std::atomic<bool>>(false);
        auto operations = std::make_unique<FakeSourceReaderOperations>(
            state, destroyed, 0, 0, true);
        auto* const observer = operations.get();
        AsyncSourceReaderSession session(state, std::move(operations));

        check(session.start(), "Source Reader session schedules its initial request");
        check(observer->readCalls.load() == 1,
              "Source Reader session issues exactly one initial read");
        check(session.isOpened(), "Source Reader session reports its healthy state");

        cv::Mat delivered;
        AsyncFrameState::Clock::time_point deliveredAt{};
        check(!session.read(delivered, deliveredAt) &&
              observer->readCalls.load() == 1,
              "A pending request prevents duplicate Source Reader scheduling");

        const auto capturedAt = AsyncFrameState::Clock::now();
        state->beginCallback();
        state->completeRead(
            cv::Mat(2, 3, CV_8UC3), 0, false, capturedAt);
        state->endCallback();

        check(session.read(delivered, deliveredAt),
              "Completed Source Reader callback publishes one frame");
        check(delivered.rows == 2 && delivered.cols == 3 &&
              deliveredAt == capturedAt,
              "Session preserves callback frame and arrival timestamp");
        check(observer->readCalls.load() == 2,
              "Consuming a frame schedules at most one next read");
        session.close();
        check(destroyed->load(std::memory_order_acquire),
              "Session releases its reader adapter after callback quiescence");
        check(!session.isOpened(), "Closed Source Reader session rejects further use");
    }

    void testSourceReaderFlushFailureKeepsCallbackOwnerAlive()
    {
        using webcam_detail::AsyncFrameState;
        using webcam_detail::AsyncSourceReaderSession;

        auto state = std::make_shared<AsyncFrameState>();
        auto destroyed = std::make_shared<std::atomic<bool>>(false);
        auto operations = std::make_unique<FakeSourceReaderOperations>(
            state, destroyed, 0, -1, false);
        auto* const observer = operations.get();
        AsyncSourceReaderSession session(state, std::move(operations));
        check(session.start(), "Flush-failure fixture has one pending read");

        std::thread closer([&session] { session.close(); });
        const bool flushCalled = observer->waitForFlushCall();
        check(flushCalled, "Close reaches the injected failing Flush operation");
        check(!destroyed->load(std::memory_order_acquire),
              "Failed Flush does not release the reader adapter while a read is pending");

        state->beginCallback();
        state->completeRead(
            cv::Mat{}, 0, false, AsyncFrameState::Clock::now());
        state->endCallback();
        closer.join();

        check(destroyed->load(std::memory_order_acquire),
              "Failed Flush releases the adapter only after read/callback quiescence");
        check(!session.isOpened(),
              "Session remains closed after the failed-Flush teardown path");
    }

    void testSourceReaderFlushWaitsForAcknowledgementAndCallbacks()
    {
        using webcam_detail::AsyncFrameState;
        using webcam_detail::AsyncSourceReaderSession;

        auto state = std::make_shared<AsyncFrameState>();
        auto destroyed = std::make_shared<std::atomic<bool>>(false);
        auto operations = std::make_unique<FakeSourceReaderOperations>(
            state, destroyed, 0, 0, false);
        auto* const observer = operations.get();
        AsyncSourceReaderSession session(state, std::move(operations));
        check(session.start(), "Flush-acknowledgement fixture has one pending read");

        std::thread closer([&session] { session.close(); });
        const bool flushCalled = observer->waitForFlushCall();
        check(flushCalled, "Close reaches the injected successful Flush operation");
        check(!destroyed->load(std::memory_order_acquire),
              "Successful Flush does not release the adapter before OnFlush acknowledgement");

        state->beginCallback();
        state->completeFlush();
        check(!destroyed->load(std::memory_order_acquire),
              "Flush acknowledgement alone does not release an active callback owner");
        state->endCallback();
        closer.join();

        check(destroyed->load(std::memory_order_acquire),
              "Successful Flush releases the adapter after acknowledgement and callback quiescence");
    }

    void testSourceReaderReadSubmissionFailure()
    {
        using webcam_detail::AsyncFrameState;
        using webcam_detail::AsyncSourceReaderSession;

        auto state = std::make_shared<AsyncFrameState>();
        auto destroyed = std::make_shared<std::atomic<bool>>(false);
        auto operations = std::make_unique<FakeSourceReaderOperations>(
            state, destroyed, -1, 0, true);
        AsyncSourceReaderSession session(state, std::move(operations));

        check(!session.start(),
              "Immediate Source Reader request failure is returned to the caller");
        check(state->hasError() && !session.isOpened(),
              "Immediate request failure faults the session and prevents further reads");
        session.close();
        check(destroyed->load(std::memory_order_acquire),
              "Faulted session still performs callback-safe teardown");
    }

    void testSourceReaderSessionReconnectIsolation()
    {
        using webcam_detail::AsyncFrameState;
        using webcam_detail::AsyncSourceReaderSession;

        auto firstState = std::make_shared<AsyncFrameState>();
        auto firstDestroyed = std::make_shared<std::atomic<bool>>(false);
        auto firstOperations = std::make_unique<FakeSourceReaderOperations>(
            firstState, firstDestroyed, 0, 0, true);
        AsyncSourceReaderSession first(firstState, std::move(firstOperations));
        check(first.start(), "First session starts before reconnect");
        first.close();

        auto secondState = std::make_shared<AsyncFrameState>();
        auto secondDestroyed = std::make_shared<std::atomic<bool>>(false);
        auto secondOperations = std::make_unique<FakeSourceReaderOperations>(
            secondState, secondDestroyed, 0, 0, true);
        AsyncSourceReaderSession second(secondState, std::move(secondOperations));
        check(second.start(), "Replacement session starts independently");
        check(!first.isOpened() && second.isOpened(),
              "Reconnect does not reuse the previous session state");
        second.close();
    }

#ifdef _WIN32
    class CallbackOwningFakeSourceReaderOperations final
        : public webcam_detail::IAsyncSourceReaderOperations
    {
    public:
        CallbackOwningFakeSourceReaderOperations(
            IMFSourceReaderCallback* callback,
            std::shared_ptr<std::atomic<bool>> destroyed,
            std::int32_t flushStatus)
            : callback_(callback),
              destroyed_(std::move(destroyed)),
              flushStatus_(flushStatus)
        {
            if (callback_)
                callback_->AddRef();
        }

        ~CallbackOwningFakeSourceReaderOperations() override
        {
            if (callback_)
            {
                callback_->Release();
                callback_ = nullptr;
            }
            destroyed_->store(true, std::memory_order_release);
        }

        std::int32_t readSample() noexcept override
        {
            return callback_ ? static_cast<std::int32_t>(S_OK)
                             : static_cast<std::int32_t>(E_POINTER);
        }

        std::int32_t flush() noexcept override
        {
            {
                std::lock_guard lock(mutex_);
                flushCalled_ = true;
            }
            condition_.notify_all();
            return flushStatus_;
        }

        bool waitForFlushCall()
        {
            std::unique_lock lock(mutex_);
            return condition_.wait_for(
                lock, std::chrono::seconds(2),
                [this] { return flushCalled_; });
        }

        void deliverReadCallback()
        {
            if (callback_)
            {
                callback_->AddRef();
                callback_->OnReadSample(
                    S_OK, MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                    0, 0, nullptr);
                callback_->Release();
            }
        }

        void deliverFlushCallback()
        {
            if (callback_)
            {
                callback_->AddRef();
                callback_->OnFlush(MF_SOURCE_READER_ALL_STREAMS);
                callback_->Release();
            }
        }

    private:
        IMFSourceReaderCallback* callback_ = nullptr;
        std::shared_ptr<std::atomic<bool>> destroyed_;
        const std::int32_t flushStatus_;
        std::mutex mutex_;
        std::condition_variable condition_;
        bool flushCalled_ = false;
    };
#endif

#ifdef _WIN32
    void testMediaFoundationSourceReaderCallbackEvents()
    {
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool ownsCom = comResult == S_OK || comResult == S_FALSE;
        if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE)
        {
            check(false, "COM initializes for Media Foundation callback tests");
            return;
        }

        const HRESULT startupResult = MFStartup(MF_VERSION, MFSTARTUP_FULL);
        check(SUCCEEDED(startupResult), "Media Foundation starts for callback tests");
        if (FAILED(startupResult))
        {
            if (ownsCom) CoUninitialize();
            return;
        }

        const auto verifyEvent = [](MediaEventType eventType,
                                    HRESULT eventStatus,
                                    bool expectedFatal,
                                    const std::string& description)
        {
            auto state = std::make_shared<webcam_detail::AsyncFrameState>();
            IMFSourceReaderCallback* callback =
                webcam_detail::createAsyncSourceReaderCallback(state);
            check(callback != nullptr, description + ": callback factory succeeds");
            if (!callback)
                return;

            IMFSourceReaderCallback* queriedCallback = nullptr;
            const HRESULT queryResult = callback->QueryInterface(
                __uuidof(IMFSourceReaderCallback),
                reinterpret_cast<void**>(&queriedCallback));
            check(SUCCEEDED(queryResult) && queriedCallback != nullptr,
                  description + ": QueryInterface retains a callback reference");
            if (queriedCallback)
                queriedCallback->Release();

            IMFMediaEvent* event = nullptr;
            const HRESULT createResult = MFCreateMediaEvent(
                eventType, GUID_NULL, eventStatus, nullptr, &event);
            check(SUCCEEDED(createResult) && event != nullptr,
                  description + ": real IMFMediaEvent is created");
            if (SUCCEEDED(createResult) && event)
            {
                check(callback->OnEvent(MF_SOURCE_READER_FIRST_VIDEO_STREAM, event) == S_OK,
                      description + ": COM callback returns successfully");
                check(state->hasError() == expectedFatal,
                      description + ": event classification reaches callback state");
            }
            if (event)
                event->Release();
            callback->Release();
        };

        verifyEvent(MEError, E_ACCESSDENIED, true,
                    "MEError is treated as a terminal source failure");
        verifyEvent(MENonFatalError, E_FAIL, false,
                    "MENonFatalError remains recoverable");
        verifyEvent(MEVideoCaptureDeviceRemoved, S_OK, true,
                    "Device-removed event is terminal even with a success status");
        verifyEvent(MEVideoCaptureDevicePreempted, S_OK, true,
                    "Device-preempted event is terminal even with a success status");
        verifyEvent(MEUnknown, E_FAIL, false,
                    "Unrelated event types are not promoted to terminal failures");

        auto nullEventState = std::make_shared<webcam_detail::AsyncFrameState>();
        IMFSourceReaderCallback* nullEventCallback =
            webcam_detail::createAsyncSourceReaderCallback(nullEventState);
        check(nullEventCallback != nullptr, "Callback factory creates null-event test callback");
        if (nullEventCallback)
        {
            nullEventCallback->OnEvent(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr);
            check(nullEventState->hasError(),
                  "Null media event fails closed in the callback state");
            nullEventCallback->Release();
        }

        // Exercise the real COM callback's sample and Flush paths as well
        // as the event path above. These calls test callback semantics, not
        // Media Foundation's internal reader scheduling implementation.
        auto sampleState = std::make_shared<webcam_detail::AsyncFrameState>();
        IMFSourceReaderCallback* sampleCallback =
            webcam_detail::createAsyncSourceReaderCallback(sampleState);
        check(sampleCallback != nullptr,
              "Callback factory creates a sample-callback test instance");
        if (sampleCallback)
        {
            check(sampleState->beginRead(),
                  "Sample callback fixture admits one pending request");
            check(sampleCallback->OnReadSample(
                      S_OK, MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                      0, 0, nullptr) == S_OK,
                  "Actual COM OnReadSample callback completes successfully");
            check(sampleState->beginRead(),
                  "OnReadSample completion clears the outstanding request");
            sampleState->failRead(E_FAIL);

            sampleState->beginRead();
            sampleState->beginFlush();
            check(sampleCallback->OnFlush(
                      MF_SOURCE_READER_ALL_STREAMS) == S_OK,
                  "Actual COM OnFlush callback acknowledges the flush");
            check(sampleState->canReleaseAfterFlush(),
                  "OnFlush plus callback quiescence permits session release");
            sampleCallback->Release();
        }

        auto interleavedState =
            std::make_shared<webcam_detail::AsyncFrameState>();
        IMFSourceReaderCallback* interleavedCallback =
            webcam_detail::createAsyncSourceReaderCallback(interleavedState);
        check(interleavedCallback != nullptr,
              "Callback factory creates an interleaving test instance");
        if (interleavedCallback)
        {
            interleavedState->beginRead();
            IMFMediaEvent* fatalEvent = nullptr;
            const HRESULT eventCreate = MFCreateMediaEvent(
                MEError, GUID_NULL, E_FAIL, nullptr, &fatalEvent);
            check(SUCCEEDED(eventCreate) && fatalEvent != nullptr,
                  "Fatal event fixture is created for callback interleaving");
            if (SUCCEEDED(eventCreate) && fatalEvent)
            {
                interleavedCallback->OnEvent(
                    MF_SOURCE_READER_FIRST_VIDEO_STREAM, fatalEvent);
                interleavedCallback->OnReadSample(
                    S_OK, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, 0, nullptr);
                cv::Mat ignored;
                webcam_detail::AsyncFrameState::Clock::time_point ignoredAt{};
                check(interleavedState->hasError() &&
                      !interleavedState->beginRead() &&
                      !interleavedState->takeFrame(ignored, ignoredAt),
                      "Fatal OnEvent remains authoritative over a later successful OnReadSample");
                fatalEvent->Release();
            }
            interleavedCallback->Release();
        }

        // The injected reader adapter retains the real COM callback
        // reference until the session has observed callback quiescence.
        {
            auto ownerState =
                std::make_shared<webcam_detail::AsyncFrameState>();
            auto ownerDestroyed =
                std::make_shared<std::atomic<bool>>(false);
            IMFSourceReaderCallback* ownedCallback =
                webcam_detail::createAsyncSourceReaderCallback(ownerState);
            check(ownedCallback != nullptr,
                  "COM callback is created for injected reader ownership test");
            if (ownedCallback)
            {
                auto ownerOperations =
                    std::make_unique<CallbackOwningFakeSourceReaderOperations>(
                        ownedCallback, ownerDestroyed, E_FAIL);
                auto* const ownerObserver = ownerOperations.get();
                ownedCallback->Release(); // The fake reader now owns its reference.

                webcam_detail::AsyncSourceReaderSession ownerSession(
                    ownerState, std::move(ownerOperations));
                check(ownerSession.start(),
                      "Injected reader accepts the initial asynchronous request");
                std::thread ownerCloser(
                    [&ownerSession] { ownerSession.close(); });
                const bool ownerFlushCalled = ownerObserver->waitForFlushCall();
                check(ownerFlushCalled,
                      "Injected reader receives Flush during session close");
                check(!ownerDestroyed->load(std::memory_order_acquire),
                      "Injected reader retains the COM callback while read is pending");
                ownerObserver->deliverReadCallback();
                ownerCloser.join();
                check(ownerDestroyed->load(std::memory_order_acquire),
                      "Failed Flush releases the reader and callback only after OnReadSample");
            }
        }

        {
            auto ownerState =
                std::make_shared<webcam_detail::AsyncFrameState>();
            auto ownerDestroyed =
                std::make_shared<std::atomic<bool>>(false);
            IMFSourceReaderCallback* ownedCallback =
                webcam_detail::createAsyncSourceReaderCallback(ownerState);
            check(ownedCallback != nullptr,
                  "COM callback is created for successful Flush ownership test");
            if (ownedCallback)
            {
                auto ownerOperations =
                    std::make_unique<CallbackOwningFakeSourceReaderOperations>(
                        ownedCallback, ownerDestroyed, S_OK);
                auto* const ownerObserver = ownerOperations.get();
                ownedCallback->Release();

                webcam_detail::AsyncSourceReaderSession ownerSession(
                    ownerState, std::move(ownerOperations));
                check(ownerSession.start(),
                      "Successful-Flush fixture accepts its initial request");
                std::thread ownerCloser(
                    [&ownerSession] { ownerSession.close(); });
                const bool ownerFlushCalled = ownerObserver->waitForFlushCall();
                check(ownerFlushCalled,
                      "Successful-Flush fixture reaches the injected Flush");
                check(!ownerDestroyed->load(std::memory_order_acquire),
                      "Successful Flush still retains callback ownership before OnFlush");
                ownerObserver->deliverFlushCallback();
                ownerCloser.join();
                check(ownerDestroyed->load(std::memory_order_acquire),
                      "Successful Flush releases the callback owner after OnFlush");
            }
        }

        MFShutdown();
        if (ownsCom) CoUninitialize();
    }
#endif

}

int main()
{
    std::cout << "=== WebcamCapture Unit Tests ===\n\n";
    testWebcamPerspectiveRectifier();
    testAsyncFrameState();
    testAsyncMediaEventFailure();
    testInjectableSourceReaderSession();
    testSourceReaderFlushFailureKeepsCallbackOwnerAlive();
    testSourceReaderFlushWaitsForAcknowledgementAndCallbacks();
    testSourceReaderSessionReconnectIsolation();
    testSourceReaderReadSubmissionFailure();
#ifdef _WIN32
    testMediaFoundationSourceReaderCallbackEvents();
#endif

    WebcamCapture camera;
    check(!camera.isOpened(), "Camera is initially closed");

    cv::Mat frame(2, 2, CV_8UC3);
    check(!camera.read(frame), "Reading before opening fails");
    check(frame.empty(), "Frame is empty after failed read");
    check(!camera.open(-1), "Opening a negative camera index fails");
    check(!camera.isOpened(), "Camera remains closed after failed open");
    check(camera.getCameraIndex() == -1, "Camera index resets after failed open");
    check(camera.getBackend() == cv::CAP_ANY, "Backend resets after failed open");

    camera.release();
    check(!camera.isOpened(), "Camera remains closed after release");
    camera.release();
    check(!camera.isOpened(), "Repeated release is safe");

    frame.create(2, 2, CV_8UC3);
    check(!camera.read(frame), "Reading after release fails");
    check(frame.empty(), "Frame is empty after reading following release");

    const auto zeroLimitCameras = WebcamCapture::discover(0);
    check(zeroLimitCameras.empty(),
          "Camera discovery with a zero limit returns an empty list");

    const auto negativeLimitCameras = WebcamCapture::discover(-1);
    check(negativeLimitCameras.empty(),
          "Camera discovery with a negative limit returns an empty list");

    // Discovery is a refresh operation: repeated calls must remain safe.
    // A machine without cameras may legitimately return an empty list.
    const auto firstDiscovery = WebcamCapture::discover(10);
    const auto refreshedDiscovery = WebcamCapture::discover(10);
    check(firstDiscovery.size() <= 10 && refreshedDiscovery.size() <= 10,
          "Repeated camera discovery respects the requested device limit");

#ifdef _WIN32
    bool discoveredDevicesHaveStableIdentity = true;
    for (const auto& device : refreshedDiscovery)
    {
        if (device.symbolicLink.empty() || device.displayName.empty())
        {
            discoveredDevicesHaveStableIdentity = false;
            break;
        }
    }
    check(discoveredDevicesHaveStableIdentity,
          "Discovered Windows cameras expose a name and stable symbolic link");
#endif

    WebcamCapture::CameraInfo cameraInfo;
    cameraInfo.index = 3;
    cameraInfo.backendName = "TestBackend";

    framecore::WebcamFrameSource source(cameraInfo);
    const auto descriptor = source.descriptor();

    check(descriptor.displayName == "WEBCam",
          "Webcam descriptor provides a fallback display name");
    check(descriptor.sourceKind == framecore::SourceKind::Camera,
          "Webcam descriptor identifies the source as a camera");
    check(descriptor.backendId == "TestBackend",
          "Webcam descriptor reports the capture backend");
    check(descriptor.sourceId.empty() && !descriptor.identityStable,
          "Transient OpenCV indices are not reported as stable device IDs");

    WebcamCapture::CameraInfo identifiedCamera;
    identifiedCamera.index = 0;
    identifiedCamera.backendName = "Media Foundation";
    identifiedCamera.displayName = "Example USB Camera";
    identifiedCamera.symbolicLink =
        R"(\\?\usb#vid_1234&pid_5678#example#{camera-interface})";

    framecore::WebcamFrameSource identifiedSource(identifiedCamera);
    const auto identifiedDescriptor = identifiedSource.descriptor();

    check(identifiedDescriptor.displayName == "Example USB Camera",
          "Provider camera name is exposed in the source descriptor");
    check(identifiedDescriptor.sourceId == identifiedCamera.symbolicLink,
          "Provider-issued camera identity is exposed as source ID");
    check(identifiedDescriptor.identityStable,
          "Provider-issued camera identity is marked stable");
    check(identifiedDescriptor.connectionKind == framecore::ConnectionKind::LocalDevice,
          "Camera descriptor identifies a local device connection");

    framecore::RawFrame reusedFrame;
    reusedFrame.mediaTimestamp = framecore::MediaTimestamp{
        std::chrono::milliseconds(500),
        framecore::MediaTimestampClockDomain::MediaTimeline};
    check(!identifiedSource.read(reusedFrame),
          "Closed webcam source does not produce a frame");
    check(!reusedFrame.mediaTimestamp.has_value(),
          "Live webcam read clears any stale media timestamp");

    std::cout << "\nFailures: " << failures << '\n';
    return failures == 0 ? 0 : 1;
}

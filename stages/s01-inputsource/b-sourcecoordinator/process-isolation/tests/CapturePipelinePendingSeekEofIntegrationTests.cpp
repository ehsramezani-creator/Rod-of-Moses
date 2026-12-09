#include "CapturePipeline.h"

#ifdef _WIN32

#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <utility>

namespace
{
struct SharedState final
{
    std::atomic<bool> readCompleted{false};
    std::atomic<bool> seekStartedAfterEof{false};
    std::atomic<int> seekCalls{0};
};

class EofDuringReadSession final : public inputsource::CaptureWorkerSession
{
public:
    explicit EofDuringReadSession(std::shared_ptr<SharedState> state)
        : state_(std::move(state))
    {
    }

    bool startAndOpen(captureipc::SourceConfiguration, Completion completion) override
    {
        if (open_ || busy_)
            return false;

        open_ = true;
        QTimer::singleShot(0, this, [completion = std::move(completion)]() mutable
        {
            Outcome outcome;
            outcome.succeeded = true;
            OpenInfo info;
            info.width = 64;
            info.height = 48;
            info.frameCount = 1;
            info.fps = 30.0;
            info.durationNanoseconds = 33333333;
            info.sourceGeneration = 93;
            outcome.openInfo = info;
            completion(std::move(outcome));
        });
        return true;
    }

    bool read(Completion completion) override
    {
        if (!open_ || busy_)
            return false;

        busy_ = true;
        QTimer::singleShot(20, this, [this, completion = std::move(completion)]() mutable
        {
            busy_ = false;
            state_->readCompleted.store(true, std::memory_order_release);
            Outcome outcome;
            // EOF is a distinct non-success outcome, matching the worker adapter.
            outcome.endOfStream = true;
            completion(std::move(outcome));
        });
        return true;
    }

    bool seek(std::uint64_t, std::uint64_t, std::uint64_t,
              Completion completion) override
    {
        if (!open_ || busy_)
            return false;

        state_->seekCalls.fetch_add(1, std::memory_order_relaxed);
        state_->seekStartedAfterEof.store(
            state_->readCompleted.load(std::memory_order_acquire),
            std::memory_order_release);
        busy_ = true;
        QTimer::singleShot(0, this, [this, completion = std::move(completion)]() mutable
        {
            busy_ = false;
            Outcome outcome;
            outcome.succeeded = true;
            completion(std::move(outcome));
        });
        return true;
    }

    bool shutdown(Completion completion = {}) override
    {
        QTimer::singleShot(0, this, [this, completion = std::move(completion)]() mutable
        {
            open_ = false;
            Outcome outcome;
            outcome.succeeded = true;
            if (completion)
                completion(std::move(outcome));
        });
        return true;
    }

    bool isBusy() const noexcept override { return busy_; }
    bool isOpen() const noexcept override { return open_; }

private:
    std::shared_ptr<SharedState> state_;
    bool open_ = false;
    bool busy_ = false;
};
}

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QThread pipelineThread;
    QEventLoop loop;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    watchdog.setInterval(10000);

    auto shared = std::make_shared<SharedState>();
    bool opened = false;
    bool seekCompleted = false;
    bool endOfStreamPublished = false;
    bool shutdownComplete = false;
    bool callbackAffinity = true;
    std::string failure;
    inputsource::CapturePipeline* pipeline = nullptr;

    auto sessionFactory = [shared]() -> std::unique_ptr<inputsource::CaptureWorkerSession>
    {
        return std::make_unique<EofDuringReadSession>(shared);
    };

    pipeline = new inputsource::CapturePipeline(
        &application,
        [&](inputsource::CapturePipeline::Event event)
        {
            callbackAffinity = callbackAffinity &&
                QThread::currentThread() == application.thread();

            switch (event.type)
            {
            case inputsource::CapturePipeline::EventType::Opened:
                opened = event.openInfo.sourceGeneration == 93 &&
                    event.sourceDescriptor.sourceGeneration == 93;
                // Both commands are queued in order. The Read remains in flight
                // when Seek is accepted and coalesced as the pending target.
                pipeline->requestFrame();
                pipeline->seek(250000000, 0, 1000000000, false);
                break;

            case inputsource::CapturePipeline::EventType::SeekCompleted:
                seekCompleted =
                    event.seekTargetNanoseconds == 250000000 &&
                    event.seekRangeStartNanoseconds == 0 &&
                    event.seekRangeEndNanoseconds == 1000000000;
                if (!seekCompleted && failure.empty())
                    failure = "SeekCompleted did not preserve the pending target/range";
                pipeline->shutdown();
                break;

            case inputsource::CapturePipeline::EventType::EndOfStream:
                endOfStreamPublished = true;
                if (failure.empty())
                    failure = "in-flight EOF was published before the pending Seek executed";
                pipeline->shutdown();
                break;

            case inputsource::CapturePipeline::EventType::Error:
            case inputsource::CapturePipeline::EventType::ShutdownFailed:
                if (failure.empty())
                    failure = event.message.toStdString();
                pipelineThread.quit();
                loop.quit();
                break;

            case inputsource::CapturePipeline::EventType::ShutdownComplete:
                shutdownComplete = true;
                pipelineThread.quit();
                loop.quit();
                break;

            case inputsource::CapturePipeline::EventType::Frame:
                if (failure.empty())
                    failure = "EOF fixture unexpectedly produced a frame";
                pipeline->shutdown();
                break;

            case inputsource::CapturePipeline::EventType::Stopped:
            case inputsource::CapturePipeline::EventType::SourceLost:
            case inputsource::CapturePipeline::EventType::AdaptorUpdated:
                break;
            }
        },
        std::move(sessionFactory));

    QObject::connect(&pipelineThread, &QThread::finished,
        pipeline, &QObject::deleteLater);
    QObject::connect(&watchdog, &QTimer::timeout, &loop, [&]
    {
        if (failure.empty())
            failure = "pending Seek after in-flight EOF integration test timed out";
        pipeline->shutdown();
        QTimer::singleShot(1000, &loop, &QEventLoop::quit);
    });

    pipeline->moveToThread(&pipelineThread);
    pipelineThread.start();
    pipeline->initialize();

    captureipc::SourceConfiguration configuration;
    configuration.type = captureipc::WorkerSourceType::RecordedFile;
    configuration.filePathUtf8 = "injected://eof-seek-regression";
    pipeline->open(std::move(configuration), QStringLiteral("EofSeekRegression"));

    watchdog.start();
    loop.exec();
    watchdog.stop();

    pipelineThread.quit();
    const bool threadStopped = pipelineThread.wait(10000);
    if (!threadStopped && failure.empty())
        failure = "pipeline thread did not stop after pending Seek/EOF regression test";

    if (!opened || !seekCompleted || endOfStreamPublished || !shutdownComplete ||
        !callbackAffinity ||
        shared->seekCalls.load(std::memory_order_relaxed) != 1 ||
        !shared->readCompleted.load(std::memory_order_acquire) ||
        !shared->seekStartedAfterEof.load(std::memory_order_acquire))
    {
        if (failure.empty())
            failure = "pending Seek was not executed after the in-flight Read completed with EOF";
    }

    if (!failure.empty())
    {
        std::cerr << "FAILED: " << failure << '\n';
        return EXIT_FAILURE;
    }

    std::cout << "CapturePipeline pending Seek after in-flight EOF integration test passed.\n";
    return EXIT_SUCCESS;
}

#endif // _WIN32

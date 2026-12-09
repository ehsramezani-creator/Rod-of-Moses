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
    std::atomic<int> readCount{0};
    std::atomic<bool> readThreadCorrect{true};
    QThread* expectedThread = nullptr;
};

class NoFrameYetSession final : public inputsource::CaptureWorkerSession
{
public:
    explicit NoFrameYetSession(std::shared_ptr<SharedState> state)
        : state_(std::move(state))
    {
    }

    bool startAndOpen(captureipc::SourceConfiguration, Completion completion) override
    {
        open_ = true;
        QTimer::singleShot(0, this, [completion = std::move(completion)]() mutable
        {
            Outcome outcome;
            outcome.succeeded = true;
            OpenInfo info;
            info.width = 640;
            info.height = 480;
            info.frameCount = 0;
            info.fps = 30.0;
            info.sourceGeneration = 92;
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
        if (QThread::currentThread() != state_->expectedThread)
            state_->readThreadCorrect.store(false);
        state_->readCount.fetch_add(1);

        QTimer::singleShot(0, this, [this, completion = std::move(completion)]() mutable
        {
            busy_ = false;
            Outcome outcome;
            outcome.succeeded = true;
            outcome.noFrameYet = true;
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
    watchdog.setInterval(15000);

    auto shared = std::make_shared<SharedState>();
    shared->expectedThread = &pipelineThread;
    bool opened = false;
    bool stopped = false;
    bool endOfStream = false;
    bool sourceLost = false;
    bool failed = false;
    std::string failure;
    inputsource::CapturePipeline* pipeline = nullptr;

    auto sessionFactory = [shared]() -> std::unique_ptr<inputsource::CaptureWorkerSession>
    {
        return std::make_unique<NoFrameYetSession>(shared);
    };

    pipeline = new inputsource::CapturePipeline(
        &application,
        [&](inputsource::CapturePipeline::Event event)
        {
            switch (event.type)
            {
            case inputsource::CapturePipeline::EventType::Opened:
                opened = event.openInfo.sourceGeneration == 92 &&
                    event.sourceDescriptor.sourceGeneration == 92 &&
                    !event.sourceDescriptor.sourceSessionId.empty();
                pipeline->startPlayback(15);
                break;

            case inputsource::CapturePipeline::EventType::EndOfStream:
                endOfStream = true;
                failed = true;
                failure = "live NoFrameYet was incorrectly converted to EndOfStream";
                pipeline->stop();
                break;

            case inputsource::CapturePipeline::EventType::SourceLost:
                sourceLost = true;
                failed = true;
                failure = "live NoFrameYet was incorrectly converted to SourceLost";
                pipeline->stop();
                break;

            case inputsource::CapturePipeline::EventType::Error:
            case inputsource::CapturePipeline::EventType::ShutdownFailed:
                failed = true;
                failure = event.message.toStdString();
                pipelineThread.quit();
                loop.quit();
                break;

            case inputsource::CapturePipeline::EventType::Stopped:
                stopped = true;
                pipelineThread.quit();
                loop.quit();
                break;

            case inputsource::CapturePipeline::EventType::Frame:
                failed = true;
                failure = "NoFrameYet session unexpectedly produced a frame";
                pipeline->stop();
                break;

            case inputsource::CapturePipeline::EventType::SeekCompleted:
            case inputsource::CapturePipeline::EventType::ShutdownComplete:
            case inputsource::CapturePipeline::EventType::AdaptorUpdated:
                break;
            }
        },
        std::move(sessionFactory));

    QObject::connect(&pipelineThread, &QThread::finished,
        pipeline, &QObject::deleteLater);
    QObject::connect(&watchdog, &QTimer::timeout, &loop, [&]
    {
        failed = true;
        failure = "live NoFrameYet polling integration test timed out";
        pipeline->stop();
    });

    pipeline->moveToThread(&pipelineThread);
    pipelineThread.start();
    pipeline->initialize();
    captureipc::SourceConfiguration configuration;
    configuration.type = captureipc::WorkerSourceType::WebcamDevice;
    configuration.webcamSymbolicLinkUtf8 = "injected://live-device";
    pipeline->open(std::move(configuration), QStringLiteral("LiveNoFrameYet"));

    QTimer::singleShot(250, &application, [&]
    {
        if (shared->readCount.load() < 3)
        {
            failed = true;
            failure = "pipeline did not continue polling after NoFrameYet";
        }
        pipeline->stop();
    });

    watchdog.start();
    loop.exec();
    watchdog.stop();
    pipelineThread.quit();
    const bool threadStopped = pipelineThread.wait(10000);

    if (!threadStopped && failure.empty())
        failure = "pipeline thread did not stop after NoFrameYet polling";
    if (!opened || !stopped || endOfStream || sourceLost ||
        !shared->readThreadCorrect.load())
    {
        failed = true;
        if (failure.empty())
            failure = "NoFrameYet polling or source outcome semantics were not preserved";
    }
    if (failed)
    {
        std::cerr << "FAILED: " << failure << '\n';
        return EXIT_FAILURE;
    }

    std::cout << "CapturePipeline NoFrameYet integration tests passed; reads="
              << shared->readCount.load() << '\n';
    return EXIT_SUCCESS;
}

#endif // _WIN32

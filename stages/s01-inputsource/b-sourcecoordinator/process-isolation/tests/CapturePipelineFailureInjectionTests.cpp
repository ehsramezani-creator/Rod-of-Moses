#include "CapturePipeline.h"

#ifdef _WIN32

#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>
#include <QTimer>

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <utility>

namespace
{
class PipeLossSession final : public inputsource::CaptureWorkerSession
{
public:
    bool startAndOpen(captureipc::SourceConfiguration, Completion completion) override
    {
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
            info.sourceGeneration = 91;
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
        QTimer::singleShot(0, this, [this, completion = std::move(completion)]() mutable
        {
            busy_ = false;
            Outcome outcome;
            outcome.sourceLost = true;
            outcome.error = "injected worker pipe loss";
            completion(std::move(outcome));
        });
        return true;
    }

    bool shutdown(Completion completion = {}) override
    {
        // Simulate the supervisor reporting that the child process could not
        // be confirmed stopped/reaped. The production pipeline must retain
        // the session and refuse a replacement source.
        QTimer::singleShot(0, this, [completion = std::move(completion)]() mutable
        {
            Outcome outcome;
            outcome.succeeded = false;
            outcome.error = "injected unconfirmed worker termination";
            if (completion)
                completion(std::move(outcome));
        });
        return true;
    }

    bool isBusy() const noexcept override { return busy_; }
    bool isOpen() const noexcept override { return open_; }

private:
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

    bool opened = false;
    bool sourceLost = false;
    bool shutdownFailed = false;
    bool replacementRejected = false;
    bool callbackAffinity = true;
    int sessionsCreated = 0;
    std::string failure;
    inputsource::CapturePipeline* pipeline = nullptr;

    auto sessionFactory = [&]() -> std::unique_ptr<inputsource::CaptureWorkerSession>
    {
        ++sessionsCreated;
        return std::make_unique<PipeLossSession>();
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
                opened = event.openInfo.sourceGeneration == 91 &&
                    event.sourceDescriptor.sourceGeneration == 91 &&
                    !event.sourceDescriptor.sourceSessionId.empty();
                pipeline->requestFrame();
                break;

            case inputsource::CapturePipeline::EventType::SourceLost:
                sourceLost = event.message.contains(QStringLiteral("injected worker pipe loss"));
                break;

            case inputsource::CapturePipeline::EventType::ShutdownFailed:
                shutdownFailed = event.message.contains(
                    QStringLiteral("injected unconfirmed worker termination"));
                pipeline->open(captureipc::SourceConfiguration{},
                    QStringLiteral("MustNotOpen"));
                break;

            case inputsource::CapturePipeline::EventType::Error:
                replacementRejected = event.message.contains(QStringLiteral("locked"));
                pipelineThread.quit();
                loop.quit();
                break;

            case inputsource::CapturePipeline::EventType::ShutdownComplete:
                failure = "pipeline unexpectedly reported confirmed shutdown";
                pipelineThread.quit();
                loop.quit();
                break;

            case inputsource::CapturePipeline::EventType::Frame:
            case inputsource::CapturePipeline::EventType::EndOfStream:
            case inputsource::CapturePipeline::EventType::SeekCompleted:
            case inputsource::CapturePipeline::EventType::Stopped:
            case inputsource::CapturePipeline::EventType::AdaptorUpdated:
                break;
            }
        },
        std::move(sessionFactory));

    QObject::connect(&pipelineThread, &QThread::finished,
        pipeline, &QObject::deleteLater);
    QObject::connect(&watchdog, &QTimer::timeout, &loop, [&]
    {
        failure = "pipeline failure-injection test timed out";
        pipelineThread.quit();
        loop.quit();
    });

    pipeline->moveToThread(&pipelineThread);
    pipelineThread.start();
    pipeline->initialize();
    captureipc::SourceConfiguration configuration;
    configuration.type = captureipc::WorkerSourceType::RecordedFile;
    configuration.filePathUtf8 = "injected://source";
    pipeline->open(std::move(configuration), QStringLiteral("Injected"));
    watchdog.start();
    loop.exec();
    watchdog.stop();

    pipelineThread.quit();
    const bool threadStopped = pipelineThread.wait(10000);
    if (!threadStopped && failure.empty())
        failure = "pipeline thread did not stop after failure injection";

    if (!failure.empty())
    {
        std::cerr << "FAILED: " << failure << '\n';
        return EXIT_FAILURE;
    }
    if (!opened || !sourceLost || !shutdownFailed || !replacementRejected ||
        !callbackAffinity || sessionsCreated != 1)
    {
        std::cerr << "FAILED: source-loss/unconfirmed-reap lockout contract was not preserved\n";
        return EXIT_FAILURE;
    }

    std::cout << "CapturePipeline failure-injection tests passed; sessions="
              << sessionsCreated << '\n';
    return EXIT_SUCCESS;
}

#endif // _WIN32

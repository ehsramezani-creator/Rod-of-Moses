#include "CapturePipeline.h"

#ifdef _WIN32

#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>
#include <QTimer>

#include <Windows.h>
#include <memory>
#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <utility>

namespace
{
struct VideoFixture
{
    std::filesystem::path path;
    std::string utf8Path;
};

VideoFixture createFixture(const std::string& name, const cv::Scalar& color,
    const std::string& suffix)
{
    VideoFixture fixture;
    fixture.path = std::filesystem::temp_directory_path() /
        (name + "_" + suffix + ".avi");
    const auto path8 = fixture.path.u8string();
    fixture.utf8Path.assign(
        reinterpret_cast<const char*>(path8.data()), path8.size());

    cv::VideoWriter writer(fixture.utf8Path, cv::CAP_OPENCV_MJPEG,
        cv::VideoWriter::fourcc('M', 'J', 'P', 'G'), 10.0, cv::Size(64, 48));
    if (!writer.isOpened())
    {
        std::cerr << "FAILED: generated lifecycle fixture opens for writing\n";
        std::exit(EXIT_FAILURE);
    }

    for (int index = 0; index < 3; ++index)
        writer.write(cv::Mat(48, 64, CV_8UC3, color));
    writer.release();
    return fixture;
}

void check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

captureipc::SourceConfiguration recordedConfiguration(const std::string& path)
{
    captureipc::SourceConfiguration configuration;
    configuration.type = captureipc::WorkerSourceType::RecordedFile;
    configuration.filePathUtf8 = path;
    return configuration;
}
}

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    const auto suffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto fixtureA = createFixture(
        "RodOfMoses_Pipeline_A", cv::Scalar(0, 0, 240), suffix);
    const auto fixtureB = createFixture(
        "RodOfMoses_Pipeline_B", cv::Scalar(240, 0, 0), suffix);
    const auto invalidPath = std::filesystem::temp_directory_path() /
        ("RodOfMoses_Pipeline_Missing_" + suffix + ".avi");
    std::error_code removeError;
    std::filesystem::remove(invalidPath, removeError);
    const auto invalidPath8 = invalidPath.u8string();
    const std::string invalidUtf8(
        reinterpret_cast<const char*>(invalidPath8.data()), invalidPath8.size());

    enum class Phase
    {
        OpeningA,
        ReadingA,
        OpeningB,
        SeekingB,
        ReadingB,
        StoppingB,
        OpeningInvalid,
        Recovering,
        ReadingRecovery,
        ShuttingDown
    };

    QThread pipelineThread;
    QEventLoop loop;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    watchdog.setInterval(90000);

    Phase phase = Phase::OpeningA;
    std::uint64_t expectedEpoch = 0;
    bool failed = false;
    bool callbackAffinity = true;
    bool openedA = false;
    bool openedB = false;
    bool seekCompleted = false;
    int seekCompletedCount = 0;
    bool invalidError = false;
    bool invalidStopped = false;
    bool recovered = false;
    bool eof = false;
    bool shutdownComplete = false;
    int framesA = 0;
    int framesB = 0;
    int recoveryFrames = 0;
    int staleEvents = 0;
    std::uint64_t currentGeneration = 0;
    std::string currentSessionId;
    std::string sessionIdA;
    std::string failure;
    DWORD workerPidA = 0;
    HANDLE workerProcessA = nullptr;
    bool oldWorkerSignaledBeforeReplacementCreation = false;
    unsigned int sessionFactoryCalls = 0;

    inputsource::CapturePipeline* pipeline = nullptr;
    auto fail = [&](const std::string& message)
    {
        failed = true;
        failure = message;
        phase = Phase::ShuttingDown;
        if (pipeline)
            expectedEpoch = pipeline->shutdown();
    };
    pipeline = new inputsource::CapturePipeline(
        &application,
        [&](inputsource::CapturePipeline::Event event)
        {
            callbackAffinity = callbackAffinity &&
                QThread::currentThread() == application.thread();

            if (event.type != inputsource::CapturePipeline::EventType::AdaptorUpdated &&
                event.epoch != expectedEpoch)
            {
                ++staleEvents;
                return;
            }

            switch (event.type)
            {
            case inputsource::CapturePipeline::EventType::Opened:
                if (event.openInfo.width != 64 || event.openInfo.height != 48 ||
                    event.openInfo.frameCount != 3 || event.openInfo.sourceGeneration == 0)
                {
                    fail("source Open metadata differs from the generated fixture");
                    return;
                }

                if (!event.sourceDescriptor.sourceGeneration ||
                    *event.sourceDescriptor.sourceGeneration != event.openInfo.sourceGeneration ||
                    event.sourceDescriptor.sourceSessionId.empty())
                {
                    fail("Open event omits worker generation or pipeline session identity");
                    return;
                }
                currentGeneration = event.openInfo.sourceGeneration;
                currentSessionId = event.sourceDescriptor.sourceSessionId;
                if (event.workerProcessId == 0)
                {
                    fail("Opened event omits the actual worker process ID");
                    return;
                }
                if (phase == Phase::OpeningA)
                {
                    openedA = true;
                    workerPidA = event.workerProcessId;
                    workerProcessA = OpenProcess(SYNCHRONIZE, FALSE, workerPidA);
                    if (!workerProcessA)
                    {
                        fail("A worker process handle can be opened independently");
                        return;
                    }
                    sessionIdA = currentSessionId;
                    phase = Phase::ReadingA;
                }
                else if (phase == Phase::OpeningB)
                {
                    openedB = true;
                    if (!oldWorkerSignaledBeforeReplacementCreation)
                    {
                        fail("replacement worker session was created before the old worker process handle was signaled");
                        return;
                    }
                    if (currentSessionId == sessionIdA)
                    {
                        fail("source switch reused the prior pipeline session identity");
                        return;
                    }
                    phase = Phase::SeekingB;
                }
                else if (phase == Phase::Recovering)
                {
                    recovered = true;
                    phase = Phase::ReadingRecovery;
                }
                else
                {
                    fail("unexpected Open event in lifecycle test phase");
                    return;
                }
                if (phase == Phase::SeekingB)
                {
                    // Hold a Read in flight, then enqueue several Seek targets.
                    // The pipeline must discard the in-flight frame and execute
                    // only the latest pending Seek before resuming delivery.
                    pipeline->requestFrame();
                    pipeline->seek(50000000, 0, 300000000, false);
                    pipeline->seek(150000000, 0, 300000000, false);
                    pipeline->seek(150000000, 0, 300000000, true);
                }
                else
                {
                    pipeline->requestFrame();
                }
                break;

            case inputsource::CapturePipeline::EventType::Frame:
            {
                if (!event.frame || !event.frame->isValid() ||
                    event.frame->image.cols != 64 || event.frame->image.rows != 48 ||
                    !event.sourceDescriptor.sourceGeneration ||
                    *event.sourceDescriptor.sourceGeneration != currentGeneration ||
                    event.sourceDescriptor.sourceSessionId != currentSessionId)
                {
                    fail("lifecycle pipeline delivered an invalid frame or stale source-session provenance");
                    return;
                }

                const cv::Vec3b pixel = event.frame->image.at<cv::Vec3b>(24, 32);
                if (phase == Phase::ReadingA)
                {
                    if (event.sourceLabel != QStringLiteral("A") ||
                        pixel[2] <= pixel[0] + 80)
                    {
                        fail("first source label or red-dominant frame content is incorrect");
                        return;
                    }
                    ++framesA;
                    pipeline->acknowledgeFrame(event.epoch, event.frame->sequence);
                    phase = Phase::OpeningB;
                    expectedEpoch = pipeline->open(
                        recordedConfiguration(fixtureB.utf8Path), QStringLiteral("B"));
                }
                else if (phase == Phase::ReadingB)
                {
                    if (event.sourceLabel != QStringLiteral("B") ||
                        pixel[0] <= pixel[2] + 80)
                    {
                        fail("second source label or blue-dominant frame content is incorrect");
                        return;
                    }
                    ++framesB;
                    pipeline->acknowledgeFrame(event.epoch, event.frame->sequence);
                    phase = Phase::StoppingB;
                    expectedEpoch = pipeline->stop();
                }
                else if (phase == Phase::ReadingRecovery)
                {
                    if (event.sourceLabel != QStringLiteral("Recovery"))
                    {
                        fail("recovered source label is not preserved");
                        return;
                    }
                    ++recoveryFrames;
                    pipeline->acknowledgeFrame(event.epoch, event.frame->sequence);
                    pipeline->requestFrame();
                }
                else
                {
                    fail("unexpected Frame event in lifecycle test phase");
                }
                break;
            }

            case inputsource::CapturePipeline::EventType::Stopped:
                if (phase == Phase::StoppingB)
                {
                    phase = Phase::OpeningInvalid;
                    expectedEpoch = pipeline->open(
                        recordedConfiguration(invalidUtf8), QStringLiteral("Invalid"));
                }
                else if (phase == Phase::OpeningInvalid && invalidError)
                {
                    invalidStopped = true;
                    phase = Phase::Recovering;
                    expectedEpoch = pipeline->open(
                        recordedConfiguration(fixtureB.utf8Path), QStringLiteral("Recovery"));
                }
                else
                {
                    fail("unexpected Stopped event in lifecycle test phase");
                }
                break;

            case inputsource::CapturePipeline::EventType::Error:
                if (phase == Phase::OpeningInvalid)
                {
                    invalidError = true;
                }
                else
                {
                    fail(event.message.toStdString());
                }
                break;

            case inputsource::CapturePipeline::EventType::EndOfStream:
                if (phase != Phase::ReadingRecovery)
                {
                    fail("unexpected EOF outside the recovery source (phase=" +
                        std::to_string(static_cast<int>(phase)) +
                        ", source=" + event.sourceLabel.toStdString() +
                        ", eventEpoch=" + std::to_string(event.epoch) +
                        ", expectedEpoch=" + std::to_string(expectedEpoch) + ")");
                }
                else
                {
                    eof = true;
                    if (recoveryFrames != 3)
                        fail("recovered source did not deliver every ordered frame before EOF");
                }
                phase = Phase::ShuttingDown;
                expectedEpoch = pipeline->shutdown();
                break;

            case inputsource::CapturePipeline::EventType::SourceLost:
                fail(event.message.toStdString());
                break;

            case inputsource::CapturePipeline::EventType::ShutdownFailed:
                std::cerr << "FAILED: worker shutdown was not confirmed: "
                          << event.message.toStdString() << std::endl;
                std::exit(EXIT_FAILURE);

            case inputsource::CapturePipeline::EventType::ShutdownComplete:
                shutdownComplete = true;
                pipelineThread.quit();
                loop.quit();
                break;

            case inputsource::CapturePipeline::EventType::SeekCompleted:
                ++seekCompletedCount;
                if (phase != Phase::SeekingB ||
                    event.seekTargetNanoseconds != 150000000 ||
                    event.seekRangeStartNanoseconds != 0 ||
                    event.seekRangeEndNanoseconds != 300000000)
                {
                    fail("Recorded Seek completion does not preserve the requested target and range");
                }
                else
                {
                    seekCompleted = true;
                    phase = Phase::ReadingB;
                }
                break;

            case inputsource::CapturePipeline::EventType::AdaptorUpdated:
                break;
            }
        },
        [&]() -> std::unique_ptr<inputsource::CaptureWorkerSession>
        {
            ++sessionFactoryCalls;
            if (sessionFactoryCalls == 2)
            {
                check(workerProcessA != nullptr,
                    "A worker process handle is retained before B session construction");
                check(WaitForSingleObject(workerProcessA, 0) == WAIT_OBJECT_0,
                    "A worker process is signaled before the B session factory can create its worker");
                oldWorkerSignaledBeforeReplacementCreation = true;
            }
            return std::make_unique<inputsource::CaptureWorkerSession>();
        });

    pipeline->moveToThread(&pipelineThread);
    QObject::connect(&pipelineThread, &QThread::finished,
        pipeline, &QObject::deleteLater);
    QObject::connect(&watchdog, &QTimer::timeout, &loop, [&]
    {
        fail("capture pipeline lifecycle integration test timed out");
    });

    pipelineThread.start();
    pipeline->initialize();
    expectedEpoch = pipeline->open(
        recordedConfiguration(fixtureA.utf8Path), QStringLiteral("A"));
    watchdog.start();
    loop.exec();
    watchdog.stop();

    pipelineThread.quit();
    check(pipelineThread.wait(10000),
        "pipeline thread exits after confirmed lifecycle shutdown");

    if (workerProcessA)
    {
        CloseHandle(workerProcessA);
        workerProcessA = nullptr;
    }
    check(!failed, failure.c_str());
    check(oldWorkerSignaledBeforeReplacementCreation,
        "old worker process exit is confirmed before replacement session construction");
    check(openedA && openedB && recovered && seekCompleted && seekCompletedCount == 1,
        "pipeline opens A, switches to B, coalesces in-flight seeks, and recovers after an invalid source");
    check(framesA == 1 && framesB == 1 && recoveryFrames == 3,
        "source switching and recovery preserve expected frame counts");
    check(invalidError && invalidStopped,
        "invalid source reports an error and completes worker retirement");
    check(eof && shutdownComplete,
        "recovered Recorded source reaches EOF and worker shutdown is confirmed");
    check(callbackAffinity, "all lifecycle events are delivered on the presentation thread");
    check(staleEvents == 0, "source switching emits no stale-epoch events to the client");

    std::error_code errorA, errorB;
    std::filesystem::remove(fixtureA.path, errorA);
    std::filesystem::remove(fixtureB.path, errorB);
    check(!errorA && !errorB, "generated lifecycle fixtures are removed");

    std::cout << "CapturePipeline lifecycle integration tests passed; A="
              << framesA << ", B=" << framesB
              << ", recovery=" << recoveryFrames << '\n';
    return EXIT_SUCCESS;
}

#endif // _WIN32

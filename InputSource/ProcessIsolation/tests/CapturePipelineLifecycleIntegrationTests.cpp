#include "CapturePipeline.h"

#ifdef _WIN32

#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>
#include <QTimer>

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
    bool invalidError = false;
    bool invalidStopped = false;
    bool recovered = false;
    bool eof = false;
    bool shutdownComplete = false;
    int framesA = 0;
    int framesB = 0;
    int recoveryFrames = 0;
    int staleEvents = 0;
    std::string failure;

    inputsource::CapturePipeline* pipeline = nullptr;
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
                    failed = true;
                    failure = "source Open metadata differs from the generated fixture";
                    phase = Phase::ShuttingDown;
                    expectedEpoch = pipeline->shutdown();
                    return;
                }

                if (phase == Phase::OpeningA)
                {
                    openedA = true;
                    phase = Phase::ReadingA;
                }
                else if (phase == Phase::OpeningB)
                {
                    openedB = true;
                    phase = Phase::ReadingB;
                }
                else if (phase == Phase::Recovering)
                {
                    recovered = true;
                    phase = Phase::ReadingRecovery;
                }
                else
                {
                    failed = true;
                    failure = "unexpected Open event in lifecycle test phase";
                    phase = Phase::ShuttingDown;
                    expectedEpoch = pipeline->shutdown();
                    return;
                }
                pipeline->requestFrame();
                break;

            case inputsource::CapturePipeline::EventType::Frame:
            {
                if (!event.frame || !event.frame->isValid() ||
                    event.frame->image.cols != 64 || event.frame->image.rows != 48)
                {
                    failed = true;
                    failure = "lifecycle pipeline delivered an invalid StandardFrame";
                    phase = Phase::ShuttingDown;
                    expectedEpoch = pipeline->shutdown();
                    return;
                }

                const cv::Vec3b pixel = event.frame->image.at<cv::Vec3b>(24, 32);
                if (phase == Phase::ReadingA)
                {
                    check(event.sourceLabel == QStringLiteral("A"),
                        "first source label is preserved");
                    check(pixel[2] > pixel[0] + 80,
                        "first source frame retains its red-dominant content");
                    ++framesA;
                    pipeline->acknowledgeFrame(event.epoch, event.frame->sequence);
                    phase = Phase::OpeningB;
                    expectedEpoch = pipeline->open(
                        recordedConfiguration(fixtureB.utf8Path), QStringLiteral("B"));
                }
                else if (phase == Phase::ReadingB)
                {
                    check(event.sourceLabel == QStringLiteral("B"),
                        "second source label is preserved");
                    check(pixel[0] > pixel[2] + 80,
                        "second source frame retains its blue-dominant content");
                    ++framesB;
                    pipeline->acknowledgeFrame(event.epoch, event.frame->sequence);
                    phase = Phase::StoppingB;
                    expectedEpoch = pipeline->stop();
                }
                else if (phase == Phase::ReadingRecovery)
                {
                    check(event.sourceLabel == QStringLiteral("Recovery"),
                        "recovered source label is preserved");
                    ++recoveryFrames;
                    pipeline->acknowledgeFrame(event.epoch, event.frame->sequence);
                    pipeline->requestFrame();
                }
                else
                {
                    failed = true;
                    failure = "unexpected Frame event in lifecycle test phase";
                    phase = Phase::ShuttingDown;
                    expectedEpoch = pipeline->shutdown();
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
                    failed = true;
                    failure = "unexpected Stopped event in lifecycle test phase";
                    phase = Phase::ShuttingDown;
                    expectedEpoch = pipeline->shutdown();
                }
                break;

            case inputsource::CapturePipeline::EventType::Error:
                if (phase == Phase::OpeningInvalid)
                {
                    invalidError = true;
                }
                else
                {
                    failed = true;
                    failure = event.message.toStdString();
                    phase = Phase::ShuttingDown;
                    expectedEpoch = pipeline->shutdown();
                }
                break;

            case inputsource::CapturePipeline::EventType::EndOfStream:
                if (phase != Phase::ReadingRecovery)
                {
                    failed = true;
                    failure = "unexpected EOF outside the recovery source";
                }
                else
                {
                    eof = true;
                    check(recoveryFrames == 3,
                        "recovered source delivers every ordered frame before EOF");
                }
                phase = Phase::ShuttingDown;
                expectedEpoch = pipeline->shutdown();
                break;

            case inputsource::CapturePipeline::EventType::SourceLost:
                failed = true;
                failure = event.message.toStdString();
                phase = Phase::ShuttingDown;
                expectedEpoch = pipeline->shutdown();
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
            case inputsource::CapturePipeline::EventType::AdaptorUpdated:
                break;
            }
        });

    pipeline->moveToThread(&pipelineThread);
    QObject::connect(&pipelineThread, &QThread::finished,
        pipeline, &QObject::deleteLater);
    QObject::connect(&watchdog, &QTimer::timeout, &loop, [&]
    {
        failed = true;
        failure = "capture pipeline lifecycle integration test timed out";
        phase = Phase::ShuttingDown;
        expectedEpoch = pipeline->shutdown();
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

    check(!failed, failure.c_str());
    check(openedA && openedB && recovered,
        "pipeline opens source A, switches to B, and recovers after an invalid source");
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

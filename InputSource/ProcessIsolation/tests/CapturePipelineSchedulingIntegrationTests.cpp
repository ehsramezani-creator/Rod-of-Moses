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
void check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}
}

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    const auto suffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto video = std::filesystem::temp_directory_path() /
        ("RodOfMoses_PipelineScheduling_" + suffix + ".avi");
    const auto path8 = video.u8string();
    const std::string videoUtf8(
        reinterpret_cast<const char*>(path8.data()), path8.size());

    {
        cv::VideoWriter writer(videoUtf8, cv::CAP_OPENCV_MJPEG,
            cv::VideoWriter::fourcc('M', 'J', 'P', 'G'), 10.0, cv::Size(64, 48));
        check(writer.isOpened(), "generated scheduling fixture opens for writing");
        for (int index = 0; index < 3; ++index)
            writer.write(cv::Mat(48, 64, CV_8UC3,
                cv::Scalar(index * 60, 100, 180 - index * 40)));
    }

    QThread pipelineThread;
    QEventLoop loop;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    watchdog.setInterval(45000);

    bool failed = false;
    bool opened = false;
    bool pausedIntervalObserved = false;
    bool eof = false;
    bool shutdownComplete = false;
    bool callbackAffinity = true;
    int framesReceived = 0;
    std::uint64_t sourceGeneration = 0;
    std::string sourceSessionId;
    std::string failure;
    inputsource::CapturePipeline* pipeline = nullptr;

    pipeline = new inputsource::CapturePipeline(
        &application,
        [&](inputsource::CapturePipeline::Event event)
        {
            callbackAffinity = callbackAffinity &&
                QThread::currentThread() == application.thread();

            switch (event.type)
            {
            case inputsource::CapturePipeline::EventType::Opened:
                opened = event.openInfo.frameCount == 3 &&
                    event.openInfo.sourceGeneration > 0 &&
                    event.sourceDescriptor.sourceGeneration == event.openInfo.sourceGeneration &&
                    !event.sourceDescriptor.sourceSessionId.empty();
                sourceGeneration = event.openInfo.sourceGeneration;
                sourceSessionId = event.sourceDescriptor.sourceSessionId;
                if (!opened)
                {
                    failed = true;
                    failure = "Open metadata is invalid for scheduling fixture";
                    pipeline->shutdown();
                    return;
                }
                pipeline->startPlayback(1000);
                break;

            case inputsource::CapturePipeline::EventType::Frame:
                if (!event.frame || !event.frame->isValid() ||
                    event.frame->sequence != static_cast<std::uint64_t>(framesReceived + 1) ||
                    !event.sourceDescriptor.sourceGeneration ||
                    *event.sourceDescriptor.sourceGeneration != sourceGeneration ||
                    event.sourceDescriptor.sourceSessionId != sourceSessionId)
                {
                    failed = true;
                    failure = "frame sequence is invalid or duplicated";
                    pipeline->shutdown();
                    return;
                }

                ++framesReceived;
                pipeline->acknowledgeFrame(event.epoch, event.frame->sequence);

                if (framesReceived == 1)
                {
                    pipeline->pausePlayback();
                    QTimer::singleShot(150, &application, [&]
                    {
                        pausedIntervalObserved = framesReceived == 1;
                        if (!pausedIntervalObserved)
                        {
                            failed = true;
                            failure = "pipeline delivered another frame while playback was paused";
                            pipeline->shutdown();
                            return;
                        }
                        pipeline->startPlayback(1000);
                    });
                }
                else
                {
                    // Multiple queued requests must not create concurrent Reads
                    // or duplicate presentation of the same source frame.
                    for (int request = 0; request < 12; ++request)
                        pipeline->requestFrame();
                }
                break;

            case inputsource::CapturePipeline::EventType::EndOfStream:
                eof = true;
                pipeline->shutdown();
                break;

            case inputsource::CapturePipeline::EventType::Error:
            case inputsource::CapturePipeline::EventType::SourceLost:
                failed = true;
                failure = event.message.toStdString();
                pipeline->shutdown();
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

            case inputsource::CapturePipeline::EventType::Stopped:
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
        failure = "capture pipeline scheduling integration test timed out";
        pipeline->shutdown();
    });

    pipelineThread.start();
    pipeline->initialize();
    captureipc::SourceConfiguration configuration;
    configuration.type = captureipc::WorkerSourceType::RecordedFile;
    configuration.filePathUtf8 = videoUtf8;
    pipeline->open(std::move(configuration), QStringLiteral("Scheduling"));
    watchdog.start();
    loop.exec();
    watchdog.stop();

    pipelineThread.quit();
    check(pipelineThread.wait(10000),
        "pipeline thread exits after confirmed scheduling shutdown");

    check(!failed, failure.c_str());
    check(opened && pausedIntervalObserved,
        "pipeline opens and holds frame delivery while playback is paused");
    check(framesReceived == 3 && eof && shutdownComplete,
        "resume delivers every Recorded frame once and reaches EOF");
    check(callbackAffinity,
        "scheduling events are delivered on the presentation thread");

    std::error_code removeError;
    std::filesystem::remove(video, removeError);
    check(!removeError, "generated scheduling fixture is removed");

    std::cout << "CapturePipeline scheduling integration tests passed; frames="
              << framesReceived << '\n';
    return EXIT_SUCCESS;
}

#endif // _WIN32

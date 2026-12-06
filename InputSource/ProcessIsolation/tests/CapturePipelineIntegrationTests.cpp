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
        ("RodOfMoses_CapturePipeline_" + suffix + ".avi");
    const auto videoPath8 = video.u8string();
    const std::string videoUtf8(
        reinterpret_cast<const char*>(videoPath8.data()), videoPath8.size());
    {
        cv::VideoWriter writer(videoUtf8, cv::CAP_OPENCV_MJPEG,
            cv::VideoWriter::fourcc('M', 'J', 'P', 'G'), 10.0, cv::Size(64, 48));
        check(writer.isOpened(), "generated pipeline fixture opens for writing");
        for (int i = 0; i < 4; ++i)
            writer.write(cv::Mat(48, 64, CV_8UC3, cv::Scalar(i * 35, 90, 150)));
    }

    QThread pipelineThread;
    QEventLoop loop;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    watchdog.setInterval(45000);

    bool failed = false;
    bool opened = false;
    bool eof = false;
    bool shutdownComplete = false;
    bool callbackAffinity = true;
    int framesReceived = 0;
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
                opened = event.openInfo.width == 64 && event.openInfo.height == 48 &&
                    event.openInfo.frameCount == 4 && event.openInfo.sourceGeneration > 0;
                if (!opened)
                {
                    failed = true;
                    failure = "pipeline Open metadata does not match the generated fixture";
                    pipeline->shutdown();
                    return;
                }
                pipeline->requestFrame();
                break;
            case inputsource::CapturePipeline::EventType::Frame:
                if (!event.frame || !event.frame->isValid() ||
                    event.frame->image.cols != 64 || event.frame->image.rows != 48 ||
                    event.sourceLabel != QStringLiteral("Recorded"))
                {
                    failed = true;
                    failure = "pipeline did not publish an owned, valid StandardFrame";
                    pipeline->shutdown();
                    return;
                }
                ++framesReceived;
                pipeline->acknowledgeFrame(event.epoch, event.frame->sequence);
                pipeline->requestFrame();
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
        failure = "capture pipeline integration test timed out";
        pipeline->shutdown();
    });

    pipelineThread.start();
    pipeline->initialize();
    captureipc::SourceConfiguration configuration;
    configuration.type = captureipc::WorkerSourceType::RecordedFile;
    configuration.filePathUtf8 = videoUtf8;
    pipeline->open(std::move(configuration), QStringLiteral("Recorded"));
    watchdog.start();
    loop.exec();
    watchdog.stop();

    pipelineThread.quit();
    check(pipelineThread.wait(10000), "pipeline thread exits after confirmed worker shutdown");

    check(!failed, failure.c_str());
    check(opened, "pipeline publishes Open metadata");
    check(framesReceived == 4, "pipeline delivers all Recorded frames in order");
    check(eof, "pipeline distinguishes Recorded end-of-stream");
    check(shutdownComplete, "pipeline reports confirmed worker shutdown");
    check(callbackAffinity, "pipeline events are delivered on the presentation thread");

    std::error_code removeError;
    std::filesystem::remove(video, removeError);
    check(!removeError, "generated pipeline fixture is removed");

    std::cout << "CapturePipeline integration tests passed; frames="
              << framesReceived << '\n';
    return EXIT_SUCCESS;
}

#endif // _WIN32

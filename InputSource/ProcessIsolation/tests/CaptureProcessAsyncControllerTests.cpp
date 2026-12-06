#include "CaptureProcessAsyncController.h"

#ifdef _WIN32

#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>
#include <QTimer>
#include <QString>

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>

namespace
{
using Controller = captureipc::CaptureProcessAsyncController;

void check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

std::string toUtf8(const std::filesystem::path& path)
{
    const auto value = path.u8string();
    return std::string(value.begin(), value.end());
}
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return 2;

    QCoreApplication application(argc, argv);
    const auto suffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto video = std::filesystem::temp_directory_path() /
        ("RodOfMoses_AsyncWorker_" + suffix + ".avi");

    {
        cv::VideoWriter writer(video.string(), cv::CAP_OPENCV_MJPEG,
            cv::VideoWriter::fourcc('M', 'J', 'P', 'G'), 10.0, cv::Size(64, 48));
        check(writer.isOpened(), "generated Recorded fixture opens for writing");
        for (int i = 0; i < 4; ++i)
            writer.write(cv::Mat(48, 64, CV_8UC3, cv::Scalar(i * 35, 90, 150)));
    }

    Controller controller;
    QEventLoop loop;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    watchdog.setInterval(30000);
    QObject::connect(&watchdog, &QTimer::timeout, &loop, &QEventLoop::quit);

    int heartbeatCount = 0;
    QTimer heartbeat;
    heartbeat.setInterval(5);
    QObject::connect(&heartbeat, &QTimer::timeout, [&heartbeatCount]
    {
        ++heartbeatCount;
    });
    heartbeat.start();
    watchdog.start();

    int framesReceived = 0;
    bool noFrameReceived = false;
    bool callbacksOnOwnerThread = true;
    bool failed = false;
    std::string failure;

    auto finish = [&](const Controller::Result& result)
    {
        if (result.status == Controller::Status::Failed)
        {
            failed = true;
            failure = result.error;
            loop.quit();
        }
    };

    captureipc::SourceConfiguration configuration;
    configuration.type = captureipc::WorkerSourceType::RecordedFile;
    configuration.filePathUtf8 = toUtf8(video);

    std::function<void()> requestRead;
    requestRead = [&]
    {
        check(controller.read([&](Controller::Result result)
        {
            callbacksOnOwnerThread = callbacksOnOwnerThread &&
                QThread::currentThread() == QCoreApplication::instance()->thread();
            if (result.status == Controller::Status::Failed)
            {
                finish(result);
                return;
            }
            if (result.status == Controller::Status::EndOfStream)
            {
                noFrameReceived = true;
                check(controller.close([&](Controller::Result closeResult)
                {
                    callbacksOnOwnerThread = callbacksOnOwnerThread &&
                        QThread::currentThread() == QCoreApplication::instance()->thread();
                    if (closeResult.status == Controller::Status::Failed)
                    {
                        finish(closeResult);
                        return;
                    }
                    check(!controller.sourceMetadata().has_value(), "Close clears retained source metadata");
                    check(controller.shutdown([&](Controller::Result shutdownResult)
                    {
                        callbacksOnOwnerThread = callbacksOnOwnerThread &&
                            QThread::currentThread() == QCoreApplication::instance()->thread();
                        if (shutdownResult.status == Controller::Status::Failed)
                            finish(shutdownResult);
                        else
                            loop.quit();
                    }), "shutdown is accepted after Close completes");
                }), "Close is accepted after EOF");
                return;
            }

            check(result.frame.has_value(), "successful Read publishes a frame");
            const auto& frame = *result.frame;
            check(frame.descriptor.width == 64 && frame.descriptor.height == 48,
                  "frame dimensions survive asynchronous IPC");
            check(frame.descriptor.pixelFormat == captureipc::PixelFormat::Bgr24,
                  "frame pixel format is preserved");
            check(frame.descriptor.sourceGeneration == 1,
                  "worker source generation is preserved");
            check(frame.descriptor.sequence == static_cast<std::uint64_t>(framesReceived + 1),
                  "source sequence remains monotonic");
            check(frame.pixelBytes().size() == frame.descriptor.payloadBytes,
                  "frame payload is reconstructed with its validated byte count");
            ++framesReceived;
            requestRead();
        }), "Read is accepted after the previous completion");
    };

    const auto workerPath = QString::fromLocal8Bit(argv[1]).toStdWString();
    check(controller.start(workerPath, L"", [&](Controller::Result startResult)
    {
        callbacksOnOwnerThread = callbacksOnOwnerThread &&
            QThread::currentThread() == QCoreApplication::instance()->thread();
        if (startResult.status == Controller::Status::Failed)
        {
            finish(startResult);
            return;
        }
        check(controller.state() == Controller::State::Running,
              "successful Start updates controller state");
        check(controller.open(configuration, [&](Controller::Result openResult)
        {
            callbacksOnOwnerThread = callbacksOnOwnerThread &&
                QThread::currentThread() == QCoreApplication::instance()->thread();
            if (openResult.status == Controller::Status::Failed)
            {
                finish(openResult);
                return;
            }
            check(controller.sourceOpen(), "successful Open updates source state");
            check(openResult.sourceMetadata.has_value(), "Open returns validated source metadata");
            check(openResult.sourceMetadata->width == 64 && openResult.sourceMetadata->height == 48,
                  "Open metadata dimensions match the Recorded fixture");
            check(openResult.sourceMetadata->frameCount == 4 && openResult.sourceMetadata->sourceGeneration == 1,
                  "Open metadata preserves frame count and source generation");
            check(controller.sourceMetadata().has_value() && controller.sourceMetadata()->durationNanoseconds == openResult.sourceMetadata->durationNanoseconds,
                  "controller retains the active source metadata");
            check(controller.seek(0, 0, openResult.sourceMetadata->durationNanoseconds,
                [&](Controller::Result seekResult)
                {
                    callbacksOnOwnerThread = callbacksOnOwnerThread &&
                        QThread::currentThread() == QCoreApplication::instance()->thread();
                    if (seekResult.status == Controller::Status::Failed)
                        finish(seekResult);
                    else
                        requestRead();
                }), "Seek is accepted after Open completion");
        }), "Open is accepted after Start completes");
    }), "Start is accepted");

    check(controller.isBusy(), "Start is marked busy before its completion callback");
    check(!controller.open(configuration, {}),
          "overlapping operation is rejected while Start is outstanding");

    loop.exec();
    heartbeat.stop();
    watchdog.stop();

    check(!failed, failure.c_str());
    check(noFrameReceived, "Recorded EOF is surfaced as EndOfStream");
    check(framesReceived == 4, "all Recorded frames are delivered without dropping");
    check(callbacksOnOwnerThread, "all operation completions run on the QObject owner thread");
    check(heartbeatCount >= 2, "Qt event loop remains responsive during worker IPC");
    check(controller.state() == Controller::State::Stopped,
          "successful Shutdown leaves the controller stopped");
    check(!controller.sourceOpen(), "Shutdown clears source-open state");
    check(!controller.sourceMetadata().has_value(), "Shutdown clears retained source metadata");

    std::error_code removeError;
    std::filesystem::remove(video, removeError);
    check(!removeError, "generated Recorded fixture is removed");

    std::cout << "CaptureProcessAsyncController tests passed; frames=" << framesReceived
              << ", heartbeat=" << heartbeatCount << '\n';
    return EXIT_SUCCESS;
}
#endif // _WIN32

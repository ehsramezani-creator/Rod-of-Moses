#include "RecordedWorkerSession.h"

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
#include <functional>
#include <iostream>
#include <string>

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
        ("RodOfMoses_RecordedSession_" + suffix + ".avi");
    {
        cv::VideoWriter writer(video.string(), cv::CAP_OPENCV_MJPEG,
            cv::VideoWriter::fourcc('M', 'J', 'P', 'G'), 10.0, cv::Size(64, 48));
        check(writer.isOpened(), "generated Recorded fixture opens for writing");
        for (int i = 0; i < 4; ++i)
            writer.write(cv::Mat(48, 64, CV_8UC3, cv::Scalar(i * 35, 90, 150)));
    }

    inputsource::RecordedWorkerSession session;
    QEventLoop loop;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    watchdog.setInterval(30000);
    QObject::connect(&watchdog, &QTimer::timeout, &loop, &QEventLoop::quit);

    int heartbeatCount = 0;
    QTimer heartbeat;
    heartbeat.setInterval(5);
    QObject::connect(&heartbeat, &QTimer::timeout, [&heartbeatCount] { ++heartbeatCount; });
    heartbeat.start();
    watchdog.start();

    int framesReceived = 0;
    bool eofReceived = false;
    bool callbackAffinity = true;
    bool failed = false;
    std::string failure;
    auto fail = [&](const std::string& message)
    {
        failed = true;
        failure = message;
        loop.quit();
    };

    std::function<void()> readNext;
    readNext = [&]
    {
        const bool accepted = session.read([&](inputsource::RecordedWorkerSession::Outcome outcome)
        {
            callbackAffinity = callbackAffinity &&
                QThread::currentThread() == QCoreApplication::instance()->thread();
            if (outcome.endOfStream)
            {
                eofReceived = true;
                const auto metadata = session.openInfo();
                check(metadata.has_value(), "source metadata remains available until shutdown");
                check(session.seek(0, 0, metadata->durationNanoseconds,
                    [&, metadata](inputsource::RecordedWorkerSession::Outcome seekOutcome)
                    {
                        callbackAffinity = callbackAffinity &&
                            QThread::currentThread() == QCoreApplication::instance()->thread();
                        if (!seekOutcome.succeeded)
                        {
                            fail(seekOutcome.error);
                            return;
                        }
                        check(session.read([&, metadata](inputsource::RecordedWorkerSession::Outcome replay)
                        {
                            callbackAffinity = callbackAffinity &&
                                QThread::currentThread() == QCoreApplication::instance()->thread();
                            if (!replay.succeeded || !replay.frame)
                            {
                                fail(replay.error.empty() ? "frame after Seek was not delivered" : replay.error);
                                return;
                            }
                            check(replay.frame->rawFrame.image.cols == 64 &&
                                  replay.frame->rawFrame.image.rows == 48 &&
                                  replay.frame->rawFrame.image.type() == CV_8UC3,
                                  "worker BGR24 payload is reconstructed into owned OpenCV storage");
                            check(replay.frame->descriptor.sourceGeneration == metadata->sourceGeneration,
                                  "frame generation matches Open metadata");
                            check(replay.frame->descriptor.displayFrameNumber == 0,
                                  "zero-based source frame index is preserved separately from IPC sequence");
                            check(session.shutdown([&](inputsource::RecordedWorkerSession::Outcome shutdown)
                            {
                                callbackAffinity = callbackAffinity &&
                                    QThread::currentThread() == QCoreApplication::instance()->thread();
                                if (!shutdown.succeeded)
                                    fail(shutdown.error);
                                else
                                    loop.quit();
                            }), "shutdown is accepted after replay frame");
                        }), "replay Read is accepted after Seek");
                    }), "Seek is accepted after EOF");
                return;
            }
            if (!outcome.succeeded || !outcome.frame)
            {
                fail(outcome.error.empty() ? "Read failed without an error message" : outcome.error);
                return;
            }
            check(outcome.frame->rawFrame.image.cols == 64 &&
                  outcome.frame->rawFrame.image.rows == 48,
                  "frame dimensions survive worker reconstruction");
            ++framesReceived;
            readNext();
        });
        check(accepted, "one Read is accepted");
        check(!session.read({}), "overlapping Read is rejected while worker IPC is outstanding");
    };

    const bool opened = session.startAndOpen(QString::fromStdString(video.string()),
        [&](inputsource::RecordedWorkerSession::Outcome outcome)
        {
            callbackAffinity = callbackAffinity &&
                QThread::currentThread() == QCoreApplication::instance()->thread();
            if (!outcome.succeeded || !outcome.openInfo)
            {
                fail(outcome.error.empty() ? "worker Open returned no metadata" : outcome.error);
                return;
            }
            check(outcome.openInfo->width == 64 && outcome.openInfo->height == 48,
                  "Open metadata dimensions match the fixture");
            check(outcome.openInfo->frameCount == 4 && outcome.openInfo->sourceGeneration == 1,
                  "Open metadata preserves frame count and generation");
            readNext();
        });
    check(opened, "worker session accepts Start/Open");

    loop.exec();
    heartbeat.stop();
    watchdog.stop();

    check(!failed, failure.c_str());
    check(eofReceived, "Recorded EOF is surfaced distinctly");
    check(framesReceived == 4, "all fixture frames are delivered before EOF");
    check(callbackAffinity, "all session completions run on the QObject owner thread");
    check(heartbeatCount >= 2, "Qt event loop remains responsive during worker IPC");
    check(!session.isOpen(), "successful shutdown closes the Recorded source");

    std::error_code removeError;
    std::filesystem::remove(video, removeError);
    check(!removeError, "generated fixture is removed");

    std::cout << "RecordedWorkerSession integration tests passed; frames="
              << framesReceived << ", heartbeat=" << heartbeatCount << '\n';
    return EXIT_SUCCESS;
}
#endif // _WIN32

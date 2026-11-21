#include "LifecycleTaskRunner.h"
#include "R26NonCooperativeConnector.h"
#include "AlgorithmConnector/AlgorithmDispatcher.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <QThread>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <functional>
#include <iostream>
#include <memory>

namespace
{
using namespace std::chrono_literals;

void check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\\n';
        std::exit(1);
    }
}

bool waitUntil(const std::function<bool()>& predicate, std::chrono::milliseconds timeout)
{
    QEventLoop loop;
    QTimer poll;
    poll.setInterval(1);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&]
    {
        if (predicate())
            loop.quit();
    });
    QTimer::singleShot(static_cast<int>(timeout.count()), &loop, &QEventLoop::quit);
    poll.start();
    loop.exec();
    poll.stop();
    return predicate();
}

std::shared_ptr<const adaptor::NormalizedFrame> makeFrame()
{
    auto frame = std::make_shared<adaptor::NormalizedFrame>();
    frame->image = cv::Mat(4, 4, CV_8UC3, cv::Scalar(1, 2, 3));
    frame->pixelFormat = adaptor::PixelFormat::BGR8;
    frame->colorSpace = adaptor::ColorSpace::BGR;
    frame->sourceName = "R26LifecycleIntegrationTest";
    frame->sequence = 1;
    return frame;
}
}

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);

    auto dispatcher = std::make_shared<algorithm_connector::AlgorithmDispatcher>();
    auto connector = std::make_shared<inputsource::testing::R26NonCooperativeConnector>(350ms);
    check(!connector->supportsCooperativeCancellation(),
          "probe must advertise legacy non-cooperative execution");
    check(dispatcher->addConnector(connector), "register non-cooperative connector");
    check(dispatcher->start(), "start dispatcher");
    check(dispatcher->beginSourceSession() == 1, "begin source session");
    check(dispatcher->submit(makeFrame()) == 1, "submit test frame");

    std::weak_ptr<inputsource::testing::R26NonCooperativeConnector> connectorOwner = connector;
    connector.reset();
    check(waitUntil([&]
    {
        const auto owner = connectorOwner.lock();
        return owner && owner->isProcessing();
    }, 2s), "connector entered its deliberately blocking call");

    inputsource::LifecycleTaskRunner runner;
    std::atomic<int> guiHeartbeat{0};
    QTimer heartbeat;
    heartbeat.setInterval(10);
    QObject::connect(&heartbeat, &QTimer::timeout, [&]
    {
        guiHeartbeat.fetch_add(1, std::memory_order_relaxed);
    });
    heartbeat.start();

    bool completionCalled = false;
    bool completionOnOwnerThread = false;
    std::exception_ptr taskFailure;
    check(runner.start([dispatcher]
    {
        // Mirrors the ordered MainWindow close path: invalidate the source
        // generation, then stop/join workers while retaining dispatcher ownership.
        dispatcher->endSourceSession();
        dispatcher->stop();
    }, [&](std::exception_ptr failure)
    {
        taskFailure = failure;
        completionOnOwnerThread =
            QCoreApplication::instance()->thread() == QThread::currentThread();
        completionCalled = true;
    }), "start asynchronous lifecycle shutdown");

    {
        const auto duringShutdown = connectorOwner.lock();
        check(duringShutdown && !duringShutdown->shutdownCalled(),
              "connector remains alive and is not shut down while process is blocked");
    }

    QEventLoop completionLoop;
    QTimer monitor;
    monitor.setInterval(1);
    QObject::connect(&monitor, &QTimer::timeout, &completionLoop, [&]
    {
        if (completionCalled)
            completionLoop.quit();
    });
    QTimer::singleShot(3000, &completionLoop, &QEventLoop::quit);
    monitor.start();
    completionLoop.exec();
    monitor.stop();
    heartbeat.stop();

    check(completionCalled, "lifecycle completion arrives");
    check(!taskFailure, "lifecycle task completes without exception");
    check(completionOnOwnerThread, "completion is delivered on the Qt owner thread");
    check(guiHeartbeat.load(std::memory_order_relaxed) >= 5,
          "Qt event loop continues processing heartbeat events while connector blocks");
    check(!runner.isRunning(), "runner becomes idle only after worker completion");

    auto afterShutdown = connectorOwner.lock();
    check(afterShutdown && afterShutdown->shutdownCalled(),
          "connector shutdown occurs after its blocking process call returns and worker stops");
    check(afterShutdown->completedExecutions() == 1,
          "non-cooperative call returned exactly once");
    afterShutdown.reset();
    dispatcher.reset();
    check(connectorOwner.expired(),
          "connector ownership is released after dispatcher and lifecycle task complete");

    std::cout << "R26NonCooperativeLifecycleIntegrationTests passed; GUI heartbeat ticks: "
              << guiHeartbeat.load(std::memory_order_relaxed) << '\\n';
    return 0;
}

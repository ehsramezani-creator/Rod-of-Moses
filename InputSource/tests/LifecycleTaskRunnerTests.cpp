#include "LifecycleTaskRunner.h"

#include <QCoreApplication>
#include <QEvent>
#include <QEventLoop>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>

using namespace std::chrono_literals;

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
    inputsource::LifecycleTaskRunner runner;

    std::atomic_bool entered{ false };
    std::atomic_bool release{ false };
    std::atomic_bool returned{ false };
    bool guiEventHandled = false;
    bool ownerRetainedDuringBlock = false;
    bool duplicateTaskRejected = false;
    bool completionCalled = false;
    bool taskFailed = false;
    bool timedOut = false;

    auto retainedOwner = std::make_shared<int>(42);
    std::weak_ptr<int> weakOwner = retainedOwner;
    QEventLoop loop;

    const bool started = runner.start(
        [retainedOwner, &entered, &release, &returned]
        {
            entered.store(true, std::memory_order_release);
            while (!release.load(std::memory_order_acquire))
                std::this_thread::sleep_for(1ms);
            returned.store(true, std::memory_order_release);
        },
        [&loop, &completionCalled, &taskFailed](std::exception_ptr failure)
        {
            taskFailed = static_cast<bool>(failure);
            completionCalled = true;
            loop.quit();
        });
    retainedOwner.reset();

    check(started, "lifecycle task starts");
    QTimer::singleShot(100ms, &loop, [&]
    {
        guiEventHandled = true;
        ownerRetainedDuringBlock =
            entered.load(std::memory_order_acquire) &&
            !returned.load(std::memory_order_acquire) &&
            !weakOwner.expired() &&
            runner.isRunning();
        duplicateTaskRejected = !runner.start([] {}, {});
        release.store(true, std::memory_order_release);
    });
    QTimer::singleShot(5s, &loop, [&]
    {
        timedOut = true;
        release.store(true, std::memory_order_release);
    });

    loop.exec();

    check(guiEventHandled, "GUI event loop processes a timer while the task is blocked");
    check(ownerRetainedDuringBlock, "task owner remains alive while non-cooperative work is blocked");
    check(duplicateTaskRejected, "a second lifecycle task is rejected while one is active");
    check(returned.load(std::memory_order_acquire), "blocked task returns only after release");
    check(completionCalled, "completion is delivered after the worker finishes");
    check(!taskFailed, "successful task has no captured exception");
    check(!timedOut, "lifecycle task completes before the watchdog");
    check(!runner.isRunning(), "runner becomes idle after GUI completion");

    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    check(weakOwner.expired(), "captured owner is released after worker completion and thread cleanup");

    bool exceptionDelivered = false;
    QEventLoop exceptionLoop;
    check(runner.start(
        [] { throw std::runtime_error("expected lifecycle task failure"); },
        [&exceptionLoop, &exceptionDelivered](std::exception_ptr failure)
        {
            exceptionDelivered = static_cast<bool>(failure);
            exceptionLoop.quit();
        }), "runner accepts a new task after the previous task completes");
    exceptionLoop.exec();
    check(exceptionDelivered, "task exceptions are delivered to the completion callback");
    check(!runner.isRunning(), "runner returns to idle after exception completion");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    std::atomic_bool teardownTaskEntered{ false };
    std::atomic_bool teardownTaskReturned{ false };
    bool teardownCompletionCalled = false;
    {
        auto teardownRunner = std::make_unique<inputsource::LifecycleTaskRunner>();
        check(teardownRunner->start(
            [&teardownTaskEntered, &teardownTaskReturned]
            {
                teardownTaskEntered.store(true, std::memory_order_release);
                std::this_thread::sleep_for(100ms);
                teardownTaskReturned.store(true, std::memory_order_release);
            },
            [&teardownCompletionCalled](std::exception_ptr)
            {
                teardownCompletionCalled = true;
            }), "runner starts a task for emergency owner-teardown coverage");

        while (!teardownTaskEntered.load(std::memory_order_acquire))
            std::this_thread::sleep_for(1ms);

        // No event loop is running here, so emergency teardown must join
        // the worker and discard its undeliverable queued completion.
        teardownRunner.reset();
    }
    check(teardownTaskReturned.load(std::memory_order_acquire),
          "runner destruction waits until its active worker has returned");
    check(!teardownCompletionCalled,
          "emergency teardown discards the undeliverable GUI completion callback");

    std::cout << "All LifecycleTaskRunner tests passed.\n";
    return EXIT_SUCCESS;
}

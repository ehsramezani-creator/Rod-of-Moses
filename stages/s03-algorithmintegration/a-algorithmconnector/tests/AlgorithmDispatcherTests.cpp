#include "AlgorithmConnector/AlgorithmDispatcher.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <iostream>
#include <source_location>
#include <mutex>
#include <vector>
#include <cstdlib>
#include <memory>
#include <thread>

namespace
{
using namespace std::chrono_literals;

void check(bool value, const std::source_location location = std::source_location::current())
{
    if (!value)
    {
        std::cerr << "AlgorithmDispatcherTests check failed at line "
                  << location.line() << " in " << location.file_name() << '\\n';
        std::abort();
    }
}

std::shared_ptr<const rod::contracts::s02s03::FrameV1> makeFrame(std::uint64_t sequence)
{
    auto frame = std::make_shared<rod::contracts::s02s03::FrameV1>();
    frame->image = cv::Mat(2, 2, CV_8UC3, cv::Scalar(0, 0, 0));
    frame->pixelFormat = rod::contracts::s02s03::PixelFormatV1::BGR8;
    frame->colorSpace = rod::contracts::s02s03::ColorSpaceV1::BGR;
    frame->sessionId = "DispatcherTest";
    frame->sequence = sequence;
    return frame;
}

class CountingConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    explicit CountingConnector(std::string id, bool shouldThrow = false,
                               bool retainFrame = false)
        : shouldThrow_(shouldThrow), retainFrame_(retainFrame)
    {
        descriptor_.id = std::move(id);
        descriptor_.displayName = descriptor_.id;
    }

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }

    bool initialize() override
    {
        initialized.store(true);
        return true;
    }

    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input) override
    {
        if (shouldThrow_)
            throw std::runtime_error("intentional test failure");

        algorithm_connector::AlgorithmExecution execution;
        auto& result = execution.result;
        result.algorithmId = descriptor_.id;
        result.inputSequence = input.frame->sequence;
        result.succeeded = true;
        if (retainFrame_)
            retainedFrame = input.frame;
        processed.fetch_add(1);
        return execution;
    }

    void shutdown() noexcept override
    {
        stopped.store(true);
    }

    algorithm_connector::AlgorithmStatus status() const noexcept override
    {
        return {};
    }

    std::atomic<bool> initialized{false};
    std::atomic<bool> stopped{false};
    std::atomic<std::uint64_t> processed{0};
    std::shared_ptr<const rod::contracts::s02s03::FrameV1> retainedFrame;

private:
    algorithm_connector::AlgorithmDescriptor descriptor_;
    bool shouldThrow_ = false;
    bool retainFrame_ = false;
};

class BlockingConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    BlockingConnector()
    {
        descriptor_.id = "blocking";
        descriptor_.displayName = descriptor_.id;
    }

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }

    bool initialize() override { return true; }

    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input) override
    {
        if (input.frame->sequence == 1)
        {
            entered.store(true, std::memory_order_release);
            while (!release.load(std::memory_order_acquire))
                std::this_thread::sleep_for(1ms);
        }

        {
            std::lock_guard lock(mutex);
            sequences.push_back(input.frame->sequence);
            generations.push_back(input.generation);
        }

        algorithm_connector::AlgorithmExecution execution;
        auto& result = execution.result;
        result.algorithmId = descriptor_.id;
        result.inputSequence = input.frame->sequence;
        result.succeeded = true;
        return execution;
    }

    void shutdown() noexcept override
    {
        shutdownCalled.store(true, std::memory_order_release);
    }
    algorithm_connector::AlgorithmStatus status() const noexcept override { return {}; }

    std::atomic<bool> entered{false};
    std::atomic<bool> release{false};
    std::atomic<bool> shutdownCalled{false};
    std::mutex mutex;
    std::vector<std::uint64_t> sequences;
    std::vector<std::uint64_t> generations;

private:
    algorithm_connector::AlgorithmDescriptor descriptor_;
};

class CooperativeConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    CooperativeConnector()
    {
        descriptor_.id = "cooperative";
        descriptor_.displayName = "Cooperative cancellation test";
    }

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }
    bool initialize() override { return true; }
    bool supportsCooperativeCancellation() const noexcept override { return true; }
    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput&) override
    {
        return {};
    }
    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input,
        const algorithm_connector::AlgorithmExecutionContext& context) override
    {
        started.fetch_add(1, std::memory_order_release);
        while (!context.shouldStop())
            std::this_thread::sleep_for(1ms);

        algorithm_connector::AlgorithmExecution execution;
        execution.result.succeeded = true;
        execution.result.inputSequence = input.frame->sequence;
        return execution;
    }
    void shutdown() noexcept override {}
    algorithm_connector::AlgorithmStatus status() const noexcept override { return {}; }

    std::atomic<int> started{0};

private:
    algorithm_connector::AlgorithmDescriptor descriptor_;
};

bool waitFor(const std::function<bool()>& predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (predicate())
            return true;
        std::this_thread::sleep_for(2ms);
    }
    return predicate();
}

void testSourceTransitionCancelsCooperativeExecution()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto connector = std::make_shared<CooperativeConnector>();
    check(connector->supportsCooperativeCancellation());
    check(dispatcher.addConnector(connector));
    check(dispatcher.start());
    check(dispatcher.beginSourceSession() == 1);

    check(dispatcher.submit(makeFrame(1)) == 1);
    check(waitFor([&] { return connector->started.load(std::memory_order_acquire) == 1; }));
    check(dispatcher.submit(makeFrame(2)) == 1);

    auto transition = std::async(std::launch::async, [&]
    {
        return dispatcher.beginSourceSession();
    });
    check(transition.wait_for(2s) == std::future_status::ready);
    check(transition.get() == 2);
    // A queued old-generation frame may already have been dequeued while
    // the transition waits for the in-flight call to release the processing
    // gate. Its stale-discard metric is then recorded by the worker just after
    // the transition returns, rather than by queue.clear() inside the transition.
    check(waitFor([&]
    {
        return dispatcher.metrics("cooperative").staleDiscarded >= 2;
    }));
    const auto transitionMetrics = dispatcher.metrics("cooperative");
    std::cerr << "Cooperative transition metrics: cancelled="
              << transitionMetrics.cancelled
              << " staleDiscarded=" << transitionMetrics.staleDiscarded
              << " queueDepth=" << transitionMetrics.queueDepth
              << " processed=" << transitionMetrics.processed
              << " started=" << connector->started.load(std::memory_order_acquire)
              << '\n';
    check(transitionMetrics.cancelled >= 1);
    check(transitionMetrics.staleDiscarded >= 2);

    check(dispatcher.submit(makeFrame(3)) == 1);
    check(waitFor([&] { return connector->started.load(std::memory_order_acquire) == 2; }));
    const auto stopStart = std::chrono::steady_clock::now();
    dispatcher.stop();
    check(std::chrono::steady_clock::now() - stopStart < 2s);
    check(dispatcher.metrics("cooperative").cancelled >= 2);
}

void testCooperativeExecutionDeadlineIsClassified()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto connector = std::make_shared<CooperativeConnector>();
    algorithm_connector::AlgorithmWorkerConfig config;
    config.maxExecutionTime = 25ms;

    std::promise<algorithm_connector::AlgorithmExecution> delivered;
    auto received = delivered.get_future();
    dispatcher.setResultHandler([&](const algorithm_connector::AlgorithmExecution& execution)
    {
        delivered.set_value(execution);
    });
    check(dispatcher.addConnector(connector, config));
    check(dispatcher.start());
    check(dispatcher.beginSourceSession() == 1);
    check(dispatcher.submit(makeFrame(4)) == 1);
    check(received.wait_for(2s) == std::future_status::ready);
    const auto execution = received.get();
    check(!execution.result.succeeded);
    check(execution.result.outcome == algorithm_connector::AlgorithmExecutionOutcome::TimedOut);
    check(execution.result.message == "Execution deadline exceeded");
    check(dispatcher.metrics("cooperative").timedOut == 1);
    dispatcher.stop();
}

void testFanOutAndIndependentWorkers()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto first = std::make_shared<CountingConnector>("first");
    auto second = std::make_shared<CountingConnector>("second");

    check(dispatcher.addConnector(first));
    check(dispatcher.addConnector(second));
    check(dispatcher.start());
    check(first->initialized.load() && second->initialized.load());

    check(dispatcher.submit(makeFrame(100)) == 2);
    check(waitFor([&]
    {
        return first->processed.load() == 1 && second->processed.load() == 1;
    }));

    dispatcher.stop();
    check(first->stopped.load() && second->stopped.load());
    check(dispatcher.metrics("first").processed == 1);
    check(dispatcher.metrics("second").processed == 1);
    const auto firstMetrics = dispatcher.metrics("first");
    const auto secondMetrics = dispatcher.metrics("second");
    for (const auto& metrics : { firstMetrics, secondMetrics })
    {
        check(metrics.processingAttempts == 1);
        check(metrics.queueCapacity > 0);
        check(metrics.queueDepth == 0);
        check(metrics.queueHighWaterMark >= 1);
        check(metrics.totalQueueWaitNanoseconds > 0);
        check(metrics.maxQueueWaitNanoseconds > 0);
        check(metrics.totalProcessingNanoseconds > 0);
        check(metrics.maxProcessingNanoseconds > 0);
    }
    check(dispatcher.status("first").state == algorithm_connector::AlgorithmState::Stopped);
}

void testFaultIsolation()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto faulty = std::make_shared<CountingConnector>("faulty", true);
    auto healthy = std::make_shared<CountingConnector>("healthy");

    check(dispatcher.addConnector(faulty));
    check(dispatcher.addConnector(healthy));
    check(dispatcher.start());
    check(dispatcher.submit(makeFrame(200)) == 2);

    check(waitFor([&]
    {
        return dispatcher.status("faulty").state ==
                   algorithm_connector::AlgorithmState::Faulted &&
               healthy->processed.load() == 1;
    }));

    check(dispatcher.metrics("faulty").exceptions == 1);
    check(dispatcher.metrics("healthy").processed == 1);
    dispatcher.stop();
}

void testSourceTransitionDrainsQueuedFramesAndWaitsForInFlightWork()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto connector = std::make_shared<BlockingConnector>();
    std::mutex resultMutex;
    std::vector<std::uint64_t> resultGenerations;
    dispatcher.setResultHandler([&](const algorithm_connector::AlgorithmExecution& execution)
    {
        std::lock_guard lock(resultMutex);
        resultGenerations.push_back(execution.result.generation);
    });
    check(dispatcher.addConnector(connector));
    check(dispatcher.start());

    const auto firstGeneration = dispatcher.beginSourceSession();
    check(firstGeneration == 1);
    check(dispatcher.submit(makeFrame(1)) == 1);
    check(waitFor([&] { return connector->entered.load(std::memory_order_acquire); }));

    check(dispatcher.submit(makeFrame(2)) == 1);
    auto transition = std::async(std::launch::async, [&]
    {
        return dispatcher.beginSourceSession();
    });

    check(transition.wait_for(30ms) == std::future_status::timeout);
    connector->release.store(true, std::memory_order_release);
    const auto secondGeneration = transition.get();
    check(secondGeneration == 2);

    check(dispatcher.submit(makeFrame(3)) == 1);
    check(waitFor([&]
    {
        std::lock_guard lock(connector->mutex);
        return connector->sequences.size() == 2;
    }));
    check(waitFor([&]
    {
        std::lock_guard lock(resultMutex);
        return resultGenerations.size() == 1;
    }));

    {
        std::lock_guard lock(connector->mutex);
        std::cerr << "Observed connector sequences:";
        for (const auto sequence : connector->sequences)
            std::cerr << ' ' << sequence;
        std::cerr << "\\nObserved connector generations:";
        for (const auto generation : connector->generations)
            std::cerr << ' ' << generation;
        std::cerr << "\\nExpected generations: " << firstGeneration
                  << ' ' << secondGeneration << '\\n';
        check(connector->sequences.size() == 2);
        check(connector->sequences[0] == 1);
        check(connector->sequences[1] == 3);
        check(connector->generations[0] == firstGeneration);
        check(connector->generations[1] == secondGeneration);
    }
    {
        std::lock_guard lock(resultMutex);
        check(resultGenerations.size() == 1);
        check(resultGenerations[0] == secondGeneration);
    }

    dispatcher.stop();
}

void testEndSessionDrainsQueuedFramesAndAllowsNextSession()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto connector = std::make_shared<BlockingConnector>();
    check(dispatcher.addConnector(connector));
    check(dispatcher.start());

    const auto firstGeneration = dispatcher.beginSourceSession();
    check(firstGeneration == 1);
    check(dispatcher.submit(makeFrame(1)) == 1);
    check(waitFor([&] { return connector->entered.load(std::memory_order_acquire); }));

    check(dispatcher.submit(makeFrame(2)) == 1);
    auto ending = std::async(std::launch::async, [&]
    {
        return dispatcher.endSourceSession();
    });

    check(ending.wait_for(30ms) == std::future_status::timeout);
    connector->release.store(true, std::memory_order_release);
    const auto endedGeneration = ending.get();
    check(endedGeneration == 2);

    // A subsequent source starts a distinct generation after the end transition.
    const auto nextGeneration = dispatcher.beginSourceSession();
    check(nextGeneration == 3);
    check(dispatcher.submit(makeFrame(3)) == 1);

    check(waitFor([&]
    {
        std::lock_guard lock(connector->mutex);
        return connector->sequences.size() == 2;
    }));

    {
        std::lock_guard lock(connector->mutex);
        check(connector->sequences.size() == 2);
        check(connector->sequences[0] == 1);
        check(connector->sequences[1] == 3);
        check(connector->generations[0] == firstGeneration);
        check(connector->generations[1] == nextGeneration);
    }

    check(dispatcher.metrics("blocking").staleDiscarded == 2);
    check(dispatcher.metrics("blocking").cancelled == 1);
    dispatcher.stop();
}

void testRepeatedSourceSessionTransitionsRejectStaleWork()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto connector = std::make_shared<BlockingConnector>();
    std::mutex resultMutex;
    std::vector<std::uint64_t> resultGenerations;
    dispatcher.setResultHandler([&](const algorithm_connector::AlgorithmExecution& execution)
    {
        std::lock_guard lock(resultMutex);
        resultGenerations.push_back(execution.result.generation);
    });
    check(dispatcher.addConnector(connector));
    check(dispatcher.start());

    // Session A: hold one in-flight frame and queue another old-session frame.
    check(dispatcher.beginSourceSession() == 1);
    check(dispatcher.submit(makeFrame(1)) == 1);
    check(waitFor([&] { return connector->entered.load(std::memory_order_acquire); }));
    check(dispatcher.submit(makeFrame(2)) == 1);

    auto endingA = std::async(std::launch::async, [&]
    {
        return dispatcher.endSourceSession();
    });
    check(endingA.wait_for(30ms) == std::future_status::timeout);
    connector->release.store(true, std::memory_order_release);
    check(endingA.get() == 2);

    // Session B: the queued frame from A and A's delayed result must not cross.
    check(dispatcher.beginSourceSession() == 3);
    check(dispatcher.submit(makeFrame(3)) == 1);
    check(waitFor([&]
    {
        std::lock_guard lock(connector->mutex);
        if (connector->sequences.size() != 2)
            return false;
        std::lock_guard resultLock(resultMutex);
        return resultGenerations.size() == 1;
    }));

    // Reset is an end/begin pair and must advance exactly two generations.
    check(dispatcher.endSourceSession() == 4);
    check(dispatcher.beginSourceSession() == 5);
    check(dispatcher.submit(makeFrame(4)) == 1);
    check(waitFor([&]
    {
        std::lock_guard lock(connector->mutex);
        if (connector->sequences.size() != 3)
            return false;
        std::lock_guard resultLock(resultMutex);
        return resultGenerations.size() == 2;
    }));
    check(dispatcher.endSourceSession() == 6);

    {
        std::lock_guard lock(connector->mutex);
        check(connector->sequences.size() == 3);
        check(connector->sequences[0] == 1);
        check(connector->sequences[1] == 3);
        check(connector->sequences[2] == 4);
        check(connector->generations[0] == 1);
        check(connector->generations[1] == 3);
        check(connector->generations[2] == 5);
    }
    {
        std::lock_guard lock(resultMutex);
        check(resultGenerations.size() == 2);
        check(resultGenerations[0] == 3);
        check(resultGenerations[1] == 5);
    }
    check(dispatcher.metrics("blocking").staleDiscarded == 2);
    check(dispatcher.currentGeneration() == 6);
    dispatcher.stop();
}

void testStopCancelsInFlightWorkAndDiscardsQueuedFrames()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto connector = std::make_shared<BlockingConnector>();
    check(dispatcher.addConnector(connector));
    check(dispatcher.start());

    const auto generation = dispatcher.beginSourceSession();
    check(generation == 1);
    check(dispatcher.submit(makeFrame(1)) == 1);
    check(waitFor([&] { return connector->entered.load(std::memory_order_acquire); }));

    check(dispatcher.submit(makeFrame(2)) == 1);
    auto stopping = std::async(std::launch::async, [&]
    {
        dispatcher.stop();
    });

    check(stopping.wait_for(30ms) == std::future_status::timeout);
    connector->release.store(true, std::memory_order_release);
    stopping.get();

    {
        std::lock_guard lock(connector->mutex);
        check(connector->sequences.size() == 1);
        check(connector->sequences[0] == 1);
        check(connector->generations[0] == generation);
    }

    check(connector->shutdownCalled.load(std::memory_order_acquire));
    check(dispatcher.metrics("blocking").processed == 0);
    check(dispatcher.metrics("blocking").cancelled == 1);
    check(dispatcher.metrics("blocking").staleDiscarded == 1);
    check(dispatcher.status("blocking").state == algorithm_connector::AlgorithmState::Stopped);
}

void testDispatcherCanRestartAfterStop()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto connector = std::make_shared<CountingConnector>("restart");

    check(dispatcher.addConnector(connector));
    check(dispatcher.start());
    check(dispatcher.submit(makeFrame(1)) == 1);
    check(waitFor([&] { return connector->processed.load() == 1; }));

    dispatcher.stop();
    check(dispatcher.status("restart").state ==
          algorithm_connector::AlgorithmState::Stopped);

    check(dispatcher.start());
    check(dispatcher.submit(makeFrame(2)) == 1);
    check(waitFor([&] { return connector->processed.load() == 2; }));

    dispatcher.stop();
    check(dispatcher.metrics("restart").processed == 2);
}
void testIndependentWorkerLifecycleAndDynamicRegistration()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto first = std::make_shared<CountingConnector>("dynamic-first");
    auto second = std::make_shared<CountingConnector>("dynamic-second");
    auto third = std::make_shared<CountingConnector>("dynamic-third");

    check(dispatcher.addConnector(first));
    check(dispatcher.addConnector(second));
    const auto generationBefore = dispatcher.currentGeneration();

    check(dispatcher.startConnector("dynamic-first"));
    check(dispatcher.startConnector("dynamic-second"));
    check(dispatcher.submit(makeFrame(301)) == 2);
    check(waitFor([&]
    {
        return first->processed.load() == 1 && second->processed.load() == 1;
    }));

    check(dispatcher.stopConnector("dynamic-first"));
    check(dispatcher.status("dynamic-first").state ==
          algorithm_connector::AlgorithmState::Stopped);
    check(dispatcher.currentGeneration() == generationBefore);

    // Add and start a new algorithm while an existing peer remains active.
    check(dispatcher.addConnector(third));
    check(dispatcher.startConnector("dynamic-third"));
    check(dispatcher.submit(makeFrame(302)) == 2);
    check(waitFor([&]
    {
        return second->processed.load() == 2 && third->processed.load() == 1;
    }));

    // Removing a stopped worker must not disturb its running peers.
    check(dispatcher.removeConnector("dynamic-first"));
    check(dispatcher.status("dynamic-first").state ==
          algorithm_connector::AlgorithmState::Stopped);
    check(dispatcher.stopConnector("dynamic-second"));
    check(dispatcher.submit(makeFrame(303)) == 1);
    check(waitFor([&] { return third->processed.load() == 2; }));
    check(dispatcher.currentGeneration() == generationBefore);

    dispatcher.stop();
    check(second->stopped.load());
    check(third->stopped.load());
    check(dispatcher.removeConnector("dynamic-second"));
    check(dispatcher.removeConnector("dynamic-third"));
}

void testSingleWorkerStopDiscardsOnlyItsPendingQueue()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto blocking = std::make_shared<BlockingConnector>();
    auto peer = std::make_shared<CountingConnector>("stop-peer");

    check(dispatcher.addConnector(blocking));
    check(dispatcher.addConnector(peer));
    check(dispatcher.startConnector("blocking"));
    check(dispatcher.startConnector("stop-peer"));

    check(dispatcher.submit(makeFrame(1)) == 2);
    check(waitFor([&] { return blocking->entered.load(std::memory_order_acquire); }));
    check(dispatcher.submit(makeFrame(2)) == 2);
    check(waitFor([&] { return peer->processed.load() >= 1; }));

    auto stopping = std::async(std::launch::async, [&]
    {
        return dispatcher.stopConnector("blocking");
    });
    check(stopping.wait_for(30ms) == std::future_status::timeout);
    blocking->release.store(true, std::memory_order_release);
    check(stopping.get());

    {
        std::lock_guard lock(blocking->mutex);
        check(blocking->sequences.size() == 1);
        check(blocking->sequences.front() == 1);
    }
    check(dispatcher.status("blocking").state ==
          algorithm_connector::AlgorithmState::Stopped);

    // The peer remains enabled and continues to receive frames.
    const auto before = peer->processed.load();
    check(dispatcher.submit(makeFrame(3)) == 1);
    check(waitFor([&] { return peer->processed.load() == before + 1; }));
    dispatcher.stop();
}

void testConfigurationEpochIsCapturedAndPropagated()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto connector = std::make_shared<CountingConnector>("epoch-worker");
    std::mutex resultMutex;
    std::vector<std::uint64_t> resultEpochs;
    dispatcher.setResultHandler([&](const algorithm_connector::AlgorithmExecution& execution)
    {
        std::lock_guard lock(resultMutex);
        resultEpochs.push_back(execution.result.configurationEpoch);
    });

    check(dispatcher.addConnector(connector));
    check(dispatcher.configurationEpoch("epoch-worker") == 1);
    check(dispatcher.setConfigurationEpoch("epoch-worker", 42));
    check(dispatcher.configurationEpoch("epoch-worker") == 42);
    check(dispatcher.startConnector("epoch-worker"));
    check(!dispatcher.setConfigurationEpoch("epoch-worker", 43));
    check(dispatcher.submit(makeFrame(420)) == 1);
    check(waitFor([&]
    {
        std::lock_guard lock(resultMutex);
        return resultEpochs.size() == 1;
    }));
    {
        std::lock_guard lock(resultMutex);
        check(resultEpochs.front() == 42);
    }
    check(dispatcher.stopConnector("epoch-worker"));
    check(dispatcher.setConfigurationEpoch("epoch-worker", 43));
    check(dispatcher.configurationEpoch("epoch-worker") == 43);
    dispatcher.stop();
}

void testAggregateInFlightFrameByteBudget()
{
    algorithm_connector::AlgorithmDispatcherLimits limits;
    limits.maxInFlightFrameBytes = 12; // 2x2 CV_8UC3 frame
    algorithm_connector::AlgorithmDispatcher dispatcher(limits);
    auto connector = std::make_shared<BlockingConnector>();
    auto peer = std::make_shared<CountingConnector>("memory-peer");
    check(dispatcher.addConnector(connector));
    check(dispatcher.addConnector(peer));
    check(dispatcher.start());
    check(dispatcher.beginSourceSession() == 1);

    check(dispatcher.submit(makeFrame(1)) == 2);
    check(waitFor([&] { return connector->entered.load(std::memory_order_acquire); }));
    check(waitFor([&] { return peer->processed.load() == 1; }));
    // Fan-out shares one frame allocation and therefore one byte reservation.
    check(dispatcher.inFlightFrameBytes() == 12);

    // The in-flight frame consumes the complete dispatcher-wide byte budget.
    check(dispatcher.submit(makeFrame(2)) == 0);
    check(dispatcher.metrics("blocking").rejected == 1);
    check(dispatcher.metrics("memory-peer").rejected == 1);

    connector->release.store(true, std::memory_order_release);
    check(waitFor([&]
    {
        return dispatcher.metrics("blocking").processed == 1 &&
               dispatcher.inFlightFrameBytes() == 0;
    }));

    check(dispatcher.submit(makeFrame(3)) == 2);
    check(waitFor([&]
    {
        return dispatcher.metrics("blocking").processed == 2 &&
               peer->processed.load() == 2 &&
               dispatcher.inFlightFrameBytes() == 0;
    }));
    dispatcher.stop();
}

void testFrameByteReservationFollowsRetainedFrameReferences()
{
    algorithm_connector::AlgorithmDispatcherLimits limits;
    limits.maxInFlightFrameBytes = 12;
    algorithm_connector::AlgorithmDispatcher dispatcher(limits);
    auto connector = std::make_shared<CountingConnector>("retaining", false, true);
    check(dispatcher.addConnector(connector));
    check(dispatcher.start());
    check(dispatcher.beginSourceSession() == 1);

    check(dispatcher.submit(makeFrame(1)) == 1);
    check(waitFor([&] { return connector->processed.load() == 1; }));
    check(connector->retainedFrame != nullptr);
    check(dispatcher.inFlightFrameBytes() == 12);

    // A connector-held shared frame reference keeps the reservation alive.
    check(dispatcher.submit(makeFrame(2)) == 0);
    connector->retainedFrame.reset();
    check(waitFor([&] { return dispatcher.inFlightFrameBytes() == 0; }));

    check(dispatcher.submit(makeFrame(3)) == 1);
    check(waitFor([&] { return connector->processed.load() == 2; }));
    connector->retainedFrame.reset();
    check(waitFor([&] { return dispatcher.inFlightFrameBytes() == 0; }));
    dispatcher.stop();
}

void testMemoryBudgetUsesBackingAllocationAndRejectsExternalStorage()
{
    algorithm_connector::AlgorithmDispatcherLimits limits;
    limits.maxInFlightFrameBytes = 5000;
    algorithm_connector::AlgorithmDispatcher dispatcher(limits);
    auto connector = std::make_shared<CountingConnector>("backing-storage");
    check(dispatcher.addConnector(connector));
    check(dispatcher.start());
    check(dispatcher.beginSourceSession() == 1);

    // The visible 10x10 ROI is 3,000 bytes by rows*step, but its
    // 100x100 parent allocation is 30,000 bytes and must be budgeted.
    auto roiFrame = std::make_shared<rod::contracts::s02s03::FrameV1>();
    cv::Mat parent(100, 100, CV_8UC3, cv::Scalar(0, 0, 0));
    roiFrame->image = parent(cv::Rect(0, 0, 10, 10));
    roiFrame->pixelFormat = rod::contracts::s02s03::PixelFormatV1::BGR8;
    roiFrame->colorSpace = rod::contracts::s02s03::ColorSpaceV1::BGR;
    roiFrame->sessionId = "DispatcherROI";
    roiFrame->sequence = 1;
    check(roiFrame->isValid());
    check(dispatcher.submit(roiFrame) == 0);
    check(dispatcher.inFlightFrameBytes() == 0);
    check(dispatcher.metrics("backing-storage").rejected == 1);

    // OpenCV cannot report the backing allocation size for externally-owned
    // memory (u == nullptr); accepting it would make the hard budget unverifiable.
    std::vector<std::uint8_t> externalPixels(2U * 2U * 3U);
    auto externalFrame = std::make_shared<rod::contracts::s02s03::FrameV1>();
    externalFrame->image = cv::Mat(2, 2, CV_8UC3, externalPixels.data());
    externalFrame->pixelFormat = rod::contracts::s02s03::PixelFormatV1::BGR8;
    externalFrame->colorSpace = rod::contracts::s02s03::ColorSpaceV1::BGR;
    externalFrame->sessionId = "DispatcherExternal";
    externalFrame->sequence = 2;
    check(externalFrame->isValid());
    check(dispatcher.submit(externalFrame) == 0);
    check(dispatcher.inFlightFrameBytes() == 0);
    check(dispatcher.metrics("backing-storage").rejected == 2);

    dispatcher.stop();
}

void testDispatcherResourceBudgets()
{
    algorithm_connector::AlgorithmDispatcherLimits limits;
    limits.maxWorkers = 1;
    limits.maxQueueCapacityPerWorker = 2;
    limits.maxTotalQueueSlots = 2;
    algorithm_connector::AlgorithmDispatcher dispatcher(limits);

    algorithm_connector::AlgorithmWorkerConfig config;
    config.queueCapacity = 2;
    check(dispatcher.addConnector(
        std::make_shared<CountingConnector>("budget-first"), config));
    check(!dispatcher.addConnector(
        std::make_shared<CountingConnector>("budget-second"), config));

    algorithm_connector::AlgorithmDispatcherLimits aggregateLimits;
    aggregateLimits.maxWorkers = 4;
    aggregateLimits.maxQueueCapacityPerWorker = 4;
    aggregateLimits.maxTotalQueueSlots = 3;
    algorithm_connector::AlgorithmDispatcher aggregateDispatcher(aggregateLimits);
    config.queueCapacity = 2;
    check(aggregateDispatcher.addConnector(
        std::make_shared<CountingConnector>("aggregate-first"), config));
    check(!aggregateDispatcher.addConnector(
        std::make_shared<CountingConnector>("aggregate-second"), config));

    config.queueCapacity = 5;
    check(!aggregateDispatcher.addConnector(
        std::make_shared<CountingConnector>("oversized-queue"), config));
}

void testConfigurationValidation()
{
    algorithm_connector::AlgorithmDispatcher dispatcher;
    auto connector = std::make_shared<CountingConnector>("invalid");
    algorithm_connector::AlgorithmWorkerConfig config;
    config.queueCapacity = 0;
    check(!dispatcher.addConnector(connector, config));
    config.queueCapacity = 3;
    config.targetFps = -1.0;
    check(!dispatcher.addConnector(connector, config));
    config.targetFps = 0.0;
    config.maxExecutionTime = -1ms;
    check(!dispatcher.addConnector(connector, config));
}
} // namespace

int main()
{
    testSourceTransitionCancelsCooperativeExecution();
    testCooperativeExecutionDeadlineIsClassified();
    testFanOutAndIndependentWorkers();
    testFaultIsolation();
    testSourceTransitionDrainsQueuedFramesAndWaitsForInFlightWork();
    testEndSessionDrainsQueuedFramesAndAllowsNextSession();
    testRepeatedSourceSessionTransitionsRejectStaleWork();
    testStopCancelsInFlightWorkAndDiscardsQueuedFrames();
    testIndependentWorkerLifecycleAndDynamicRegistration();
    testSingleWorkerStopDiscardsOnlyItsPendingQueue();
    testConfigurationEpochIsCapturedAndPropagated();
    testConfigurationValidation();
    testAggregateInFlightFrameByteBudget();
    testFrameByteReservationFollowsRetainedFrameReferences();
    testDispatcherResourceBudgets();
    testMemoryBudgetUsesBackingAllocationAndRejectsExternalStorage();
    testDispatcherCanRestartAfterStop();
    return 0;
}

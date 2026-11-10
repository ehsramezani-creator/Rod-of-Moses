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

std::shared_ptr<const adaptor::NormalizedFrame> makeFrame(std::uint64_t sequence)
{
    auto frame = std::make_shared<adaptor::NormalizedFrame>();
    frame->image = cv::Mat(2, 2, CV_8UC3, cv::Scalar(0, 0, 0));
    frame->pixelFormat = adaptor::PixelFormat::BGR8;
    frame->colorSpace = adaptor::ColorSpace::BGR;
    frame->sourceName = "DispatcherTest";
    frame->sequence = sequence;
    return frame;
}

class CountingConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    explicit CountingConnector(std::string id, bool shouldThrow = false)
        : shouldThrow_(shouldThrow)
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

private:
    algorithm_connector::AlgorithmDescriptor descriptor_;
    bool shouldThrow_ = false;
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
        return resultGenerations.size() == 2;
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
        check(resultGenerations[0] == firstGeneration);
        check(resultGenerations[1] == secondGeneration);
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

    check(dispatcher.metrics("blocking").staleDiscarded == 1);
    dispatcher.stop();
}

void testStopWaitsForInFlightWorkAndDrainsQueuedFrames()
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
        check(connector->sequences.size() == 2);
        check(connector->sequences[0] == 1);
        check(connector->sequences[1] == 2);
        check(connector->generations[0] == generation);
        check(connector->generations[1] == generation);
    }

    check(connector->shutdownCalled.load(std::memory_order_acquire));
    check(dispatcher.metrics("blocking").processed == 2);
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
}
} // namespace

int main()
{
    testFanOutAndIndependentWorkers();
    testFaultIsolation();
    testSourceTransitionDrainsQueuedFramesAndWaitsForInFlightWork();
    testEndSessionDrainsQueuedFramesAndAllowsNextSession();
    testStopWaitsForInFlightWorkAndDrainsQueuedFrames();
    testConfigurationValidation();
    testDispatcherCanRestartAfterStop();
    return 0;
}

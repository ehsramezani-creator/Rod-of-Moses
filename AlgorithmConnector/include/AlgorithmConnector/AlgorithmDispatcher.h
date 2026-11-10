#pragma once

#include "AlgorithmConnector/BoundedFrameQueue.h"
#include "AlgorithmConnector/IAlgorithmConnector.h"
#include "AlgorithmConnector/AlgorithmMetrics.h"
#include "AlgorithmConnector/AlgorithmWorkerMetricsState.h"
#include "AlgorithmConnector/AlgorithmWorkerConfig.h"
#include "AlgorithmConnector/SourceSessionGate.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace algorithm_connector
{

class AlgorithmDispatcher final
{
public:
    using ResultHandler = std::function<void(const AlgorithmResult&)>;

    AlgorithmDispatcher() = default;
    AlgorithmDispatcher(const AlgorithmDispatcher&) = delete;
    AlgorithmDispatcher& operator=(const AlgorithmDispatcher&) = delete;

    ~AlgorithmDispatcher()
    {
        stop();
    }

    bool addConnector(std::shared_ptr<IAlgorithmConnector> connector,
                      AlgorithmWorkerConfig config = {})
    {
        if (!connector || !connector->descriptor().isValid())
            return false;
        if (!std::isfinite(config.targetFps) || config.targetFps < 0.0 ||
            config.queueCapacity == 0)
            return false;

        const std::string id = connector->descriptor().id;
        std::lock_guard lock(mutex_);
        if (started_ || stopping_ || workers_.contains(id))
            return false;

        auto worker = std::make_unique<Worker>(
            std::move(connector), config, resultHandler_);
        workers_.emplace(id, std::move(worker));
        return true;
    }

    void setResultHandler(ResultHandler handler)
    {
        std::lock_guard lock(mutex_);
        if (started_)
            throw std::logic_error("Result handler must be set before start");
        resultHandler_ = std::move(handler);
        for (auto& [id, worker] : workers_)
            worker->resultHandler = resultHandler_;
    }

    bool start()
    {
        std::lock_guard lock(mutex_);
        if (started_ || stopping_ || workers_.empty())
            return false;

        std::vector<Worker*> initialized;
        initialized.reserve(workers_.size());

        try
        {
            for (auto& [id, worker] : workers_)
            {
                worker->queue.reopen();
                worker->faulted.store(false, std::memory_order_relaxed);
                worker->nextEligible = {};
                if (!worker->connector->initialize())
                {
                    worker->setStatus(AlgorithmState::Faulted,
                                      "Connector initialization failed");
                    for (auto* item : initialized)
                        item->connector->shutdown();
                    return false;
                }
                worker->setStatus(AlgorithmState::Ready, "Ready");
                initialized.push_back(worker.get());
            }

            started_ = true;
            for (auto& [id, worker] : workers_)
            {
                worker->thread = std::jthread(
                    [item = worker.get(), gate = &sessionGate_.processingMutex(),
                     activeGeneration = &sessionGate_.generation(),
                     transitionPending = &sessionGate_.transitionPending()](std::stop_token token)
                    {
                        item->run(token, gate, activeGeneration, transitionPending);
                    });
            }
        }
        catch (...)
        {
            for (auto* item : initialized)
                item->connector->shutdown();
            started_ = false;
            throw;
        }
        return true;
    }

    // Start a new input-source session. The exclusive gate waits for every
    // already-started process/callback to finish, then invalidates queued work.
    std::uint64_t beginSourceSession()
    {
        return transitionSourceSession();
    }

    // Invalidate the final source session when its source is stopped.
    std::uint64_t endSourceSession()
    {
        return transitionSourceSession();
    }

    std::uint64_t currentGeneration() const noexcept
    {
        return sessionGate_.generation().load(std::memory_order_acquire);
    }

    // Fan-out is non-blocking with respect to connector processing. Each
    // worker owns its own bounded queue and scheduling clock. The shared gate
    // makes generation stamping atomic with respect to source transitions.
    std::size_t submit(std::shared_ptr<const adaptor::NormalizedFrame> frame)
    {
        if (!frame || !frame->isValid())
            return 0;

        std::shared_lock generationLock(sessionGate_.processingMutex());
        std::lock_guard lock(mutex_);
        if (!started_)
            return 0;

        const auto now = std::chrono::steady_clock::now();
        std::size_t accepted = 0;

        for (auto& [id, worker] : workers_)
        {
            if (worker->faulted.load(std::memory_order_relaxed))
                continue;

            worker->metrics.recordSubmitted();

            if (!worker->connector->descriptor().accepts(
                    frame->pixelFormat, frame->colorSpace))
            {
                worker->metrics.recordRejected();
                continue;
            }

            if (worker->config.targetFps > 0.0 &&
                now < worker->nextEligible)
            {
                worker->metrics.recordRejected();
                continue;
            }

            if (worker->config.targetFps > 0.0)
            {
                const auto interval = std::chrono::duration<double>(
                    1.0 / worker->config.targetFps);
                worker->nextEligible = now +
                    std::chrono::duration_cast<std::chrono::steady_clock::duration>(interval);
            }

            AlgorithmInput input;
            input.frame = frame;
            input.deliveredAt = now;
            input.generation = sessionGate_.generation().load(std::memory_order_acquire);

            switch (worker->queue.push(std::move(input), worker->config.queuePolicy))
            {
            case QueuePushResult::Enqueued:
                worker->metrics.recordEnqueued();
                ++accepted;
                break;
            case QueuePushResult::ReplacedOldest:
                worker->metrics.recordEnqueued();
                worker->metrics.recordReplaced();
                ++accepted;
                break;
            case QueuePushResult::RejectedFull:
            case QueuePushResult::Closed:
                worker->metrics.recordRejected();
                break;
            }
        }
        return accepted;
    }

    void stop() noexcept
    {
        std::vector<Worker*> stopping;
        {
            std::lock_guard lock(mutex_);
            if (!started_)
                return;

            started_ = false;
            stopping_ = true;
            stopping.reserve(workers_.size());
            for (auto& [id, worker] : workers_)
            {
                stopping.push_back(worker.get());
                // Closing wakes the worker and lets it drain queued frames.
                // Do not request stop here: that would abandon pending items.
                worker->queue.close();
            }
        }

        // Join outside the registry lock so callbacks can safely query status
        // or metrics while shutdown is waiting for in-flight processing.
        for (auto* worker : stopping)
        {
            if (worker->thread.joinable())
                worker->thread.join();

            // A faulted worker exits immediately; release any frames left in
            // its queue before releasing connector resources.
            AlgorithmInput discarded;
            while (worker->queue.tryPop(discarded))
                discarded = AlgorithmInput{};

            worker->connector->shutdown();
            if (!worker->faulted.load(std::memory_order_relaxed))
                worker->setStatus(AlgorithmState::Stopped, "Stopped");
        }

        {
            std::lock_guard lock(mutex_);
            stopping_ = false;
        }
    }

    AlgorithmMetrics metrics(const std::string& id) const
    {
        std::lock_guard lock(mutex_);
        const auto it = workers_.find(id);
        if (it == workers_.end())
            return {};
        return it->second->snapshot();
    }

    AlgorithmStatus status(const std::string& id) const
    {
        std::lock_guard lock(mutex_);
        const auto it = workers_.find(id);
        return it == workers_.end()
            ? AlgorithmStatus{AlgorithmState::Stopped, "Unknown connector"}
            : it->second->statusSnapshot();
    }

private:
    std::uint64_t transitionSourceSession()
    {
        // The gate waits for in-flight processing, advances the generation,
        // then clears queued frames under the established lock order.
        return sessionGate_.transition([this]
        {
            std::lock_guard lock(mutex_);
            for (auto& [id, worker] : workers_)
                worker->metrics.recordStaleDiscarded(
                    static_cast<std::uint64_t>(worker->queue.clear()));
        });
    }

    struct Worker final
    {
        Worker(std::shared_ptr<IAlgorithmConnector> value,
               AlgorithmWorkerConfig workerConfig,
               ResultHandler handler)
            : connector(std::move(value)),
              config(workerConfig),
              queue(workerConfig.queueCapacity),
              resultHandler(std::move(handler))
        {
        }

        void setStatus(AlgorithmState state, std::string message)
        {
            std::lock_guard lock(statusMutex);
            currentStatus.state = state;
            currentStatus.message = std::move(message);
        }

        AlgorithmStatus statusSnapshot() const
        {
            std::lock_guard lock(statusMutex);
            return currentStatus;
        }

        AlgorithmMetrics snapshot() const noexcept
        {
            return metrics.snapshot(queue.highWaterMark(), queue.size(),
                                    queue.capacity());
        }

        void run(std::stop_token token,
                 std::shared_mutex* gate,
                 const std::atomic<std::uint64_t>* activeGeneration,
                 const std::atomic<bool>* transitionPending) noexcept
        {
            processingGate = gate;
            generation = activeGeneration;
            setStatus(AlgorithmState::Running, "Running");
            AlgorithmInput input;

            while (queue.waitPop(token, input))
            {
                if (token.stop_requested())
                    break;

                // A worker may have popped an item just before a transition.
                // Acquire the shared gate before validating and hold it through
                // synchronous processing and result delivery. A transition that
                // wins the gate first makes this item stale and it is discarded.
                std::shared_lock generationLock(*processingGate, std::defer_lock);
                for (;;)
                {
                    while (transitionPending->load(std::memory_order_acquire))
                        transitionPending->wait(true, std::memory_order_acquire);

                    generationLock.lock();
                    if (!transitionPending->load(std::memory_order_acquire))
                        break;

                    generationLock.unlock();
                }

                if (input.generation != generation->load(std::memory_order_acquire))
                {
                    metrics.recordStaleDiscarded();
                    continue;
                }

                const auto processStart = std::chrono::steady_clock::now();
                const auto waitCount = std::chrono::duration_cast<std::chrono::nanoseconds>(processStart - input.deliveredAt).count();
                const auto waitNs = static_cast<std::uint64_t>(waitCount > 0 ? waitCount : 0);
                metrics.recordProcessingAttempt(waitNs);
                const auto recordDuration = [this, &processStart]() {
                    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - processStart).count();
                    const auto ns = static_cast<std::uint64_t>(elapsed > 0 ? elapsed : 0);
                    metrics.recordProcessingDuration(ns);
                };
                try
                {
                    AlgorithmResult result = connector->process(input);
                    recordDuration();
                    result.generation = input.generation;
                    metrics.recordProcessed(result.succeeded);

                    if (resultHandler)
                    {
                        try { resultHandler(result); }
                        catch (...) { /* Result observers cannot terminate a worker. */ }
                    }
                }
                catch (const std::exception& error)
                {
                    recordDuration();
                    metrics.recordException();
                    faulted.store(true, std::memory_order_relaxed);
                    setStatus(AlgorithmState::Faulted, error.what());
                    queue.close();
                    return;
                }
                catch (...)
                {
                    recordDuration();
                    metrics.recordException();
                    faulted.store(true, std::memory_order_relaxed);
                    setStatus(AlgorithmState::Faulted, "Unknown connector exception");
                    queue.close();
                    return;
                }
            }
        }

        std::shared_mutex* processingGate = nullptr;
        const std::atomic<std::uint64_t>* generation = nullptr;

        std::shared_ptr<IAlgorithmConnector> connector;
        AlgorithmWorkerConfig config;
        BoundedFrameQueue queue;
        ResultHandler resultHandler;
        std::jthread thread;
        std::chrono::steady_clock::time_point nextEligible{};

        mutable std::mutex statusMutex;
        AlgorithmStatus currentStatus{};

        std::atomic<bool> faulted{false};
        AlgorithmWorkerMetricsState metrics;
    };

    mutable std::mutex mutex_;
    SourceSessionGate sessionGate_;
    std::unordered_map<std::string, std::unique_ptr<Worker>> workers_;
    ResultHandler resultHandler_;
    bool started_ = false;
    bool stopping_ = false;
};

} // namespace algorithm_connector

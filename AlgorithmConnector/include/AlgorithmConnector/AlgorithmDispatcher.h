#pragma once

#include "AlgorithmConnector/BoundedFrameQueue.h"
#include "AlgorithmConnector/IAlgorithmConnector.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <limits>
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

struct AlgorithmWorkerConfig final
{
    double targetFps = 0.0; // 0 means process as fast as the worker can.
    std::size_t queueCapacity = BoundedFrameQueue::DefaultCapacity;
    AlgorithmQueuePolicy queuePolicy = AlgorithmQueuePolicy::Latest;
};

struct AlgorithmMetrics final
{
    std::uint64_t submitted = 0;
    std::uint64_t enqueued = 0;
    std::uint64_t replaced = 0;
    std::uint64_t rejected = 0;
    std::uint64_t processed = 0;
    std::uint64_t failed = 0;
    std::uint64_t exceptions = 0;
    std::uint64_t staleDiscarded = 0;
    std::uint64_t queueHighWaterMark = 0;
    std::uint64_t queueDepth = 0;
    std::uint64_t queueCapacity = 0;
    std::uint64_t processingAttempts = 0;
    std::uint64_t totalQueueWaitNanoseconds = 0;
    std::uint64_t maxQueueWaitNanoseconds = 0;
    std::uint64_t totalProcessingNanoseconds = 0;
    std::uint64_t maxProcessingNanoseconds = 0;
};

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
                    [item = worker.get(), gate = &processingGate_,
                     activeGeneration = &generation_,
                     transitionPending = &transitionPending_](std::stop_token token)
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
        return generation_.load(std::memory_order_acquire);
    }

    // Fan-out is non-blocking with respect to connector processing. Each
    // worker owns its own bounded queue and scheduling clock. The shared gate
    // makes generation stamping atomic with respect to source transitions.
    std::size_t submit(std::shared_ptr<const adaptor::NormalizedFrame> frame)
    {
        if (!frame || !frame->isValid())
            return 0;

        std::shared_lock generationLock(processingGate_);
        std::lock_guard lock(mutex_);
        if (!started_)
            return 0;

        const auto now = std::chrono::steady_clock::now();
        std::size_t accepted = 0;

        for (auto& [id, worker] : workers_)
        {
            if (worker->faulted.load(std::memory_order_relaxed))
                continue;

            worker->submitted.fetch_add(1, std::memory_order_relaxed);

            if (!worker->connector->descriptor().accepts(
                    frame->pixelFormat, frame->colorSpace))
            {
                worker->rejected.fetch_add(1, std::memory_order_relaxed);
                continue;
            }

            if (worker->config.targetFps > 0.0 &&
                now < worker->nextEligible)
            {
                worker->rejected.fetch_add(1, std::memory_order_relaxed);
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
            input.generation = generation_.load(std::memory_order_acquire);

            switch (worker->queue.push(std::move(input), worker->config.queuePolicy))
            {
            case QueuePushResult::Enqueued:
                worker->enqueued.fetch_add(1, std::memory_order_relaxed);
                ++accepted;
                break;
            case QueuePushResult::ReplacedOldest:
                worker->enqueued.fetch_add(1, std::memory_order_relaxed);
                worker->replaced.fetch_add(1, std::memory_order_relaxed);
                ++accepted;
                break;
            case QueuePushResult::RejectedFull:
            case QueuePushResult::Closed:
                worker->rejected.fetch_add(1, std::memory_order_relaxed);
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
        // Serialize transitions and announce intent before waiting for the
        // exclusive gate. Workers that have not started processing must yield
        // while a transition is pending, avoiding shared_mutex writer starvation.
        std::lock_guard transitionLock(transitionMutex_);
        transitionPending_.store(true, std::memory_order_release);

        std::unique_lock generationLock(processingGate_);
        const std::uint64_t current = generation_.load(std::memory_order_relaxed);
        if (current == std::numeric_limits<std::uint64_t>::max())
        {
            generationLock.unlock();
            transitionPending_.store(false, std::memory_order_release);
            transitionPending_.notify_all();
            throw std::overflow_error("Source generation counter exhausted");
        }

        const std::uint64_t next = current + 1;
        generation_.store(next, std::memory_order_release);

        // Lock order is processing gate -> dispatcher registry -> queue.
        // The worker never holds a queue lock while acquiring the gate.
        {
            std::lock_guard lock(mutex_);
            for (auto& [id, worker] : workers_)
                worker->staleDiscarded.fetch_add(
                    worker->queue.clear(), std::memory_order_relaxed);
        }

        generationLock.unlock();
        transitionPending_.store(false, std::memory_order_release);
        transitionPending_.notify_all();
        return next;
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
            return {
                submitted.load(std::memory_order_relaxed),
                enqueued.load(std::memory_order_relaxed),
                replaced.load(std::memory_order_relaxed),
                rejected.load(std::memory_order_relaxed),
                processed.load(std::memory_order_relaxed),
                failed.load(std::memory_order_relaxed),
                exceptions.load(std::memory_order_relaxed),
                staleDiscarded.load(std::memory_order_relaxed),
                static_cast<std::uint64_t>(queue.highWaterMark()),
                static_cast<std::uint64_t>(queue.size()),
                static_cast<std::uint64_t>(queue.capacity()),
                processingAttempts.load(std::memory_order_relaxed),
                totalQueueWaitNanoseconds.load(std::memory_order_relaxed),
                maxQueueWaitNanoseconds.load(std::memory_order_relaxed),
                totalProcessingNanoseconds.load(std::memory_order_relaxed),
                maxProcessingNanoseconds.load(std::memory_order_relaxed)
            };
        }

        static void updateMaximum(std::atomic<std::uint64_t>& target, std::uint64_t value) noexcept
        {
            auto current = target.load(std::memory_order_relaxed);
            while (current < value && !target.compare_exchange_weak(current, value, std::memory_order_relaxed)) {}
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
                    staleDiscarded.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }

                const auto processStart = std::chrono::steady_clock::now();
                const auto waitCount = std::chrono::duration_cast<std::chrono::nanoseconds>(processStart - input.deliveredAt).count();
                const auto waitNs = static_cast<std::uint64_t>(waitCount > 0 ? waitCount : 0);
                processingAttempts.fetch_add(1, std::memory_order_relaxed);
                totalQueueWaitNanoseconds.fetch_add(waitNs, std::memory_order_relaxed);
                updateMaximum(maxQueueWaitNanoseconds, waitNs);
                const auto recordDuration = [this, &processStart]() {
                    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - processStart).count();
                    const auto ns = static_cast<std::uint64_t>(elapsed > 0 ? elapsed : 0);
                    totalProcessingNanoseconds.fetch_add(ns, std::memory_order_relaxed);
                    updateMaximum(maxProcessingNanoseconds, ns);
                };
                try
                {
                    AlgorithmResult result = connector->process(input);
                    recordDuration();
                    result.generation = input.generation;
                    if (result.succeeded)
                        processed.fetch_add(1, std::memory_order_relaxed);
                    else
                        failed.fetch_add(1, std::memory_order_relaxed);

                    if (resultHandler)
                    {
                        try { resultHandler(result); }
                        catch (...) { /* Result observers cannot terminate a worker. */ }
                    }
                }
                catch (const std::exception& error)
                {
                    recordDuration();
                    exceptions.fetch_add(1, std::memory_order_relaxed);
                    faulted.store(true, std::memory_order_relaxed);
                    setStatus(AlgorithmState::Faulted, error.what());
                    queue.close();
                    return;
                }
                catch (...)
                {
                    recordDuration();
                    exceptions.fetch_add(1, std::memory_order_relaxed);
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
        std::atomic<std::uint64_t> submitted{0};
        std::atomic<std::uint64_t> enqueued{0};
        std::atomic<std::uint64_t> replaced{0};
        std::atomic<std::uint64_t> rejected{0};
        std::atomic<std::uint64_t> processed{0};
        std::atomic<std::uint64_t> failed{0};
        std::atomic<std::uint64_t> exceptions{0};
        std::atomic<std::uint64_t> staleDiscarded{0};
        std::atomic<std::uint64_t> processingAttempts{0};
        std::atomic<std::uint64_t> totalQueueWaitNanoseconds{0};
        std::atomic<std::uint64_t> maxQueueWaitNanoseconds{0};
        std::atomic<std::uint64_t> totalProcessingNanoseconds{0};
        std::atomic<std::uint64_t> maxProcessingNanoseconds{0};
    };

    mutable std::mutex mutex_;
    mutable std::shared_mutex processingGate_;
    std::mutex transitionMutex_;
    std::atomic<bool> transitionPending_{false};
    std::atomic<std::uint64_t> generation_{0};
    std::unordered_map<std::string, std::unique_ptr<Worker>> workers_;
    ResultHandler resultHandler_;
    bool started_ = false;
    bool stopping_ = false;
};

} // namespace algorithm_connector

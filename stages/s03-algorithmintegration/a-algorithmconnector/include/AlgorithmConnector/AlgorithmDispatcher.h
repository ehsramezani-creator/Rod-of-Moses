#pragma once

#include "AlgorithmConnector/BoundedFrameQueue.h"
#include "AlgorithmConnector/IAlgorithmConnector.h"
#include "AlgorithmConnector/AlgorithmMetrics.h"
#include "AlgorithmConnector/AlgorithmWorkerConfig.h"
#include "AlgorithmConnector/AlgorithmWorker.h"
#include "AlgorithmConnector/AlgorithmWorkerQueries.h"
#include "AlgorithmConnector/AlgorithmWorkerSubmission.h"
#include "AlgorithmConnector/AlgorithmWorkerSessionTransition.h"
#include "AlgorithmConnector/SourceSessionGate.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace algorithm_connector
{

struct AlgorithmDispatcherLimits final
{
    std::size_t maxWorkers = 32;
    std::size_t maxQueueCapacityPerWorker = 64;
    std::size_t maxTotalQueueSlots = 96;
    std::size_t maxInFlightFrameBytes = 512U * 1024U * 1024U;
};

class AlgorithmDispatcher final
{
public:
    using ResultHandler = std::function<void(const AlgorithmExecution&)>;

    explicit AlgorithmDispatcher(AlgorithmDispatcherLimits limits = {})
        : limits_(limits) {}
    AlgorithmDispatcher(const AlgorithmDispatcher&) = delete;
    AlgorithmDispatcher& operator=(const AlgorithmDispatcher&) = delete;
    ~AlgorithmDispatcher() { stop(); }

    bool addConnector(std::shared_ptr<IAlgorithmConnector> connector,
                      AlgorithmWorkerConfig config = {})
    {
        if (!connector || !connector->descriptor().isValid()) return false;
        if (!std::isfinite(config.targetFps) || config.targetFps < 0.0 ||
            config.queueCapacity == 0 ||
            config.queueCapacity > limits_.maxQueueCapacityPerWorker ||
            (config.maxExecutionTime &&
             *config.maxExecutionTime < std::chrono::milliseconds::zero()))
            return false;

        const std::string id = connector->descriptor().id;
        std::lock_guard lifecycleLock(lifecycleMutex_);
        std::lock_guard lock(mutex_);
        if (stopping_ || workers_.contains(id) ||
            limits_.maxWorkers == 0 || workers_.size() >= limits_.maxWorkers ||
            config.queueCapacity > limits_.maxTotalQueueSlots)
            return false;

        std::size_t reservedQueueSlots = 0;
        for (const auto& [workerId, worker] : workers_)
        {
            (void)workerId;
            if (worker->config.queueCapacity >
                limits_.maxTotalQueueSlots - reservedQueueSlots)
                return false;
            reservedQueueSlots += worker->config.queueCapacity;
        }
        if (config.queueCapacity > limits_.maxTotalQueueSlots - reservedQueueSlots)
            return false;

        auto worker = std::make_unique<AlgorithmWorker>(
            std::move(connector), config, resultHandler_);
        workers_.emplace(id, std::move(worker));
        return true;
    }

    // A worker must be stopped and joined before it can be removed.
    bool removeConnector(const std::string& id)
    {
        std::lock_guard lifecycleLock(lifecycleMutex_);
        std::lock_guard lock(mutex_);
        const auto it = workers_.find(id);
        if (it == workers_.end() || it->second->acceptingSubmissions ||
            it->second->thread.joinable())
            return false;
        workers_.erase(it);
        started_ = hasActiveWorkersLocked();
        return true;
    }

    void setResultHandler(ResultHandler handler)
    {
        std::lock_guard lifecycleLock(lifecycleMutex_);
        std::lock_guard lock(mutex_);
        if (hasActiveWorkersLocked() || stopping_)
            throw std::logic_error("Result handler cannot change while workers are active");
        resultHandler_ = std::move(handler);
        for (auto& [id, worker] : workers_) worker->resultHandler = resultHandler_;
    }

    // Starts every currently registered inactive worker. Existing per-worker
    // APIs allow algorithms to be added, started and stopped independently.
    bool start()
    {
        std::lock_guard lifecycleLock(lifecycleMutex_);
        std::vector<std::string> startedIds;
        {
            std::lock_guard lock(mutex_);
            if (stopping_ || hasActiveWorkersLocked() || workers_.empty())
                return false;
            startedIds.reserve(workers_.size());
            for (const auto& [id, worker] : workers_) startedIds.push_back(id);
        }

        for (const auto& id : startedIds)
        {
            if (!startWorker(id))
            {
                for (const auto& startedId : startedIds)
                    if (startedId != id) stopWorker(startedId);
                std::lock_guard lock(mutex_);
                started_ = hasActiveWorkersLocked();
                return false;
            }
        }
        std::lock_guard lock(mutex_);
        started_ = hasActiveWorkersLocked();
        return started_;
    }

    // Starts one connector without disturbing already-running peers.
    bool startConnector(const std::string& id)
    {
        std::lock_guard lifecycleLock(lifecycleMutex_);
        const bool result = startWorker(id);
        {
            std::lock_guard lock(mutex_);
            started_ = hasActiveWorkersLocked();
        }
        return result;
    }

    // Stops one connector, discarding queued frames and requesting cooperative
    // cancellation of its in-flight call. Non-cooperative calls must still return.
    bool stopConnector(const std::string& id)
    {
        std::lock_guard lifecycleLock(lifecycleMutex_);
        const bool result = stopWorker(id);
        {
            std::lock_guard lock(mutex_);
            started_ = hasActiveWorkersLocked();
        }
        return result;
    }

    std::uint64_t beginSourceSession()
    {
        return AlgorithmWorkerSessionTransition::apply(sessionGate_, workers_, mutex_);
    }
    std::uint64_t endSourceSession()
    {
        return AlgorithmWorkerSessionTransition::apply(sessionGate_, workers_, mutex_);
    }
    std::uint64_t currentGeneration() const noexcept
    {
        return sessionGate_.generation().load(std::memory_order_acquire);
    }

    // OpenCV backing-allocation bytes held by queued or executing submissions.
    std::size_t inFlightFrameBytes() const noexcept
    {
        return inFlightFrameBytes_->load(std::memory_order_acquire);
    }

    // Set the epoch before starting a worker (or while it is fully stopped).
    // The value is snapshotted into each AlgorithmInput at submission time.
    bool setConfigurationEpoch(const std::string& id, std::uint64_t epoch)
    {
        if (epoch == 0) return false;
        std::lock_guard lock(mutex_);
        const auto it = workers_.find(id);
        if (it == workers_.end() || it->second->acceptingSubmissions ||
            it->second->thread.joinable())
            return false;
        it->second->configurationEpoch = epoch;
        return true;
    }

    std::uint64_t configurationEpoch(const std::string& id) const
    {
        std::lock_guard lock(mutex_);
        const auto it = workers_.find(id);
        return it == workers_.end() ? 0 : it->second->configurationEpoch;
    }

    std::size_t submit(std::shared_ptr<const rod::contracts::s02s03::FrameV1> frame)
    {
        if (!frame || !frame->isValid()) return 0;
        std::shared_lock generationLock(sessionGate_.processingMutex());
        std::lock_guard lock(mutex_);
        if (!started_) return 0;
        const auto hasAcceptingWorker = std::any_of(
            workers_.begin(), workers_.end(),
            [](const auto& entry) { return entry.second->acceptingSubmissions; });
        if (!hasAcceptingWorker) return 0;

        // Budget the complete OpenCV backing allocation, not rows * step:
        // an ROI keeps its parent allocation alive and can be much smaller
        // than that allocation. Externally owned Mat storage has no reliable
        // allocation size in OpenCV, so reject it rather than undercount it.
        const auto* storage = frame->image.u;
        if (!storage || storage->size == 0)
            return rejectForMemoryBudgetLocked();
        const auto bytes = storage->size;
        auto usage = inFlightFrameBytes_;
        auto current = usage->load(std::memory_order_acquire);
        for (;;)
        {
            if (bytes > limits_.maxInFlightFrameBytes ||
                current > limits_.maxInFlightFrameBytes - bytes)
                return rejectForMemoryBudgetLocked();
            if (usage->compare_exchange_weak(current, current + bytes,
                    std::memory_order_acq_rel, std::memory_order_acquire))
                break;
        }

        std::shared_ptr<const FrameMemoryLease> lease;
        try
        {
            lease = std::make_shared<FrameMemoryLease>(frame, usage, bytes);
        }
        catch (const std::bad_alloc&)
        {
            usage->fetch_sub(bytes, std::memory_order_acq_rel);
            return rejectForMemoryBudgetLocked();
        }

        // Alias the frame through the lease control block so connectors that
        // retain a shared frame reference also retain its byte reservation.
        const std::shared_ptr<const rod::contracts::s02s03::FrameV1> budgetedFrame(
            lease, frame.get());

        const auto now = std::chrono::steady_clock::now();
        std::size_t accepted = 0;
        for (auto& [id, worker] : workers_)
        {
            (void)id;
            if (!worker->acceptingSubmissions) continue;
            if (submitFrameToWorker(*worker, budgetedFrame, now,
                    sessionGate_.generation().load(std::memory_order_acquire),
                    worker->configurationEpoch, lease))
                ++accepted;
        }
        return accepted;
    }

    // Stops all workers without allocating temporary storage. The lifecycle
    // mutex keeps the worker map stable while joins happen outside mutex_.
    void stop() noexcept
    {
        std::lock_guard lifecycleLock(lifecycleMutex_);
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
            started_ = false;
            for (auto& [id, worker] : workers_)
            {
                (void)id;
                worker->acceptingSubmissions = false;
                worker->queue.close();
                worker->metrics.recordStaleDiscarded(
                    static_cast<std::uint64_t>(worker->queue.clear()));
            }
        }

        // Request stop outside mutex_: stop callbacks are user code and may
        // query dispatcher state. lifecycleMutex_ keeps worker objects stable.
        for (auto& [id, worker] : workers_)
        {
            (void)id;
            worker->requestActiveExecutionStop();
            worker->thread.request_stop();
        }

        for (auto& [id, worker] : workers_)
        {
            (void)id;
            const bool hadWorkerThread = worker->thread.joinable();
            if (hadWorkerThread)
            {
                // Destruction or global stop from a worker callback is not a
                // supported lifetime pattern. Avoid self-join termination;
                // the owner must keep the dispatcher alive until callbacks return.
                if (worker->thread.get_id() == std::this_thread::get_id())
                    continue;
                try { worker->thread.join(); }
                catch (...) { continue; }
            }
            AlgorithmInput discarded;
            while (worker->queue.tryPop(discarded))
                discarded = AlgorithmInput{};
            if (hadWorkerThread)
                worker->connector->shutdown();
            if (!worker->faulted.load(std::memory_order_relaxed) && hadWorkerThread)
                worker->setStatus(AlgorithmState::Stopped, "Stopped");
        }

        {
            std::lock_guard lock(mutex_);
            stopping_ = false;
        }
    }

    AlgorithmMetrics metrics(const std::string& id) const
    {
        return AlgorithmWorkerQueries::metrics(workers_, mutex_, id);
    }
    AlgorithmStatus status(const std::string& id) const
    {
        return AlgorithmWorkerQueries::status(workers_, mutex_, id);
    }

private:
    bool hasActiveWorkersLocked() const
    {
        for (const auto& [id, worker] : workers_)
            if (worker->acceptingSubmissions) return true;
        return false;
    }

    bool startWorker(const std::string& id)
    {
        AlgorithmWorker* worker = nullptr;
        {
            std::lock_guard lock(mutex_);
            const auto it = workers_.find(id);
            if (it == workers_.end() || stopping_) return false;
            worker = it->second.get();
            if (worker->acceptingSubmissions || worker->thread.joinable())
                return false;
        }

        worker->queue.reopen();
        worker->faulted.store(false, std::memory_order_relaxed);
        worker->nextEligible = {};
        try
        {
            if (!worker->connector->initialize())
            {
                worker->connector->shutdown();
                worker->faulted.store(true, std::memory_order_relaxed);
                worker->setStatus(AlgorithmState::Faulted,
                                  "Connector initialization failed");
                return false;
            }
            worker->setStatus(AlgorithmState::Ready, "Ready");
            worker->thread = std::jthread(
                [item = worker, gate = &sessionGate_.processingMutex(),
                 activeGeneration = &sessionGate_.generation(),
                 transitionPending = &sessionGate_.transitionPending()](std::stop_token token)
                {
                    item->run(token, gate, activeGeneration, transitionPending);
                });
        }
        catch (const std::exception& error)
        {
            worker->connector->shutdown();
            worker->faulted.store(true, std::memory_order_relaxed);
            worker->setStatus(AlgorithmState::Faulted, error.what());
            return false;
        }
        catch (...)
        {
            worker->connector->shutdown();
            worker->faulted.store(true, std::memory_order_relaxed);
            worker->setStatus(AlgorithmState::Faulted, "Worker start failed");
            return false;
        }

        {
            std::lock_guard lock(mutex_);
            worker->acceptingSubmissions = true;
        }
        return true;
    }

    bool stopWorker(const std::string& id, bool discardPending = true) noexcept
    {
        AlgorithmWorker* worker = nullptr;
        {
            std::lock_guard lock(mutex_);
            const auto it = workers_.find(id);
            if (it == workers_.end()) return false;
            worker = it->second.get();
            if (worker->thread.joinable() &&
                worker->thread.get_id() == std::this_thread::get_id())
                return false;
            if (!worker->acceptingSubmissions && !worker->thread.joinable())
                return false;
            worker->acceptingSubmissions = false;
            worker->queue.close();
            if (discardPending)
                worker->metrics.recordStaleDiscarded(
                    static_cast<std::uint64_t>(worker->queue.clear()));
        }

        // Do not invoke stop callbacks while holding the registry mutex.
        worker->requestActiveExecutionStop();
        worker->thread.request_stop();
        if (worker->thread.joinable())
        {
            try { worker->thread.join(); }
            catch (...) { return false; }
        }
        worker->connector->shutdown();
        if (!worker->faulted.load(std::memory_order_relaxed))
            worker->setStatus(AlgorithmState::Stopped, "Stopped");
        return true;
    }

private:
    std::size_t rejectForMemoryBudgetLocked() noexcept
    {
        for (auto& [id, worker] : workers_)
        {
            (void)id;
            if (worker->acceptingSubmissions)
            {
                worker->metrics.recordSubmitted();
                worker->metrics.recordRejected();
            }
        }
        return 0;
    }

    mutable std::mutex mutex_;
    // Serializes add/remove/start/stop operations; never held by frame workers.
    std::mutex lifecycleMutex_;
    SourceSessionGate sessionGate_;
    std::unordered_map<std::string, std::unique_ptr<AlgorithmWorker>> workers_;
    AlgorithmDispatcherLimits limits_;
    std::shared_ptr<std::atomic<std::size_t>> inFlightFrameBytes_ =
        std::make_shared<std::atomic<std::size_t>>(0);
    ResultHandler resultHandler_;
    bool started_ = false;
    bool stopping_ = false;
};

} // namespace algorithm_connector

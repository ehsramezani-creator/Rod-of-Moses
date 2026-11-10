#pragma once

#include "AlgorithmConnector/BoundedFrameQueue.h"
#include "AlgorithmConnector/IAlgorithmConnector.h"
#include "AlgorithmConnector/AlgorithmMetrics.h"
#include "AlgorithmConnector/AlgorithmWorkerConfig.h"
#include "AlgorithmConnector/AlgorithmWorker.h"
#include "AlgorithmConnector/AlgorithmWorkerLifecycle.h"
#include "AlgorithmConnector/AlgorithmWorkerSubmission.h"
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
#include <unordered_map>
#include <utility>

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
        return AlgorithmWorkerLifecycle::start(
            workers_, mutex_, started_, stopping_, sessionGate_);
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

    // Fan-out is non-blocking with respect to connector processing.
    // Each worker applies its own acceptance, rate-limit, and queue policy.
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
            if (submitFrameToWorker(
                    *worker, frame, now,
                    sessionGate_.generation().load(std::memory_order_acquire)))
                ++accepted;
        }
        return accepted;
    }

    void stop() noexcept
    {
        AlgorithmWorkerLifecycle::stop(workers_, mutex_, started_, stopping_);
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

    using Worker = AlgorithmWorker;

    mutable std::mutex mutex_;
    SourceSessionGate sessionGate_;
    std::unordered_map<std::string, std::unique_ptr<Worker>> workers_;
    ResultHandler resultHandler_;
    bool started_ = false;
    bool stopping_ = false;
};

} // namespace algorithm_connector

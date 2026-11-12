#pragma once

#include "AlgorithmConnector/AlgorithmWorkerConfig.h"
#include "AlgorithmConnector/AlgorithmWorkerMetricsState.h"
#include "AlgorithmConnector/BoundedFrameQueue.h"
#include "AlgorithmConnector/IAlgorithmConnector.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
namespace algorithm_connector
{
struct AlgorithmWorker final
{
    AlgorithmWorker(std::shared_ptr<IAlgorithmConnector> value,
           AlgorithmWorkerConfig workerConfig,
           std::function<void(const AlgorithmExecution&)> handler)
        : connector(std::move(value)), config(workerConfig),
          queue(workerConfig.queueCapacity), resultHandler(std::move(handler)) {}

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
        return metrics.snapshot(queue.highWaterMark(), queue.size(), queue.capacity());
    }

    void run(std::stop_token token, std::shared_mutex* gate,
             const std::atomic<std::uint64_t>* activeGeneration,
             const std::atomic<bool>* transitionPending) noexcept
    {
        processingGate = gate;
        generation = activeGeneration;
        setStatus(AlgorithmState::Running, "Running");
        AlgorithmInput input;
        while (queue.waitPop(token, input))
        {
            if (token.stop_requested()) break;
            std::shared_lock generationLock(*processingGate, std::defer_lock);
            for (;;)
            {
                while (transitionPending->load(std::memory_order_acquire))
                    transitionPending->wait(true, std::memory_order_acquire);
                generationLock.lock();
                if (!transitionPending->load(std::memory_order_acquire)) break;
                generationLock.unlock();
            }
            if (input.generation != generation->load(std::memory_order_acquire))
            {
                metrics.recordStaleDiscarded();
                continue;
            }
            const auto processStart = std::chrono::steady_clock::now();
            const auto waitCount = std::chrono::duration_cast<std::chrono::nanoseconds>(
                processStart - input.deliveredAt).count();
            metrics.recordProcessingAttempt(static_cast<std::uint64_t>(waitCount > 0 ? waitCount : 0));
            const auto recordDuration = [this, &processStart]()
            {
                const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - processStart).count();
                metrics.recordProcessingDuration(static_cast<std::uint64_t>(elapsed > 0 ? elapsed : 0));
            };
            try
            {
                AlgorithmExecution execution = connector->process(input);
                recordDuration();
                auto& result = execution.result;
                result.algorithmId = connector->descriptor().id;
                result.inputSequence = input.frame->sequence;
                result.generation = input.generation;
                result.configurationEpoch = input.configurationEpoch;
                result.capturedAt = input.frame->capturedAt;
                metrics.recordProcessed(result.succeeded);
                // The source-generation lock protects processing itself, not
                // observer delivery. Release it before invoking user code so a
                // callback may safely begin/end a source session.
                generationLock.unlock();
                if (resultHandler)
                {
                    try { resultHandler(execution); }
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
    std::function<void(const AlgorithmExecution&)> resultHandler;
    std::jthread thread;
    // Protected by AlgorithmDispatcher's registry mutex.
    bool acceptingSubmissions = false;
    // Protected by AlgorithmDispatcher's registry mutex.
    std::uint64_t configurationEpoch = 1;
    std::chrono::steady_clock::time_point nextEligible{};
    mutable std::mutex statusMutex;
    AlgorithmStatus currentStatus{};
    std::atomic<bool> faulted{false};
    AlgorithmWorkerMetricsState metrics;
};
} // namespace algorithm_connector

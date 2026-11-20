#pragma once

#include "AlgorithmConnector/AlgorithmExecutionContext.h"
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
#include <optional>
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

    std::shared_ptr<std::stop_source> activeExecutionSource() const noexcept
    {
        std::lock_guard lock(executionCancellationMutex);
        return activeExecutionCancellation;
    }

    void requestActiveExecutionStop() noexcept
    {
        const auto source = activeExecutionSource();
        if (source)
            source->request_stop();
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
            metrics.recordProcessingAttempt(
                static_cast<std::uint64_t>(waitCount > 0 ? waitCount : 0));
            const auto recordDuration = [this, &processStart]()
            {
                const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - processStart).count();
                metrics.recordProcessingDuration(
                    static_cast<std::uint64_t>(elapsed > 0 ? elapsed : 0));
            };

            auto executionStop = std::make_shared<std::stop_source>();
            {
                std::lock_guard lock(executionCancellationMutex);
                activeExecutionCancellation = executionStop;
            }
            // Close the race where a transition starts after the generation
            // lock was acquired but before the active cancellation source was set.
            if (transitionPending->load(std::memory_order_acquire))
                executionStop->request_stop();

            [[maybe_unused]] std::stop_callback workerStopCallback(token, [executionStop]
            {
                executionStop->request_stop();
            });

            std::optional<std::chrono::steady_clock::time_point> deadline;
            if (config.maxExecutionTime)
                deadline = processStart + *config.maxExecutionTime;
            const AlgorithmExecutionContext context(executionStop->get_token(), deadline);

            AlgorithmExecution execution;
            try
            {
                execution = connector->process(input, context);
            }
            catch (const std::exception& error)
            {
                recordDuration();
                clearActiveExecution(executionStop);
                input.memoryLease.reset();
                input.frame.reset();
                if (transitionPending->load(std::memory_order_acquire) ||
                    input.generation != generation->load(std::memory_order_acquire))
                {
                    metrics.recordCancelled();
                    metrics.recordStaleDiscarded();
                    generationLock.unlock();
                    continue;
                }
                if (token.stop_requested())
                {
                    metrics.recordCancelled();
                    generationLock.unlock();
                    continue;
                }
                if (context.deadlineExceeded())
                {
                    metrics.recordTimedOut();
                    generationLock.unlock();
                    continue;
                }
                metrics.recordException();
                faulted.store(true, std::memory_order_relaxed);
                setStatus(AlgorithmState::Faulted, error.what());
                queue.close();
                return;
            }
            catch (...)
            {
                recordDuration();
                clearActiveExecution(executionStop);
                input.memoryLease.reset();
                input.frame.reset();
                if (transitionPending->load(std::memory_order_acquire) ||
                    input.generation != generation->load(std::memory_order_acquire))
                {
                    metrics.recordCancelled();
                    metrics.recordStaleDiscarded();
                    generationLock.unlock();
                    continue;
                }
                if (token.stop_requested())
                {
                    metrics.recordCancelled();
                    generationLock.unlock();
                    continue;
                }
                if (context.deadlineExceeded())
                {
                    metrics.recordTimedOut();
                    generationLock.unlock();
                    continue;
                }
                metrics.recordException();
                faulted.store(true, std::memory_order_relaxed);
                setStatus(AlgorithmState::Faulted, "Unknown connector exception");
                queue.close();
                return;
            }

            recordDuration();
            auto& result = execution.result;
            result.algorithmId = connector->descriptor().id;
            result.inputSequence = input.frame->sequence;
            result.generation = input.generation;
            result.configurationEpoch = input.configurationEpoch;
            result.capturedAt = input.frame->capturedAt;

            // The execution has finished; release pixel memory before the
            // worker waits for another queue item.
            input.memoryLease.reset();
            input.frame.reset();

            const bool sourceInvalidated =
                transitionPending->load(std::memory_order_acquire) ||
                input.generation != generation->load(std::memory_order_acquire);
            const bool workerStopping = token.stop_requested();
            const bool deadlineExpired = context.deadlineExceeded();
            clearActiveExecution(executionStop);

            if (sourceInvalidated)
            {
                result.succeeded = false;
                result.outcome = AlgorithmExecutionOutcome::Stale;
                metrics.recordCancelled();
                metrics.recordStaleDiscarded();
                generationLock.unlock();
                continue;
            }
            if (workerStopping || executionStop->stop_requested())
            {
                result.succeeded = false;
                result.outcome = AlgorithmExecutionOutcome::Cancelled;
                metrics.recordCancelled();
                generationLock.unlock();
                continue;
            }
            if (deadlineExpired)
            {
                result.succeeded = false;
                result.outcome = AlgorithmExecutionOutcome::TimedOut;
                result.message = "Execution deadline exceeded";
                metrics.recordTimedOut();
            }
            else
            {
                result.outcome = result.succeeded
                    ? AlgorithmExecutionOutcome::Succeeded
                    : AlgorithmExecutionOutcome::Failed;
            }

            // Observer delivery is outside the generation lock so callbacks
            // may safely begin/end a source session. Recheck after releasing
            // the lock to reject a transition that began during result finalization.
            generationLock.unlock();
            if (transitionPending->load(std::memory_order_acquire) ||
                input.generation != generation->load(std::memory_order_acquire))
            {
                metrics.recordCancelled();
                metrics.recordStaleDiscarded();
                continue;
            }
            if (token.stop_requested() || executionStop->stop_requested())
            {
                metrics.recordCancelled();
                continue;
            }
            if (!deadlineExpired)
                metrics.recordProcessed(result.succeeded);
            if (resultHandler)
            {
                try { resultHandler(execution); }
                catch (...) { /* Result observers cannot terminate a worker. */ }
            }
        }
    }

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

private:
    void clearActiveExecution(const std::shared_ptr<std::stop_source>& source) noexcept
    {
        std::lock_guard lock(executionCancellationMutex);
        if (activeExecutionCancellation == source)
            activeExecutionCancellation.reset();
    }

    std::shared_mutex* processingGate = nullptr;
    const std::atomic<std::uint64_t>* generation = nullptr;
    mutable std::mutex executionCancellationMutex;
    std::shared_ptr<std::stop_source> activeExecutionCancellation;
};
} // namespace algorithm_connector

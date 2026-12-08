#pragma once

#include "AlgorithmConnector/AlgorithmWorker.h"
#include "AlgorithmConnector/SourceSessionGate.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace algorithm_connector
{

// Owns start/stop sequencing for the dispatcher's registered workers.
class AlgorithmWorkerLifecycle final
{
public:
    using WorkerMap =
        std::unordered_map<std::string, std::unique_ptr<AlgorithmWorker>>;

    static bool start(WorkerMap& workers,
                      std::mutex& registryMutex,
                      bool& started,
                      bool& stopping,
                      SourceSessionGate& sessionGate)
    {
        std::lock_guard lock(registryMutex);
        if (started || stopping || workers.empty())
            return false;

        std::vector<AlgorithmWorker*> initialized;
        initialized.reserve(workers.size());

        try
        {
            for (auto& [id, worker] : workers)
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

            started = true;
            for (auto& [id, worker] : workers)
            {
                worker->thread = std::jthread(
                    [item = worker.get(), gate = &sessionGate.processingMutex(),
                     activeGeneration = &sessionGate.generation(),
                     transitionPending = &sessionGate.transitionPending()](std::stop_token token)
                    {
                        item->run(token, gate, activeGeneration, transitionPending);
                    });
            }
        }
        catch (...)
        {
            for (auto* item : initialized)
                item->connector->shutdown();
            started = false;
            throw;
        }
        return true;
    }

    static void stop(WorkerMap& workers,
                     std::mutex& registryMutex,
                     bool& started,
                     bool& stopping) noexcept
    {
        std::vector<AlgorithmWorker*> stoppingWorkers;
        {
            std::lock_guard lock(registryMutex);
            if (!started)
                return;

            started = false;
            stopping = true;
            stoppingWorkers.reserve(workers.size());
            for (auto& [id, worker] : workers)
            {
                stoppingWorkers.push_back(worker.get());
                worker->queue.close();
                worker->metrics.recordStaleDiscarded(
                    static_cast<std::uint64_t>(worker->queue.clear()));
            }
        }

        // Stop callbacks execute outside the registry lock.
        for (auto* worker : stoppingWorkers)
        {
            worker->requestActiveExecutionStop();
            worker->thread.request_stop();
        }

        // Join outside the registry lock so callbacks may query status/metrics.
        for (auto* worker : stoppingWorkers)
        {
            if (worker->thread.joinable())
                worker->thread.join();

            AlgorithmInput discarded;
            while (worker->queue.tryPop(discarded))
                discarded = AlgorithmInput{};

            worker->connector->shutdown();
            if (!worker->faulted.load(std::memory_order_relaxed))
                worker->setStatus(AlgorithmState::Stopped, "Stopped");
        }

        {
            std::lock_guard lock(registryMutex);
            stopping = false;
        }
    }
};

} // namespace algorithm_connector

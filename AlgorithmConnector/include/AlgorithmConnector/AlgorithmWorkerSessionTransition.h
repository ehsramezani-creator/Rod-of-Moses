#pragma once

#include "AlgorithmConnector/SourceSessionGate.h"

#include <cstdint>
#include <mutex>

namespace algorithm_connector
{

// Advances the source generation and clears frames from the previous session.
class AlgorithmWorkerSessionTransition final
{
public:
    template <typename WorkerMap>
    static std::uint64_t apply(SourceSessionGate& gate,
                               WorkerMap& workers,
                               std::mutex& registryMutex)
    {
        return gate.transition(
            [&workers, &registryMutex]
            {
                std::lock_guard lock(registryMutex);
                for (auto& [id, worker] : workers)
                {
                    (void)id;
                    worker->requestActiveExecutionStop();
                }
            },
            [&workers, &registryMutex]
            {
                std::lock_guard lock(registryMutex);
                for (auto& [id, worker] : workers)
                    worker->metrics.recordStaleDiscarded(
                        static_cast<std::uint64_t>(worker->queue.clear()));
            });
    }
};

} // namespace algorithm_connector

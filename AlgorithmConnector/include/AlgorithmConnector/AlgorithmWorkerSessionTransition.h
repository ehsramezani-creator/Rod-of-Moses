#pragma once

#include "AlgorithmConnector/SourceSessionGate.h"

#include <cstdint>
#include <mutex>\n#include <memory>\n#include <vector>\n#include <stop_token>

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
                std::vector<std::shared_ptr<std::stop_source>> activeSources;
                {
                    std::lock_guard lock(registryMutex);
                    activeSources.reserve(workers.size());
                    for (auto& [id, worker] : workers)
                    {
                        (void)id;
                        if (auto source = worker->activeExecutionSource())
                            activeSources.push_back(std::move(source));
                    }
                }
                for (const auto& source : activeSources)
                    source->request_stop();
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

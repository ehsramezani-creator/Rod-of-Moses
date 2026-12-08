#pragma once

#include "AlgorithmConnector/AlgorithmMetrics.h"
#include "AlgorithmConnector/AlgorithmStatus.h"

#include <mutex>
#include <string>

namespace algorithm_connector
{

// Read-only lookup of one registered worker's public diagnostics.
class AlgorithmWorkerQueries final
{
public:
    template <typename WorkerMap>
    static AlgorithmMetrics metrics(const WorkerMap& workers,
                                    std::mutex& registryMutex,
                                    const std::string& id)
    {
        std::lock_guard lock(registryMutex);
        const auto it = workers.find(id);
        return it == workers.end() ? AlgorithmMetrics{} : it->second->snapshot();
    }

    template <typename WorkerMap>
    static AlgorithmStatus status(const WorkerMap& workers,
                                  std::mutex& registryMutex,
                                  const std::string& id)
    {
        std::lock_guard lock(registryMutex);
        const auto it = workers.find(id);
        return it == workers.end()
            ? AlgorithmStatus{AlgorithmState::Stopped, "Unknown connector"}
            : it->second->statusSnapshot();
    }
};

} // namespace algorithm_connector

#pragma once

#include "AlgorithmConnector/BoundedFrameQueue.h"

#include <cstddef>\n#include <chrono>\n#include <optional>

namespace algorithm_connector
{

// Configuration for one connector's dedicated worker.
struct AlgorithmWorkerConfig final
{
    double targetFps = 0.0; // 0 means process as fast as the worker can.
    std::size_t queueCapacity = BoundedFrameQueue::DefaultCapacity;
    AlgorithmQueuePolicy queuePolicy = AlgorithmQueuePolicy::Latest;\n    // No deadline by default. Expiry is cooperative and must be polled by the connector.\n    std::optional<std::chrono::milliseconds> maxExecutionTime;
};

} // namespace algorithm_connector

#pragma once

#include "AlgorithmConnector/BoundedFrameQueue.h"

#include <cstddef>

namespace algorithm_connector
{

// Configuration for one connector's dedicated worker.
struct AlgorithmWorkerConfig final
{
    double targetFps = 0.0; // 0 means process as fast as the worker can.
    std::size_t queueCapacity = BoundedFrameQueue::DefaultCapacity;
    AlgorithmQueuePolicy queuePolicy = AlgorithmQueuePolicy::Latest;
};

} // namespace algorithm_connector

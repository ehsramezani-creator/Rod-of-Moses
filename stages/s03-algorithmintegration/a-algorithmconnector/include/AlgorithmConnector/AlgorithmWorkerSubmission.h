#pragma once

#include "AlgorithmConnector/AlgorithmWorker.h"
#include "AlgorithmConnector/BoundedFrameQueue.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <utility>

namespace algorithm_connector
{

// Submit one normalized frame to a worker while preserving its local
// format checks, target-FPS schedule, bounded-queue policy, and metrics.
inline bool submitFrameToWorker(
    AlgorithmWorker& worker,
    std::shared_ptr<const rod::contracts::s02s03::FrameV1> frame,
    std::chrono::steady_clock::time_point deliveredAt,
    std::uint64_t generation,
    std::uint64_t configurationEpoch = 1,
    std::shared_ptr<const FrameMemoryLease> memoryLease = {})
{
    if (worker.faulted.load(std::memory_order_relaxed))
        return false;

    worker.metrics.recordSubmitted();

    if (!worker.connector->descriptor().accepts(
            frame->pixelFormat, frame->colorSpace))
    {
        worker.metrics.recordRejected();
        return false;
    }

    if (worker.config.targetFps > 0.0 &&
        deliveredAt < worker.nextEligible)
    {
        worker.metrics.recordRejected();
        return false;
    }

    if (worker.config.targetFps > 0.0)
    {
        const auto interval = std::chrono::duration<double>(
            1.0 / worker.config.targetFps);
        worker.nextEligible = deliveredAt +
            std::chrono::duration_cast<std::chrono::steady_clock::duration>(interval);
    }

    AlgorithmInput input;
    input.frame = std::move(frame);
    input.memoryLease = std::move(memoryLease);
    input.deliveredAt = deliveredAt;
    input.generation = generation;
    input.configurationEpoch = configurationEpoch;

    switch (worker.queue.push(std::move(input), worker.config.queuePolicy))
    {
    case QueuePushResult::Enqueued:
        worker.metrics.recordEnqueued();
        return true;
    case QueuePushResult::ReplacedOldest:
        worker.metrics.recordEnqueued();
        worker.metrics.recordReplaced();
        return true;
    case QueuePushResult::RejectedFull:
    case QueuePushResult::Closed:
        worker.metrics.recordRejected();
        return false;
    }

    return false;
}

} // namespace algorithm_connector

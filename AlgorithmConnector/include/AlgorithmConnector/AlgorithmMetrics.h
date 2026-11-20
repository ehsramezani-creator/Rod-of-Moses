#pragma once

#include <cstdint>

namespace algorithm_connector
{

// Point-in-time counters and queue measurements for one connector worker.
struct AlgorithmMetrics final
{
    std::uint64_t submitted = 0;
    std::uint64_t enqueued = 0;
    std::uint64_t replaced = 0;
    std::uint64_t rejected = 0;
    std::uint64_t processed = 0;
    std::uint64_t failed = 0;
    std::uint64_t exceptions = 0;
    std::uint64_t staleDiscarded = 0;
    std::uint64_t queueHighWaterMark = 0;
    std::uint64_t queueDepth = 0;
    std::uint64_t queueCapacity = 0;
    std::uint64_t processingAttempts = 0;
    std::uint64_t totalQueueWaitNanoseconds = 0;
    std::uint64_t maxQueueWaitNanoseconds = 0;
    std::uint64_t totalProcessingNanoseconds = 0;
    std::uint64_t maxProcessingNanoseconds = 0;\n    std::uint64_t cancelled = 0;\n    std::uint64_t timedOut = 0;
};

} // namespace algorithm_connector

#include "AlgorithmConnector/AlgorithmWorkerMetricsState.h"

#include <cstdlib>

namespace
{
void check(bool value)
{
    if (!value)
        std::abort();
}

void testCountersAndQueueSnapshot()
{
    algorithm_connector::AlgorithmWorkerMetricsState state;
    state.recordSubmitted();
    state.recordSubmitted();
    state.recordEnqueued();
    state.recordReplaced();
    state.recordRejected();
    state.recordProcessed(true);
    state.recordProcessed(false);
    state.recordException();
    state.recordStaleDiscarded(3);

    const auto metrics = state.snapshot(4, 2, 5);
    check(metrics.submitted == 2);
    check(metrics.enqueued == 1);
    check(metrics.replaced == 1);
    check(metrics.rejected == 1);
    check(metrics.processed == 1);
    check(metrics.failed == 1);
    check(metrics.exceptions == 1);
    check(metrics.staleDiscarded == 3);
    check(metrics.queueHighWaterMark == 4);
    check(metrics.queueDepth == 2);
    check(metrics.queueCapacity == 5);
}

void testTimingAggregatesAndMaximums()
{
    algorithm_connector::AlgorithmWorkerMetricsState state;
    state.recordProcessingAttempt(12);
    state.recordProcessingAttempt(30);
    state.recordProcessingDuration(80);
    state.recordProcessingDuration(25);

    const auto metrics = state.snapshot(0, 0, 3);
    check(metrics.processingAttempts == 2);
    check(metrics.totalQueueWaitNanoseconds == 42);
    check(metrics.maxQueueWaitNanoseconds == 30);
    check(metrics.totalProcessingNanoseconds == 105);
    check(metrics.maxProcessingNanoseconds == 80);
}
} // namespace

int main()
{
    testCountersAndQueueSnapshot();
    testTimingAggregatesAndMaximums();
    return 0;
}

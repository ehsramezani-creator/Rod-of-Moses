#pragma once

#include "AlgorithmConnector/AlgorithmDescriptor.h"
#include "AlgorithmConnector/AlgorithmInput.h"
#include "AlgorithmConnector/AlgorithmResult.h"
#include "AlgorithmConnector/AlgorithmStatus.h"

namespace algorithm_connector
{

// Synchronous boundary between the future Dispatcher and one algorithm.
// Scheduling, target FPS, queues, worker threads, and fan-out are deliberately
// outside this interface and will be implemented by the Dispatcher layer.
class IAlgorithmConnector
{
public:
    virtual ~IAlgorithmConnector() = default;

    virtual const AlgorithmDescriptor& descriptor() const noexcept = 0;

    // Prepare algorithm-owned resources. Return false and publish Faulted
    // status when initialization cannot complete.
    virtual bool initialize() = 0;

    // Process one immutable normalized frame. Implementations should return a
    // failed result for expected processing errors. Unexpected exceptions may
    // propagate to the Dispatcher, which must isolate connector failures.
    virtual AlgorithmResult process(const AlgorithmInput& input) = 0;

    // Release algorithm-owned resources. This operation must not throw.
    virtual void shutdown() noexcept = 0;

    virtual AlgorithmStatus status() const noexcept = 0;
};

} // namespace algorithm_connector

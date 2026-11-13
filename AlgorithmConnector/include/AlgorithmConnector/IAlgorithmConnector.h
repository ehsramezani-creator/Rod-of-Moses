#pragma once

#include "AlgorithmConnector/AlgorithmDescriptor.h"
#include "AlgorithmConnector/AlgorithmExecution.h"
#include "AlgorithmConnector/AlgorithmInput.h"
#include "AlgorithmConnector/AlgorithmStatus.h"

namespace algorithm_connector
{

// Synchronous boundary between the Dispatcher and one algorithm.
// Scheduling, queues, worker threads, and fan-out remain outside this interface.
class IAlgorithmConnector
{
public:
    virtual ~IAlgorithmConnector() = default;

    virtual const AlgorithmDescriptor& descriptor() const noexcept = 0;
    virtual bool initialize() = 0;

    // Return common execution metadata and an optional immutable typed payload.
    // Expected processing errors should be represented by result.succeeded=false.
    virtual AlgorithmExecution process(const AlgorithmInput& input) = 0;

    virtual void shutdown() noexcept = 0;
    virtual AlgorithmStatus status() const noexcept = 0;
};

} // namespace algorithm_connector

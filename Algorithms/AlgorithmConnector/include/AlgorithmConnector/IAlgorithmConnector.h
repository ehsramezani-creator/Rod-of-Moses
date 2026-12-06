#pragma once

#include "AlgorithmConnector/AlgorithmDescriptor.h"
#include "AlgorithmConnector/AlgorithmExecutionContext.h"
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

    // Legacy connectors default to non-cooperative execution. A connector may
    // advertise support only when it polls before expensive phases and at least
    // every 10 ms in long-running loops. Non-interruptible API calls must be
    // documented and must not be represented as promptly cancellable.
    virtual bool supportsCooperativeCancellation() const noexcept { return false; }

    // Compatibility bridge: legacy connectors remain callable but do not
    // become cooperative merely by receiving this context. New connectors
    // should override this overload and poll context.shouldStop().
    virtual AlgorithmExecution process(const AlgorithmInput& input,
                                       const AlgorithmExecutionContext& context)
    {
        if (context.shouldStop())
            return {};
        return process(input);
    }

    virtual void shutdown() noexcept = 0;
    virtual AlgorithmStatus status() const noexcept = 0;
};

} // namespace algorithm_connector

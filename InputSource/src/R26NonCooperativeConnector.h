#pragma once

#include "AlgorithmConnector/IAlgorithmConnector.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <utility>

namespace inputsource::testing
{
class R26NonCooperativeConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    explicit R26NonCooperativeConnector(std::chrono::milliseconds delay)
        : delay_(delay)
    {
        descriptor_.id = "r26.non-cooperative.test";
        descriptor_.displayName = "R-26 non-cooperative lifecycle probe";
        descriptor_.version = "1";
    }

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }

    bool initialize() override
    {
        initialized_.store(true, std::memory_order_release);
        return true;
    }

    // Intentionally implements only the legacy overload. The default context
    // bridge checks cancellation once, then this call ignores it until return.
    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input) override
    {
        processing_.store(true, std::memory_order_release);
        std::this_thread::sleep_for(delay_);
        processing_.store(false, std::memory_order_release);
        completedExecutions_.fetch_add(1, std::memory_order_acq_rel);

        algorithm_connector::AlgorithmExecution execution;
        execution.result.algorithmId = descriptor_.id;
        execution.result.inputSequence = input.frame->sequence;
        execution.result.succeeded = true;
        return execution;
    }

    void shutdown() noexcept override
    {
        shutdownCalled_.store(true, std::memory_order_release);
    }

    algorithm_connector::AlgorithmStatus status() const noexcept override
    {
        return {};
    }

    bool isProcessing() const noexcept
    {
        return processing_.load(std::memory_order_acquire);
    }

    std::uint64_t completedExecutions() const noexcept
    {
        return completedExecutions_.load(std::memory_order_acquire);
    }

    bool shutdownCalled() const noexcept
    {
        return shutdownCalled_.load(std::memory_order_acquire);
    }

private:
    algorithm_connector::AlgorithmDescriptor descriptor_;
    std::chrono::milliseconds delay_;
    std::atomic<bool> initialized_{false};
    std::atomic<bool> processing_{false};
    std::atomic<bool> shutdownCalled_{false};
    std::atomic<std::uint64_t> completedExecutions_{0};
};
} // namespace inputsource::testing

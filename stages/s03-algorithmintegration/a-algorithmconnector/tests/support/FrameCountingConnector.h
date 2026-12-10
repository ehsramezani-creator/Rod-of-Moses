#pragma once

#include "AlgorithmConnector/IAlgorithmConnector.h"

#include <atomic>
#include <chrono>
#include <cstdint>

namespace inputsourcetest
{

// Diagnostic connector used to verify that real capture frames pass through
// Adaptor normalization and the asynchronous AlgorithmDispatcher.
class FrameCountingConnector final : public algorithm_connector::IAlgorithmConnector
{
public:
    FrameCountingConnector()
    {
        descriptor_.id = "diagnostic.frame-counter";
        descriptor_.displayName = "Diagnostic Frame Counter";
        descriptor_.version = "1.0";
        descriptor_.acceptedPixelFormats = {rod::contracts::s02s03::PixelFormatV1::BGR8};
        descriptor_.acceptedColorSpaces = {rod::contracts::s02s03::ColorSpaceV1::BGR};
    }

    const algorithm_connector::AlgorithmDescriptor& descriptor() const noexcept override
    {
        return descriptor_;
    }

    bool initialize() override
    {
        processed_.store(0, std::memory_order_relaxed);
        state_.store(algorithm_connector::AlgorithmState::Ready, std::memory_order_relaxed);
        return true;
    }

    bool supportsCooperativeCancellation() const noexcept override
    {
        return true;
    }

    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input,
        const algorithm_connector::AlgorithmExecutionContext& context) override
    {
        if (context.shouldStop())
            return {};
        return process(input);
    }

    algorithm_connector::AlgorithmExecution process(
        const algorithm_connector::AlgorithmInput& input) override
    {
        algorithm_connector::AlgorithmExecution execution;
        auto& result = execution.result;
        result.algorithmId = descriptor_.id;
        result.startedAt = std::chrono::steady_clock::now();

        if (!input.isValid())
        {
            result.message = "Invalid normalized frame";
            result.completedAt = std::chrono::steady_clock::now();
            return execution;
        }

        result.inputSequence = input.frame->sequence;
        processed_.fetch_add(1, std::memory_order_relaxed);
        result.succeeded = true;
        result.message = "Normalized frame received";
        result.completedAt = std::chrono::steady_clock::now();
        return execution;
    }

    void shutdown() noexcept override
    {
        state_.store(algorithm_connector::AlgorithmState::Stopped,
                     std::memory_order_relaxed);
    }

    algorithm_connector::AlgorithmStatus status() const noexcept override
    {
        return {state_.load(std::memory_order_relaxed), "Diagnostic connector"};
    }

    std::uint64_t processedCount() const noexcept
    {
        return processed_.load(std::memory_order_relaxed);
    }

private:
    algorithm_connector::AlgorithmDescriptor descriptor_;
    std::atomic<algorithm_connector::AlgorithmState> state_{
        algorithm_connector::AlgorithmState::Stopped};
    std::atomic<std::uint64_t> processed_{0};
};

} // namespace inputsourcetest

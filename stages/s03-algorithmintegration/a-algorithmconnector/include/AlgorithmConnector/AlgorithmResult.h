#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace algorithm_connector
{

// Common metadata for one algorithm execution; payloads live in typed outputs.
enum class AlgorithmExecutionOutcome
{
    Failed,
    Succeeded,
    Cancelled,
    TimedOut,
    Stale
};
struct AlgorithmResult final
{
    bool succeeded = false;
    AlgorithmExecutionOutcome outcome = AlgorithmExecutionOutcome::Failed;
    std::string algorithmId;
    std::uint64_t inputSequence = 0;
    std::uint64_t generation = 0;
    // Identifies the algorithm configuration that produced this result.
    std::uint64_t configurationEpoch = 0;

    std::chrono::steady_clock::time_point capturedAt{};
    std::chrono::steady_clock::time_point startedAt{};
    std::chrono::steady_clock::time_point completedAt{};

    std::string message;
};

} // namespace algorithm_connector

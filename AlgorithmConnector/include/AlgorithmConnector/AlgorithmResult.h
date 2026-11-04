#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace algorithm_connector
{

// Result of processing one input frame.
// The result contains metadata only; algorithm-specific payloads belong in
// algorithm-owned types and must not leak into the common connector contract.
struct AlgorithmResult final
{
    bool succeeded = false;
    std::string algorithmId;
    std::uint64_t inputSequence = 0;
    std::uint64_t generation = 0;

    std::chrono::steady_clock::time_point startedAt{};
    std::chrono::steady_clock::time_point completedAt{};

    std::string message;
};

} // namespace algorithm_connector

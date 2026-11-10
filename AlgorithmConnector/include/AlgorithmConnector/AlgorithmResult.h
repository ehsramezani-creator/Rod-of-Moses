#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace algorithm_connector
{

// Common metadata for one algorithm execution; payloads live in typed outputs.
struct AlgorithmResult final
{
    bool succeeded = false;
    std::string algorithmId;
    std::uint64_t inputSequence = 0;
    std::uint64_t generation = 0;

    std::chrono::steady_clock::time_point capturedAt{};
    std::chrono::steady_clock::time_point startedAt{};
    std::chrono::steady_clock::time_point completedAt{};

    std::string message;
};

} // namespace algorithm_connector

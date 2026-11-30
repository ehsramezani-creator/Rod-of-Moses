#pragma once

#include <string>

namespace algorithm_connector
{

enum class AlgorithmState
{
    Stopped,
    Ready,
    Running,
    Faulted
};

// Snapshot of one connector's lifecycle state.
// The Dispatcher will maintain and publish these snapshots per connector.
struct AlgorithmStatus final
{
    AlgorithmState state = AlgorithmState::Stopped;
    std::string message;

    bool isFaulted() const noexcept
    {
        return state == AlgorithmState::Faulted;
    }
};

} // namespace algorithm_connector

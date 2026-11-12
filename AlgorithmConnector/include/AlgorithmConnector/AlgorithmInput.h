#pragma once

#include "Adaptor/NormalizedFrame.h"

#include <chrono>
#include <cstdint>
#include <memory>

namespace algorithm_connector
{

// A connector receives shared ownership of a normalized frame.
// The pointed-to frame is const and is shared by contract as read-only data.
// Connectors must not modify the frame or its image storage.
struct AlgorithmInput final
{
    std::shared_ptr<const adaptor::NormalizedFrame> frame;
    std::chrono::steady_clock::time_point deliveredAt{};
    std::uint64_t generation = 0;
    // Captured at enqueue time; independent from the source-session generation.
    std::uint64_t configurationEpoch = 0;

    bool isValid() const noexcept
    {
        return frame && frame->isValid();
    }
};

} // namespace algorithm_connector

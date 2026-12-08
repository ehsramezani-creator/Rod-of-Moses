#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <stop_token>

namespace algorithm_connector
{

// Versioned cooperative execution context supplied to one connector invocation.
class AlgorithmExecutionContext final
{
public:
    static constexpr std::uint32_t ContractVersion = 1;

    AlgorithmExecutionContext(
        std::stop_token cancellationToken = {},
        std::optional<std::chrono::steady_clock::time_point> deadline = std::nullopt) noexcept
        : cancellationToken_(cancellationToken), deadline_(deadline) {}

    std::uint32_t contractVersion() const noexcept { return ContractVersion; }
    bool cancellationRequested() const noexcept { return cancellationToken_.stop_requested(); }
    bool deadlineExceeded() const noexcept
    {
        return deadline_ && std::chrono::steady_clock::now() >= *deadline_;
    }
    bool shouldStop() const noexcept
    {
        return cancellationRequested() || deadlineExceeded();
    }
    const std::optional<std::chrono::steady_clock::time_point>& deadline() const noexcept
    {
        return deadline_;
    }

private:
    std::stop_token cancellationToken_;
    std::optional<std::chrono::steady_clock::time_point> deadline_;
};

} // namespace algorithm_connector

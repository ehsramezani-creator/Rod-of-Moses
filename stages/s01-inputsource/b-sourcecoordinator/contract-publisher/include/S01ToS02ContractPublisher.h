#pragma once

#include "RodOfMoses/Contracts/S01ToS02/AcquiredFrameV1.h"
#include "FrameSource.h"
#include "StandardFrame.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <variant>

namespace inputsource
{

using S01ToS02Event = std::variant<
    rod::contracts::s01s02::SessionStartedV1,
    rod::contracts::s01s02::FrameAcquiredV1,
    rod::contracts::s01s02::SessionEndedV1>;

struct ContractPublishResult final
{
    bool accepted = false;
    std::uint64_t generation = 0;
    std::string message;

    [[nodiscard]] bool succeeded() const noexcept { return accepted; }
};

// S01-owned mapper and lifecycle publisher. It has no dependency on S02
// implementation types. The event handler should enqueue/copy the event and
// return promptly; it must not call back into this publisher.
class S01ToS02ContractPublisher final
{
public:
    using EventHandler = std::function<void(S01ToS02Event)>;

    explicit S01ToS02ContractPublisher(EventHandler handler);

    S01ToS02ContractPublisher(const S01ToS02ContractPublisher&) = delete;
    S01ToS02ContractPublisher& operator=(const S01ToS02ContractPublisher&) = delete;

    [[nodiscard]] ContractPublishResult beginSession(
        const framecore::SourceDescriptor& source,
        const std::string& sourceName,
        std::optional<std::uint64_t> workerGeneration = std::nullopt);

    [[nodiscard]] ContractPublishResult publishFrame(
        const framecore::StandardFrame& frame,
        const framecore::SourceDescriptor& source);

    [[nodiscard]] ContractPublishResult endSession(
        rod::contracts::s01s02::SessionEndReasonV1 reason,
        std::string diagnostic = {});

    [[nodiscard]] bool hasActiveSession() const;
    [[nodiscard]] std::uint64_t lastGeneration() const;

private:
    mutable std::mutex mutex_;
    EventHandler handler_;
    std::uint64_t lastGeneration_ = 0;
    std::uint64_t activeGeneration_ = 0;
    std::uint64_t lastSequence_ = 0;
    std::string activeSessionId_;
    std::optional<std::uint64_t> activeWorkerGeneration_;
    rod::contracts::s01s02::SourceMetadataV1 activeSource_;
};

} // namespace inputsource

#pragma once

#include "RodOfMoses/Contracts/S01ToS02/AcquiredFrameV1.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <variant>

namespace application::runtime
{

using S01ToS02Event = std::variant<
    rod::contracts::s01s02::SessionStartedV1,
    rod::contracts::s01s02::FrameAcquiredV1,
    rod::contracts::s01s02::SessionEndedV1>;

struct ConsumerDispatchResult final
{
    bool accepted = true;
    std::string message;

    [[nodiscard]] static ConsumerDispatchResult success()
    {
        return {true, {}};
    }

    [[nodiscard]] static ConsumerDispatchResult failure(std::string reason)
    {
        return {false, std::move(reason)};
    }
};

struct DispatchReport final
{
    std::size_t dispatched = 0;
    bool blocked = false;
    std::string message;
};

// Application-owned ordered transport between the S01 producer and S02
// consumer. Producer callbacks only enqueue contract values; dispatchPending
// invokes the consumer synchronously on the thread chosen by the application.
//
// The application must stop the producer, close the bridge, and drain pending
// events before destroying the consumer. Producer handlers are weakly bound
// to bridge state, so invoking a retained handler after bridge destruction is
// safe and has no effect.
class ApplicationRuntimeBridge final
{
public:
    using ProducerHandler = std::function<void(S01ToS02Event)>;
    using ConsumerHandler =
        std::function<ConsumerDispatchResult(const S01ToS02Event&)>;

    explicit ApplicationRuntimeBridge(ConsumerHandler consumer);
    ~ApplicationRuntimeBridge();

    ApplicationRuntimeBridge(const ApplicationRuntimeBridge&) = delete;
    ApplicationRuntimeBridge& operator=(const ApplicationRuntimeBridge&) = delete;
    ApplicationRuntimeBridge(ApplicationRuntimeBridge&&) = delete;
    ApplicationRuntimeBridge& operator=(ApplicationRuntimeBridge&&) = delete;

    [[nodiscard]] ProducerHandler producerHandler() const;
    [[nodiscard]] bool enqueue(S01ToS02Event event);
    [[nodiscard]] DispatchReport dispatchPending();

    // Stops accepting new producer events but preserves queued events so the
    // application can drain them before destroying the consumer.
    void close() noexcept;

    [[nodiscard]] bool isAccepting() const noexcept;
    [[nodiscard]] std::size_t pendingCount() const noexcept;
    [[nodiscard]] bool isDrained() const noexcept;

private:
    struct State;
    std::shared_ptr<State> state_;

    [[nodiscard]] static bool enqueue(
        const std::shared_ptr<State>& state,
        S01ToS02Event event);
};

} // namespace application::runtime

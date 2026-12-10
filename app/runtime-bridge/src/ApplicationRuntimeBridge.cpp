#include "ApplicationRuntimeBridge.h"

#include <deque>
#include <exception>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>

namespace application::runtime
{

struct ApplicationRuntimeBridge::State final
{
    explicit State(ConsumerHandler callback)
        : consumer(std::move(callback))
    {
    }

    mutable std::mutex queueMutex;
    std::mutex dispatchMutex;
    std::deque<S01ToS02Event> pending;
    ConsumerHandler consumer;
    bool accepting = true;
};

ApplicationRuntimeBridge::ApplicationRuntimeBridge(ConsumerHandler consumer)
{
    if (!consumer)
        throw std::invalid_argument(
            "ApplicationRuntimeBridge requires a consumer handler.");

    state_ = std::make_shared<State>(std::move(consumer));
}

ApplicationRuntimeBridge::~ApplicationRuntimeBridge()
{
    close();
}

ApplicationRuntimeBridge::ProducerHandler
ApplicationRuntimeBridge::producerHandler() const
{
    const std::weak_ptr<State> weakState = state_;
    return [weakState](S01ToS02Event event)
    {
        if (const auto state = weakState.lock())
            (void)ApplicationRuntimeBridge::enqueue(state, std::move(event));
    };
}

bool ApplicationRuntimeBridge::enqueue(S01ToS02Event event)
{
    return enqueue(state_, std::move(event));
}

bool ApplicationRuntimeBridge::enqueue(
    const std::shared_ptr<State>& state,
    S01ToS02Event event)
{
    if (!state)
        return false;

    std::lock_guard<std::mutex> lock(state->queueMutex);
    if (!state->accepting)
        return false;

    state->pending.push_back(std::move(event));
    return true;
}

DispatchReport ApplicationRuntimeBridge::dispatchPending()
{
    DispatchReport report;
    const auto state = state_;
    if (!state)
        return report;

    std::unique_lock<std::mutex> dispatchLock(
        state->dispatchMutex, std::try_to_lock);
    if (!dispatchLock.owns_lock())
    {
        report.blocked = true;
        report.message = "Another dispatch operation is already active.";
        return report;
    }

    for (;;)
    {
        std::optional<S01ToS02Event> event;
        {
            std::lock_guard<std::mutex> lock(state->queueMutex);
            if (state->pending.empty())
                return report;

            event.emplace(std::move(state->pending.front()));
            state->pending.pop_front();
        }

        ConsumerDispatchResult result;
        try
        {
            result = state->consumer(*event);
        }
        catch (const std::exception& error)
        {
            result = ConsumerDispatchResult::failure(error.what());
        }
        catch (...)
        {
            result = ConsumerDispatchResult::failure(
                "The S02 consumer threw an unknown exception.");
        }

        if (!result.accepted)
        {
            std::lock_guard<std::mutex> lock(state->queueMutex);
            state->pending.push_front(std::move(*event));
            report.blocked = true;
            report.message = result.message.empty()
                ? "The S02 consumer rejected an event."
                : std::move(result.message);
            return report;
        }

        ++report.dispatched;
    }
}

void ApplicationRuntimeBridge::close() noexcept
{
    const auto state = state_;
    if (!state)
        return;

    std::lock_guard<std::mutex> lock(state->queueMutex);
    state->accepting = false;
}

bool ApplicationRuntimeBridge::isAccepting() const noexcept
{
    const auto state = state_;
    if (!state)
        return false;

    std::lock_guard<std::mutex> lock(state->queueMutex);
    return state->accepting;
}

std::size_t ApplicationRuntimeBridge::pendingCount() const noexcept
{
    const auto state = state_;
    if (!state)
        return 0;

    std::lock_guard<std::mutex> lock(state->queueMutex);
    return state->pending.size();
}

bool ApplicationRuntimeBridge::isDrained() const noexcept
{
    const auto state = state_;
    if (!state)
        return true;

    {
        std::lock_guard<std::mutex> lock(state->queueMutex);
        if (state->accepting || !state->pending.empty())
            return false;
    }

    // An event may already have been removed from the queue and still be
    // inside the consumer callback. Do not report drained until dispatch ends.
    std::unique_lock<std::mutex> dispatchLock(
        state->dispatchMutex, std::try_to_lock);
    return dispatchLock.owns_lock();
}

} // namespace application::runtime

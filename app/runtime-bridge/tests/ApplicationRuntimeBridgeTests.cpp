#include "ApplicationRuntimeBridge.h"

#include <opencv2/core.hpp>

#include <cassert>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace application::runtime;
using namespace rod::contracts::s01s02;

namespace
{

S01ToS02Event makeSessionStarted()
{
    SessionStartedV1 event;
    event.sessionId = "session-1";
    event.generation = 1;
    event.source.sourceName = "Recorded";
    event.source.displayName = "Recorded source";
    return event;
}

S01ToS02Event makeFrame(std::uint64_t sequence, std::uint64_t displayFrameNumber)
{
    FrameAcquiredV1 event;
    event.sessionId = "session-1";
    event.generation = 1;
    event.sequence = sequence;
    event.displayFrameNumber = displayFrameNumber;
    event.image = cv::Mat(2, 2, CV_8UC1, cv::Scalar(42));
    return event;
}

S01ToS02Event makeSessionEnded()
{
    SessionEndedV1 event;
    event.sessionId = "session-1";
    event.generation = 1;
    event.reason = SessionEndReasonV1::UserStopped;
    return event;
}

void testProducerEventsAreDispatchedInFifoOrder()
{
    std::vector<std::string> delivered;
    std::vector<std::uint64_t> frameSequences;
    std::vector<std::uint64_t> displayFrameNumbers;

    ApplicationRuntimeBridge bridge(
        [&](const S01ToS02Event& event)
        {
            if (std::holds_alternative<SessionStartedV1>(event))
                delivered.emplace_back("start");
            else if (const auto* frame = std::get_if<FrameAcquiredV1>(&event))
            {
                delivered.emplace_back("frame");
                frameSequences.push_back(frame->sequence);
                displayFrameNumbers.push_back(frame->displayFrameNumber);
            }
            else
                delivered.emplace_back("end");

            return ConsumerDispatchResult::success();
        });

    const auto publish = bridge.producerHandler();
    std::thread producer([publish]
    {
        publish(makeSessionStarted());
        publish(makeFrame(2, 400));
        publish(makeFrame(5, 403));
        publish(makeSessionEnded());
    });
    producer.join();

    assert(bridge.pendingCount() == 4);
    const auto report = bridge.dispatchPending();

    assert(!report.blocked);
    assert(report.dispatched == 4);
    assert((delivered == std::vector<std::string>{
        "start", "frame", "frame", "end"}));
    assert((frameSequences == std::vector<std::uint64_t>{2, 5}));
    assert((displayFrameNumbers == std::vector<std::uint64_t>{400, 403}));
    assert(bridge.pendingCount() == 0);
}

void testRejectedEventRemainsAtFrontAndBlocksLaterEvents()
{
    int attempts = 0;
    std::vector<std::string> delivered;

    ApplicationRuntimeBridge bridge(
        [&](const S01ToS02Event& event)
        {
            if (std::holds_alternative<SessionStartedV1>(event))
            {
                ++attempts;
                if (attempts == 1)
                    return ConsumerDispatchResult::failure("consumer not ready");
                delivered.emplace_back("start");
            }
            else
                delivered.emplace_back("end");

            return ConsumerDispatchResult::success();
        });

    const auto publish = bridge.producerHandler();
    publish(makeSessionStarted());
    publish(makeSessionEnded());

    const auto first = bridge.dispatchPending();
    assert(first.blocked);
    assert(first.dispatched == 0);
    assert(first.message == "consumer not ready");
    assert(bridge.pendingCount() == 2);
    assert(delivered.empty());

    const auto second = bridge.dispatchPending();
    assert(!second.blocked);
    assert(second.dispatched == 2);
    assert((delivered == std::vector<std::string>{"start", "end"}));
    assert(bridge.pendingCount() == 0);
}

void testCloseRejectsNewEventsButAllowsDrain()
{
    ApplicationRuntimeBridge bridge(
        [](const S01ToS02Event&)
        {
            return ConsumerDispatchResult::success();
        });

    const auto publish = bridge.producerHandler();
    publish(makeSessionStarted());
    assert(bridge.pendingCount() == 1);

    bridge.close();
    assert(!bridge.isAccepting());
    publish(makeFrame(1, 1));
    assert(bridge.pendingCount() == 1);
    assert(!bridge.isDrained());

    const auto report = bridge.dispatchPending();
    assert(report.dispatched == 1);
    assert(!report.blocked);
    assert(bridge.isDrained());
}

void testIsDrainedRemainsFalseWhileConsumerDispatchIsInFlight()
{
    std::mutex gateMutex;
    std::condition_variable gate;
    bool consumerEntered = false;
    bool releaseConsumer = false;

    ApplicationRuntimeBridge bridge(
        [&](const S01ToS02Event&)
        {
            std::unique_lock<std::mutex> lock(gateMutex);
            consumerEntered = true;
            gate.notify_one();
            gate.wait(lock, [&] { return releaseConsumer; });
            return ConsumerDispatchResult::success();
        });

    const auto publish = bridge.producerHandler();
    publish(makeSessionStarted());
    bridge.close();

    std::thread dispatcher([&bridge]
    {
        const auto report = bridge.dispatchPending();
        assert(report.dispatched == 1);
        assert(!report.blocked);
    });

    {
        std::unique_lock<std::mutex> lock(gateMutex);
        gate.wait(lock, [&] { return consumerEntered; });
    }

    assert(!bridge.isDrained());

    {
        std::lock_guard<std::mutex> lock(gateMutex);
        releaseConsumer = true;
    }
    gate.notify_one();
    dispatcher.join();

    assert(bridge.isDrained());
}

void testRetainedProducerHandlerIsSafeAfterBridgeDestruction()
{
    ApplicationRuntimeBridge::ProducerHandler retainedHandler;
    {
        ApplicationRuntimeBridge bridge(
            [](const S01ToS02Event&)
            {
                return ConsumerDispatchResult::success();
            });
        retainedHandler = bridge.producerHandler();
    }

    retainedHandler(makeSessionStarted());
}

} // namespace

int main()
{
    testProducerEventsAreDispatchedInFifoOrder();
    testRejectedEventRemainsAtFrontAndBlocksLaterEvents();
    testCloseRejectsNewEventsButAllowsDrain();
    testIsDrainedRemainsFalseWhileConsumerDispatchIsInFlight();
    testRetainedProducerHandlerIsSafeAfterBridgeDestruction();

    std::cout << "ApplicationRuntimeBridgeTests passed\n";
    return 0;
}

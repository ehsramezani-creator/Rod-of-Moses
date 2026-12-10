#include "S01ToS02ContractPublisher.h"

#include <cstdlib>
#include <iostream>
#include <vector>

using namespace inputsource;
using namespace rod::contracts::s01s02;

namespace
{

void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

framecore::SourceDescriptor makeSource(std::uint64_t workerGeneration = 41)
{
    framecore::SourceDescriptor source;
    source.sourceId = "camera:stable-id";
    source.displayName = "USB Camera";
    source.sourceKind = framecore::SourceKind::Camera;
    source.connectionKind = framecore::ConnectionKind::USB;
    source.backendId = "test-backend";
    source.nominalFps = 30.0;
    source.available = true;
    source.identityStable = true;
    source.sourceGeneration = workerGeneration;
    return source;
}

framecore::StandardFrame makeFrame(std::uint64_t sequence, std::uint64_t displayNumber)
{
    framecore::StandardFrame frame;
    frame.image = cv::Mat(4, 6, CV_8UC3, cv::Scalar(10, 20, 30)).clone();
    frame.sourceName = "Webcam";
    frame.sequence = sequence;
    frame.displayFrameNumber = displayNumber;
    frame.capturedAt = std::chrono::steady_clock::now();
    frame.standardizedAt = frame.capturedAt;
    return frame;
}

void testMetadataAndIndependentFrameNumbers()
{
    std::vector<S01ToS02Event> events;
    S01ToS02ContractPublisher publisher(
        [&](S01ToS02Event event) { events.push_back(std::move(event)); });

    const auto started = publisher.beginSession(makeSource(), "Webcam", 41);
    require(started.succeeded() && started.generation == 1,
        "first session should start at contract generation one");
    require(events.size() == 1 && std::holds_alternative<SessionStartedV1>(events[0]),
        "session-start event should be first");

    const auto& start = std::get<SessionStartedV1>(events[0]);
    require(start.source.sourceName == "Webcam", "source name should be mapped");
    require(start.source.displayName == "USB Camera", "display name should be mapped");
    require(start.source.sourceKind == SourceKindV1::Camera, "source kind should be mapped");
    require(start.source.connectionKind == ConnectionKindV1::USB, "connection kind should be mapped");
    require(start.source.sourceId == "camera:stable-id", "source ID should be mapped");
    require(start.source.backendId == "test-backend", "backend ID should be mapped");
    require(start.source.identityStable && start.source.available,
        "source flags should be mapped");

    auto frame = makeFrame(7, 120);
    frame.mediaTimestamp = framecore::MediaTimestamp{
        std::chrono::nanoseconds(987654), framecore::MediaTimestampClockDomain::MediaTimeline};
    require(publisher.publishFrame(frame, makeSource()).succeeded(),
        "valid frame should publish");
    require(events.size() == 2 && std::holds_alternative<FrameAcquiredV1>(events[1]),
        "frame event should follow session start");

    const auto& acquired = std::get<FrameAcquiredV1>(events[1]);
    require(acquired.sequence == 7, "processing sequence must be preserved");
    require(acquired.displayFrameNumber == 120,
        "display frame number must remain independent");
    require(acquired.mediaTimestamp.has_value() &&
        acquired.mediaTimestamp->nanoseconds == 987654 &&
        acquired.mediaTimestamp->clockDomain == MediaClockDomainV1::SourcePresentationTime,
        "media timestamp and clock domain should be mapped");
}

void testStaleWorkerAndSequenceRules()
{
    std::vector<S01ToS02Event> events;
    S01ToS02ContractPublisher publisher(
        [&](S01ToS02Event event) { events.push_back(std::move(event)); });
    require(publisher.beginSession(makeSource(9), "Direct", 9).succeeded(),
        "session should start");

    require(!publisher.publishFrame(makeFrame(1, 1), makeSource(8)).succeeded(),
        "stale worker frame must be rejected");
    require(publisher.publishFrame(makeFrame(2, 20), makeSource(9)).succeeded(),
        "sequence gaps should be allowed");
    require(!publisher.publishFrame(makeFrame(2, 21), makeSource(9)).succeeded(),
        "duplicate sequence must be rejected");
    require(!publisher.publishFrame(makeFrame(1, 22), makeSource(9)).succeeded(),
        "decreasing sequence must be rejected");
    require(events.size() == 2,
        "rejected frames must not be published");
}

void testLifecycleAndMonotonicGeneration()
{
    std::vector<S01ToS02Event> events;
    S01ToS02ContractPublisher publisher(
        [&](S01ToS02Event event) { events.push_back(std::move(event)); });
    require(publisher.beginSession(makeSource(), "Recorded").succeeded(),
        "first session should start");
    require(!publisher.beginSession(makeSource(), "Direct").succeeded(),
        "nested session must be rejected");
    require(publisher.endSession(SessionEndReasonV1::Replaced).succeeded(),
        "session should end before replacement");
    require(publisher.beginSession(makeSource(42), "Direct").generation == 2,
        "replacement session must receive a strictly newer contract generation");
    require(publisher.endSession(SessionEndReasonV1::UserStopped).succeeded(),
        "second session should end");
    require(!publisher.hasActiveSession(), "publisher should be inactive");
    require(events.size() == 4, "expected start/end/start/end lifecycle events");
    require(std::holds_alternative<SessionEndedV1>(events[1]),
        "old session end must precede replacement start");
    require(std::holds_alternative<SessionStartedV1>(events[2]) &&
        std::get<SessionStartedV1>(events[2]).generation == 2,
        "new session should use generation two");
}

} // namespace

int main()
{
    testMetadataAndIndependentFrameNumbers();
    testStaleWorkerAndSequenceRules();
    testLifecycleAndMonotonicGeneration();
    std::cout << "All S01-to-S02 producer tests passed.\n";
    return EXIT_SUCCESS;
}

#include "Adaptor/S01ToS02ContractConsumer.h"

#include <opencv2/core.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>

namespace
{

using namespace std::chrono_literals;
using namespace rod::contracts::s01s02;

void expect(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

SessionStartedV1 makeSession(
    std::string id = "selected-recorded-session",
    std::uint64_t generation = 1)
{
    SessionStartedV1 event;
    event.sessionId = std::move(id);
    event.generation = generation;
    event.source.sourceName = "Recorded";
    event.source.displayName = "sample.mp4";
    event.source.sourceId = "recording://sample";
    event.source.sourceKind = SourceKindV1::RecordedFile;
    event.source.connectionKind = ConnectionKindV1::File;
    event.source.backendId = "OpenCV.VideoCapture";
    event.source.available = true;
    event.source.identityStable = false;
    event.source.nominalFps = 30.0;
    return event;
}

FrameAcquiredV1 makeFrame(
    const SessionStartedV1& session,
    std::uint64_t sequence,
    std::uint64_t displayFrameNumber,
    std::chrono::steady_clock::time_point capturedAt)
{
    FrameAcquiredV1 event;
    event.sessionId = session.sessionId;
    event.generation = session.generation;
    event.sequence = sequence;
    event.displayFrameNumber = displayFrameNumber;
    event.image = cv::Mat(4, 8, CV_8UC3, cv::Scalar(10, 20, 30));
    event.capturedAt = capturedAt;
    event.mediaTimestamp = MediaTimestampV1{
        std::chrono::duration_cast<std::chrono::nanoseconds>(1234ms).count(),
        MediaClockDomainV1::SourcePresentationTime
    };
    return event;
}

void testExclusiveSessionAndFrameDelivery()
{
    adaptor::S01ToS02ContractConsumer consumer;
    const auto session = makeSession();
    const auto start = std::chrono::steady_clock::time_point{} + 10s;

    expect(consumer.beginSession(session).succeeded(),
           "selected source session starts");
    expect(consumer.hasActiveSession(), "consumer reports active selected session");

    const auto frame = makeFrame(session, 3, 41, start);
    expect(consumer.acceptFrame(frame).succeeded(),
           "contract frame is accepted by the S02 consumer");

    adaptor::NormalizedFrame output;
    expect(consumer.tryGetNext(output, start),
           "normalized output is available");
    expect(output.isValid(), "normalized output is valid");
    expect(output.sequence == 3,
           "source sequence is preserved without renumbering");
    expect(output.sourceDescriptor.sourceId == "recording://sample",
           "source identity is mapped into S02 metadata");
    expect(output.sourceDescriptor.sourceKind == framecore::SourceKind::RecordedFile,
           "source kind is mapped into FrameCore inside S02");
    expect(output.sourceDescriptor.connectionKind == framecore::ConnectionKind::File,
           "connection kind is mapped into FrameCore inside S02");
    expect(output.sourceDescriptor.sourceGeneration == session.generation &&
           output.sourceDescriptor.sourceSessionId == session.sessionId,
           "contract session provenance reaches S02 without backend generation reuse");
    expect(output.mediaTimestamp.has_value() &&
           output.mediaTimestamp->value == 1234ms,
           "media timestamp reaches normalized output");

    const auto end = SessionEndedV1{
        AcquiredFrameContractVersion,
        session.sessionId,
        session.generation,
        SessionEndReasonV1::UserStopped,
        {}
    };
    expect(consumer.endSession(end).succeeded(),
           "matching session end is accepted");
    expect(!consumer.hasActiveSession(), "session is no longer active");
    expect(!consumer.tryGetNext(output, start),
           "ending the session clears pending normalized output");
}

void testOnlyOneSourceSessionMayBeActive()
{
    adaptor::S01ToS02ContractConsumer consumer;
    const auto first = makeSession("first", 1);
    const auto second = makeSession("second", 2);

    expect(consumer.beginSession(first).succeeded(),
           "first selected source starts");
    expect(!consumer.beginSession(second).succeeded(),
           "a second source cannot publish while the first session is active");

    const auto end = SessionEndedV1{
        AcquiredFrameContractVersion,
        first.sessionId,
        first.generation,
        SessionEndReasonV1::Replaced,
        {}
    };
    expect(consumer.endSession(end).succeeded(),
           "first source is retired before replacement");
    expect(consumer.beginSession(second).succeeded(),
           "replacement source starts after previous session ends");
}

void testStaleAndOutOfSessionFramesAreRejected()
{
    adaptor::S01ToS02ContractConsumer consumer;
    const auto session = makeSession("current", 5);
    const auto start = std::chrono::steady_clock::time_point{} + 20s;
    const auto frame = makeFrame(session, 1, 1, start);

    expect(!consumer.acceptFrame(frame).succeeded(),
           "frame is rejected before session start");
    expect(consumer.beginSession(session).succeeded(),
           "current generation starts");

    auto stale = frame;
    stale.generation = 4;
    expect(!consumer.acceptFrame(stale).succeeded(),
           "stale generation frame is rejected");

    auto duplicate = frame;
    duplicate.sequence = 0;
    expect(!consumer.acceptFrame(duplicate).succeeded(),
           "invalid sequence is rejected");

    expect(consumer.acceptFrame(frame).succeeded(),
           "valid frame remains acceptable after rejected events");
}

void testIndependentConsumersCanHoldIndependentSessions()\n{\n    adaptor::S01ToS02ContractConsumer firstConsumer;\n    adaptor::S01ToS02ContractConsumer secondConsumer;\n    const auto first = makeSession("direct-stream", 1);\n    const auto second = makeSession("webcam-stream", 1);\n\n    expect(firstConsumer.beginSession(first).succeeded(),\n           "first consumer accepts its independent producer session");\n    expect(secondConsumer.beginSession(second).succeeded(),\n           "second consumer accepts a simultaneous independent producer session");\n\n    const auto start = std::chrono::steady_clock::time_point{} + 30s;\n    expect(firstConsumer.acceptFrame(makeFrame(first, 1, 1, start)).succeeded(),\n           "first producer frame is accepted independently");\n    expect(secondConsumer.acceptFrame(makeFrame(second, 1, 1, start)).succeeded(),\n           "second producer frame is accepted independently");\n\n    adaptor::NormalizedFrame firstOutput;\n    adaptor::NormalizedFrame secondOutput;\n    expect(firstConsumer.tryGetNext(firstOutput, start),\n           "first producer output is independently available");\n    expect(secondConsumer.tryGetNext(secondOutput, start),\n           "second producer output is independently available");\n    expect(firstOutput.sourceName == "Recorded" &&\n           secondOutput.sourceName == "Recorded",\n           "independent consumer instances retain their own source context");\n}\n\nvoid testGenerationMustIncreaseAfterReplacement()
{
    adaptor::S01ToS02ContractConsumer consumer;
    const auto first = makeSession("first", 8);
    expect(consumer.beginSession(first).succeeded(), "first generation starts");

    const auto end = SessionEndedV1{
        AcquiredFrameContractVersion, first.sessionId, first.generation,
        SessionEndReasonV1::UserStopped, {}
    };
    expect(consumer.endSession(end).succeeded(), "first generation ends");

    const auto stale = makeSession("stale-replay", 8);
    expect(!consumer.beginSession(stale).succeeded(),
           "generation cannot be reused after a session ends");
    const auto next = makeSession("next", 9);
    expect(consumer.beginSession(next).succeeded(),
           "strictly newer generation is accepted");
}

} // namespace

int main()
{
    testExclusiveSessionAndFrameDelivery();
    testOnlyOneSourceSessionMayBeActive();
    testStaleAndOutOfSessionFramesAreRejected();
    testIndependentConsumersCanHoldIndependentSessions();\n    testGenerationMustIncreaseAfterReplacement();

    std::cout << "All S01-to-S02 contract consumer tests passed.\n";
    return EXIT_SUCCESS;
}

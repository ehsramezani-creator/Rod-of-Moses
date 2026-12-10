#include "Adaptor/S01ToS02ContractConsumer.h"
#include "ApplicationRuntimeBridge.h"
#include "FrameSource.h"
#include "S01ToS02ContractPublisher.h"
#include "StandardFrame.h"

#include <opencv2/core.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <utility>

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

void testActualS01PublisherBridgeAndS02Consumer()
{
    using namespace rod::contracts::s01s02;
    using application::runtime::ApplicationRuntimeBridge;
    using application::runtime::ConsumerDispatchResult;
    using application::runtime::S01ToS02Event;

    adaptor::S01ToS02ContractConsumer consumer;
    require(consumer.configure(
        adaptor::ProcessingProfile{},
        adaptor::AlgorithmInputSpec{}).succeeded(),
        "S02 consumer should accept its default configuration");

    std::optional<adaptor::InputFrameInfo> observedInput;
    std::optional<adaptor::NormalizedFrame> normalizedOutput;
    std::uint64_t contractGeneration = 0;
    std::string contractSessionId;

    ApplicationRuntimeBridge bridge(
        [&](const S01ToS02Event& event)
        {
            if (const auto* started = std::get_if<SessionStartedV1>(&event))
            {
                contractGeneration = started->generation;
                contractSessionId = started->sessionId;
                const auto result = consumer.beginSession(*started);
                if (!result.succeeded())
                    return ConsumerDispatchResult::failure(result.message);
            }
            else if (const auto* frame = std::get_if<FrameAcquiredV1>(&event))
            {
                const auto result = consumer.acceptFrame(*frame);
                if (!result.succeeded())
                    return ConsumerDispatchResult::failure(result.message);

                const auto status = consumer.status();
                if (status.hasInputFrame)
                    observedInput = status.inputInfo;

                adaptor::NormalizedFrame output;
                if (consumer.tryGetNext(output, frame->capturedAt + std::chrono::seconds(1)))
                    normalizedOutput = std::move(output);
            }
            else if (const auto* ended = std::get_if<SessionEndedV1>(&event))
            {
                const auto result = consumer.endSession(*ended);
                if (!result.succeeded())
                    return ConsumerDispatchResult::failure(result.message);
            }

            return ConsumerDispatchResult::success();
        });

    inputsource::S01ToS02ContractPublisher publisher(bridge.producerHandler());

    constexpr std::uint64_t workerGeneration = 41;
    framecore::SourceDescriptor source;
    source.sourceId = "recording://sample-17";
    source.displayName = "sample-17.mp4";
    source.sourceKind = framecore::SourceKind::RecordedFile;
    source.connectionKind = framecore::ConnectionKind::File;
    source.backendId = "OpenCV.VideoCapture";
    source.nominalFps = 29.97;
    source.available = true;
    source.identityStable = true;
    source.sourceGeneration = workerGeneration;
    source.sourceSessionId = "capture-session-17";

    framecore::StandardFrame frame;
    frame.image = cv::Mat(4, 6, CV_8UC3, cv::Scalar(10, 20, 30)).clone();
    frame.sourceName = "Recorded";
    frame.sequence = 9;
    frame.displayFrameNumber = 120;
    frame.capturedAt = std::chrono::steady_clock::now();
    frame.standardizedAt = frame.capturedAt;
    frame.mediaTimestamp = framecore::MediaTimestamp{
        std::chrono::milliseconds(4000),
        framecore::MediaTimestampClockDomain::MediaTimeline};

    const auto startResult = publisher.beginSession(source, "Recorded", workerGeneration);
    require(startResult.succeeded(), "S01 publisher should start a contract session");
    require(publisher.publishFrame(frame, source).succeeded(),
        "S01 publisher should publish the acquired frame");
    require(publisher.endSession(SessionEndReasonV1::UserStopped).succeeded(),
        "S01 publisher should end the contract session");

    const auto report = bridge.dispatchPending();
    require(!report.blocked, "Application Runtime Bridge should deliver all events");
    require(report.dispatched == 3,
        "Bridge should deliver start, frame, and end in order");
    require(observedInput.has_value(),
        "S02 consumer should expose metadata from the received frame");
    require(observedInput->sourceId == QStringLiteral("recording://sample-17"),
        "source ID should reach S02");
    require(observedInput->sourceKind == QStringLiteral("RecordedFile"),
        "source kind should reach S02");
    require(observedInput->connectionKind == QStringLiteral("File"),
        "connection kind should reach S02");
    require(observedInput->backendId == QStringLiteral("OpenCV.VideoCapture"),
        "backend ID should reach S02");
    require(observedInput->frameNumber == 120,
        "source display frame number should remain independent of processing sequence");
    require(normalizedOutput.has_value(),
        "S02 consumer should produce a normalized frame");
    require(normalizedOutput->isValid(),
        "normalized output should satisfy the S02 output contract");
    require(normalizedOutput->sequence == 9 &&
        normalizedOutput->image.size() == cv::Size(6, 4),
        "processing sequence and normalized dimensions should be preserved");
    require(contractGeneration == startResult.generation &&
        normalizedOutput->sourceDescriptor.sourceGeneration == contractGeneration &&
        normalizedOutput->sourceDescriptor.sourceSessionId == contractSessionId,
        "contract generation and session identity should reach S02");
    require(contractGeneration != workerGeneration &&
        contractSessionId != source.sourceSessionId,
        "internal worker generation and session identity must not leak into the S02 contract");
    require(normalizedOutput->mediaTimestamp.has_value() &&
        normalizedOutput->mediaTimestamp->value == std::chrono::milliseconds(4000),
        "media timestamp should survive the complete producer/bridge/consumer path");
    require(!consumer.hasActiveSession(),
        "S02 consumer should close the session after the ordered end event");
}

} // namespace

int main()
{
    testActualS01PublisherBridgeAndS02Consumer();
    std::cout << "S01-to-S02 actual runtime bridge integration test passed.\n";
    return EXIT_SUCCESS;
}

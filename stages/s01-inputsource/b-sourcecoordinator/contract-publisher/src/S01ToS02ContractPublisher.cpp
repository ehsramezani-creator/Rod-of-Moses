#include "S01ToS02ContractPublisher.h"

#include <limits>
#include <utility>

namespace inputsource
{
namespace
{

using namespace rod::contracts::s01s02;

SourceKindV1 toContract(framecore::SourceKind value)
{
    switch (value)
    {
    case framecore::SourceKind::Camera: return SourceKindV1::Camera;
    case framecore::SourceKind::ScreenCapture: return SourceKindV1::ScreenCapture;
    case framecore::SourceKind::RecordedFile: return SourceKindV1::RecordedFile;
    case framecore::SourceKind::NetworkStream: return SourceKindV1::NetworkStream;
    case framecore::SourceKind::Unknown:
    default: return SourceKindV1::Unknown;
    }
}

ConnectionKindV1 toContract(framecore::ConnectionKind value)
{
    switch (value)
    {
    case framecore::ConnectionKind::USB: return ConnectionKindV1::USB;
    case framecore::ConnectionKind::WiFi: return ConnectionKindV1::WiFi;
    case framecore::ConnectionKind::Network: return ConnectionKindV1::Network;
    case framecore::ConnectionKind::VirtualDevice: return ConnectionKindV1::VirtualDevice;
    case framecore::ConnectionKind::LocalDevice: return ConnectionKindV1::LocalDevice;
    case framecore::ConnectionKind::File: return ConnectionKindV1::File;
    case framecore::ConnectionKind::Unknown:
    default: return ConnectionKindV1::Unknown;
    }
}

ContractPublishResult reject(std::uint64_t generation, std::string message)
{
    return {false, generation, std::move(message)};
}

} // namespace

S01ToS02ContractPublisher::S01ToS02ContractPublisher(EventHandler handler)
    : handler_(std::move(handler))
{
}

ContractPublishResult S01ToS02ContractPublisher::beginSession(
    const framecore::SourceDescriptor& source,
    const std::string& sourceName,
    std::optional<std::uint64_t> workerGeneration)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!handler_)
        return reject(lastGeneration_, "No S01-to-S02 event handler is configured.");
    if (!activeSessionId_.empty())
        return reject(activeGeneration_, "End the active session before starting a replacement.");
    if (sourceName.empty())
        return reject(lastGeneration_, "Source name must not be empty.");
    if (lastGeneration_ == std::numeric_limits<std::uint64_t>::max())
        return reject(lastGeneration_, "S01 contract generation space is exhausted.");

    const auto generation = ++lastGeneration_;
    const auto sessionId = std::string("s01-stream-") + std::to_string(generation);

    SourceMetadataV1 metadata;
    metadata.sourceName = sourceName;
    metadata.displayName = source.displayName.empty() ? sourceName : source.displayName;
    metadata.sourceId = source.sourceId;
    metadata.sourceKind = toContract(source.sourceKind);
    metadata.connectionKind = toContract(source.connectionKind);
    metadata.backendId = source.backendId;
    metadata.available = source.available;
    metadata.identityStable = source.identityStable;
    metadata.nominalFps = source.nominalFps;

    SessionStartedV1 event;
    event.sessionId = sessionId;
    event.generation = generation;
    event.source = metadata;

    activeGeneration_ = generation;
    activeSessionId_ = sessionId;
    activeWorkerGeneration_ = workerGeneration ? workerGeneration : source.sourceGeneration;
    activeSource_ = metadata;
    lastSequence_ = 0;

    // The application bridge's handler is expected to enqueue and return.
    handler_(S01ToS02Event{std::move(event)});
    return {true, generation, {}};
}

ContractPublishResult S01ToS02ContractPublisher::publishFrame(
    const framecore::StandardFrame& frame,
    const framecore::SourceDescriptor& source)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (activeSessionId_.empty())
        return reject(lastGeneration_, "Cannot publish a frame without an active session.");
    if (activeWorkerGeneration_ && source.sourceGeneration != activeWorkerGeneration_)
        return reject(activeGeneration_, "Frame belongs to a stale or different source worker.");
    if (!frame.isValid())
        return reject(activeGeneration_, "Frame is empty or does not satisfy the StandardFrame contract.");
    if (frame.sequence == 0 || frame.sequence <= lastSequence_)
        return reject(activeGeneration_, "Frame sequence must be non-zero and strictly increasing.");

    FrameAcquiredV1 event;
    event.sessionId = activeSessionId_;
    event.generation = activeGeneration_;
    event.sequence = frame.sequence;
    event.displayFrameNumber = frame.displayFrameNumber;
    event.image = frame.image.clone();
    event.capturedAt = frame.capturedAt;
    if (frame.mediaTimestamp && frame.mediaTimestamp->isValid())
    {
        MediaClockDomainV1 clockDomain = MediaClockDomainV1::Unknown;
        if (frame.mediaTimestamp->clockDomain ==
            framecore::MediaTimestampClockDomain::MediaTimeline)
        {
            clockDomain = MediaClockDomainV1::SourcePresentationTime;
        }
        event.mediaTimestamp = MediaTimestampV1{
            frame.mediaTimestamp->value.count(), clockDomain};
    }

    lastSequence_ = frame.sequence;
    handler_(S01ToS02Event{std::move(event)});
    return {true, activeGeneration_, {}};
}

ContractPublishResult S01ToS02ContractPublisher::endSession(
    rod::contracts::s01s02::SessionEndReasonV1 reason,
    std::string diagnostic)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (activeSessionId_.empty())
        return reject(lastGeneration_, "There is no active session to end.");

    SessionEndedV1 event;
    event.sessionId = activeSessionId_;
    event.generation = activeGeneration_;
    event.reason = reason;
    event.diagnostic = std::move(diagnostic);

    const auto generation = activeGeneration_;
    activeSessionId_.clear();
    activeGeneration_ = 0;
    activeWorkerGeneration_.reset();
    activeSource_ = SourceMetadataV1{};
    lastSequence_ = 0;

    handler_(S01ToS02Event{std::move(event)});
    return {true, generation, {}};
}

bool S01ToS02ContractPublisher::hasActiveSession() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return !activeSessionId_.empty();
}

std::uint64_t S01ToS02ContractPublisher::lastGeneration() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return lastGeneration_;
}

} // namespace inputsource

#include "Adaptor/S01ToS02ContractConsumer.h"

#include "Adaptor/AdaptorProcessor.h"
#include "FrameSource.h"
#include "StandardFrame.h"

#include <QString>

#include <mutex>
#include <utility>

namespace adaptor
{
namespace
{

using namespace rod::contracts::s01s02;

S01ToS02ConsumerResult accepted()
{
    return {true, {}};
}

S01ToS02ConsumerResult rejected(std::string message)
{
    return {false, std::move(message)};
}

framecore::SourceKind toFrameCore(SourceKindV1 value)
{
    switch (value)
    {
    case SourceKindV1::Camera: return framecore::SourceKind::Camera;
    case SourceKindV1::ScreenCapture: return framecore::SourceKind::ScreenCapture;
    case SourceKindV1::RecordedFile: return framecore::SourceKind::RecordedFile;
    case SourceKindV1::NetworkStream: return framecore::SourceKind::NetworkStream;
    case SourceKindV1::Unknown:
    default: return framecore::SourceKind::Unknown;
    }
}

framecore::ConnectionKind toFrameCore(ConnectionKindV1 value)
{
    switch (value)
    {
    case ConnectionKindV1::USB: return framecore::ConnectionKind::USB;
    case ConnectionKindV1::WiFi: return framecore::ConnectionKind::WiFi;
    case ConnectionKindV1::Network: return framecore::ConnectionKind::Network;
    case ConnectionKindV1::VirtualDevice: return framecore::ConnectionKind::VirtualDevice;
    case ConnectionKindV1::LocalDevice: return framecore::ConnectionKind::LocalDevice;
    case ConnectionKindV1::File: return framecore::ConnectionKind::File;
    case ConnectionKindV1::Unknown:
    default: return framecore::ConnectionKind::Unknown;
    }
}

framecore::SourceDescriptor toFrameCore(
    const SourceMetadataV1& source,
    const std::string& sessionId,
    std::uint64_t generation)
{
    framecore::SourceDescriptor descriptor;
    descriptor.sourceId = source.sourceId;
    descriptor.displayName = source.displayName;
    descriptor.sourceKind = toFrameCore(source.sourceKind);
    descriptor.connectionKind = toFrameCore(source.connectionKind);
    descriptor.backendId = source.backendId;
    descriptor.nominalFps = source.nominalFps;
    descriptor.available = source.available;
    descriptor.identityStable = source.identityStable;

    // These are contract-session provenance values, not backend worker IDs.
    descriptor.sourceGeneration = generation;
    descriptor.sourceSessionId = sessionId;
    return descriptor;
}

framecore::StandardFrame toFrameCore(
    const FrameAcquiredV1& event,
    const SourceMetadataV1& source)
{
    framecore::StandardFrame frame;
    frame.image = event.image.clone();
    frame.capturedAt = event.capturedAt;
    frame.standardizedAt = event.capturedAt;
    frame.sourceName = source.sourceName;
    frame.sequence = event.sequence;
    frame.displayFrameNumber = event.displayFrameNumber;

    if (event.mediaTimestamp &&
        event.mediaTimestamp->clockDomain != MediaClockDomainV1::Unknown)
    {
        frame.mediaTimestamp = framecore::MediaTimestamp{
            std::chrono::nanoseconds(event.mediaTimestamp->nanoseconds),
            framecore::MediaTimestampClockDomain::MediaTimeline
        };
    }

    return frame;
}

} // namespace

class S01ToS02ContractConsumer::Impl final
{
public:
    mutable std::mutex eventMutex;
    AdaptorProcessor processor;
    AcquiredFrameStreamValidatorV1 validator;
    SourceMetadataV1 activeSource;
    std::string activeSessionId;
    std::uint64_t activeGeneration = 0;
};

S01ToS02ContractConsumer::S01ToS02ContractConsumer()
    : impl_(std::make_unique<Impl>())
{
}

S01ToS02ContractConsumer::~S01ToS02ContractConsumer() = default;
S01ToS02ContractConsumer::S01ToS02ContractConsumer(
    S01ToS02ContractConsumer&&) noexcept = default;
S01ToS02ContractConsumer& S01ToS02ContractConsumer::operator=(
    S01ToS02ContractConsumer&&) noexcept = default;

S01ToS02ConsumerResult S01ToS02ContractConsumer::configure(
    const ProcessingProfile& profile,
    const AlgorithmInputSpec& algorithmSpec)
{
    if (!impl_)
        return rejected("The S01-to-S02 consumer has been moved from.");

    const auto result = impl_->processor.configure(profile, algorithmSpec);
    if (!result.succeeded())
    {
        std::string message;
        for (const auto& error : result.errors)
        {
            if (!message.empty())
                message += "; ";
            message += error;
        }
        return rejected(std::move(message));
    }

    return accepted();
}

S01ToS02ConsumerResult S01ToS02ContractConsumer::beginSession(
    const SessionStarted& event)
{
    if (!impl_)
        return rejected("The S01-to-S02 consumer has been moved from.");

    std::lock_guard<std::mutex> lock(impl_->eventMutex);
    const auto validation = impl_->validator.accept(event);
    if (!validation.accepted())
        return rejected(validation.message);

    impl_->processor.disconnectSource();
    impl_->activeSource = event.source;
    impl_->activeSessionId = event.sessionId;
    impl_->activeGeneration = event.generation;
    return accepted();
}

S01ToS02ConsumerResult S01ToS02ContractConsumer::acceptFrame(
    const FrameAcquired& event)
{
    if (!impl_)
        return rejected("The S01-to-S02 consumer has been moved from.");

    std::lock_guard<std::mutex> lock(impl_->eventMutex);
    const auto validation = impl_->validator.accept(event);
    if (!validation.accepted())
        return rejected(validation.message);

    const auto frame = toFrameCore(event, impl_->activeSource);
    const auto descriptor = toFrameCore(
        impl_->activeSource, impl_->activeSessionId, impl_->activeGeneration);
    const auto label = QString::fromUtf8(
        impl_->activeSource.sourceName.data(),
        static_cast<qsizetype>(impl_->activeSource.sourceName.size()));

    const auto result = impl_->processor.submitFrame(
        frame, descriptor, label, impl_->activeSource.available);
    if (!result.succeeded())
    {
        std::string message;
        for (const auto& error : result.errors)
        {
            if (!message.empty())
                message += "; ";
            message += error;
        }
        return rejected(std::move(message));
    }

    return accepted();
}

S01ToS02ConsumerResult S01ToS02ContractConsumer::endSession(
    const SessionEnded& event)
{
    if (!impl_)
        return rejected("The S01-to-S02 consumer has been moved from.");

    std::lock_guard<std::mutex> lock(impl_->eventMutex);
    const auto validation = impl_->validator.accept(event);
    if (!validation.accepted())
        return rejected(validation.message);

    impl_->processor.disconnectSource();
    impl_->activeSource = SourceMetadataV1{};
    impl_->activeSessionId.clear();
    impl_->activeGeneration = 0;
    return accepted();
}

S01ToS02ConsumerResult S01ToS02ContractConsumer::resetStream()
{
    if (!impl_)
        return rejected("The S01-to-S02 consumer has been moved from.");

    std::lock_guard<std::mutex> lock(impl_->eventMutex);
    if (!impl_->validator.hasActiveSession())
        return rejected("Cannot reset the stream without an active contract session.");

    impl_->processor.disconnectSource();
    return accepted();
}

bool S01ToS02ContractConsumer::tryGetNext(
    NormalizedFrame& output,
    std::chrono::steady_clock::time_point now)
{
    return impl_ && impl_->processor.tryGetNext(output, now);
}

S01ToS02ConsumerStatus S01ToS02ContractConsumer::status() const
{
    S01ToS02ConsumerStatus snapshot;
    if (!impl_)
        return snapshot;

    std::lock_guard<std::mutex> lock(impl_->eventMutex);
    snapshot.activeSession = impl_->validator.hasActiveSession();
    snapshot.hasInputFrame = impl_->processor.hasInputFrame();
    snapshot.inputInfo = impl_->processor.inputInfo();
    snapshot.temporalStats = impl_->processor.temporalStats();
    return snapshot;
}

bool S01ToS02ContractConsumer::hasActiveSession() const noexcept
{
    if (!impl_)
        return false;
    std::lock_guard<std::mutex> lock(impl_->eventMutex);
    return impl_->validator.hasActiveSession();
}

} // namespace adaptor

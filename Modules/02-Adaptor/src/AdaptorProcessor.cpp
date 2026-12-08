#include "Adaptor/AdaptorProcessor.h"

#include "Adaptor/FrameNormalizer.h"
#include "Adaptor/ProfileValidator.h"

#include <utility>

namespace adaptor
{
namespace
{

AdaptorProcessorResult failure(std::string message)
{
    AdaptorProcessorResult result;
    result.errors.emplace_back(std::move(message));
    return result;
}

} // namespace

AdaptorProcessor::AdaptorProcessor()
    : temporalController_(std::make_unique<TemporalController>(profile_))
{
}

void AdaptorProcessor::appendErrors(
    std::vector<std::string>& destination,
    const std::vector<std::string>& source,
    const std::string& prefix)
{
    for (const std::string& error : source)
        destination.emplace_back(prefix + error);
}

SourceFrameInfo AdaptorProcessor::makeSourceInfo(const InputFrameInfo& info)
{
    SourceFrameInfo source;
    source.width = info.width;
    source.height = info.height;
    source.nominalFps = info.nominalFps;
    source.pixelFormat = PixelFormat::BGR8;
    source.colorSpace = ColorSpace::BGR;

    // FrameNormalizer always creates independently-owned output storage
    // (including the no-resize path), so the algorithm-facing normalized
    // frame is contiguous even when the capture source supplied an ROI.
    source.contiguousMemory = true;
    source.frameAvailable = info.frameAvailable;
    return source;
}

AdaptorProcessorResult AdaptorProcessor::configure(
    const ProcessingProfile& profile,
    const AlgorithmInputSpec& algorithmSpec)
{
    std::lock_guard<std::mutex> lock(mutex_);

    AdaptorProcessorResult result;
    appendErrors(result.errors, profile.validate(), "Invalid processing profile: ");
    appendErrors(result.errors, algorithmSpec.validate(),
                 "Invalid algorithm input specification: ");
    if (!result.errors.empty())
        return result;

    // Build a complete replacement off to the side. The active configuration
    // and pending stream remain untouched unless every step succeeds.
    auto replacementController = std::make_unique<TemporalController>(profile);

    if (inputAdapter_.hasFrame())
    {
        const auto validation = ProfileValidator::validate(
            profile, algorithmSpec, makeSourceInfo(inputAdapter_.latestInfo()));
        result.errors.insert(
            result.errors.end(), validation.errors.begin(), validation.errors.end());

        if (!result.errors.empty())
            return result;

        const auto normalized = FrameNormalizer::normalize(
            *inputAdapter_.latestFrame(), profile,
            inputAdapter_.latestSourceDescriptor());
        if (!normalized.succeeded())
        {
            appendErrors(result.errors, normalized.errors, "Normalization failed: ");
            return result;
        }

        if (!replacementController->submit(normalized.frame))
        {
            result.errors.emplace_back(
                "The latest normalized frame was rejected by the temporal controller.");
            return result;
        }
    }

    profile_ = profile;
    algorithmSpec_ = algorithmSpec;
    temporalController_ = std::move(replacementController);

    result.success = true;
    return result;
}

AdaptorProcessorResult AdaptorProcessor::submitFrame(
    const framecore::StandardFrame& frame,
    const QString& sourceLabel,
    bool sourceConnected)
{
    framecore::SourceDescriptor descriptor;
    descriptor.displayName = sourceLabel.toStdString();
    descriptor.available = sourceConnected;
    auto result = submitFrame(frame, descriptor, sourceLabel, sourceConnected);
    return result;
}

AdaptorProcessorResult AdaptorProcessor::submitFrame(
    const framecore::StandardFrame& frame,
    const framecore::SourceDescriptor& sourceDescriptor,
    const QString& sourceLabel,
    bool sourceConnected)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!frame.isValid())
        return failure("Input frame is invalid; expected a non-empty BGR8 StandardFrame.");
    if (sourceLabel.trimmed().isEmpty())
        return failure("Source label must not be empty.");

    // A source identity change starts a new input and temporal stream. This
    // also prevents FPS measurement from spanning two different devices.
    const QString descriptorSourceId = sourceDescriptor.sourceId.empty()
        ? QStringLiteral("Unavailable")
        : QString::fromUtf8(sourceDescriptor.sourceId.data(),
            static_cast<qsizetype>(sourceDescriptor.sourceId.size()));
    const auto& previousDescriptor = inputAdapter_.latestSourceDescriptor();
    if (inputAdapter_.hasFrame() &&
        (inputAdapter_.latestInfo().sourceName != sourceLabel ||
         inputAdapter_.latestInfo().sourceId != descriptorSourceId ||
         previousDescriptor.sourceGeneration != sourceDescriptor.sourceGeneration ||
         previousDescriptor.sourceSessionId != sourceDescriptor.sourceSessionId))
    {
        inputAdapter_.clear();
        temporalController_->reset();
    }
    if (!inputAdapter_.submitFrame(frame, sourceDescriptor, sourceLabel, sourceConnected))
        return failure("InputFrameAdapter rejected the standardized frame.");
    const auto sourceInfo = makeSourceInfo(inputAdapter_.latestInfo());
    const auto validation = ProfileValidator::validate(profile_, algorithmSpec_, sourceInfo);
    if (!validation.isCompatible())
    {
        temporalController_->reset();
        AdaptorProcessorResult result;
        result.errors = validation.errors;
        return result;
    }
    const auto normalized = FrameNormalizer::normalize(
        *inputAdapter_.latestFrame(), profile_,
        inputAdapter_.latestSourceDescriptor());
    if (!normalized.succeeded())
    {
        temporalController_->reset();
        AdaptorProcessorResult result;
        appendErrors(result.errors, normalized.errors, "Normalization failed: ");
        return result;
    }
    if (!temporalController_->submit(normalized.frame))
    {
        temporalController_->reset();
        return failure("TemporalController rejected the normalized frame.");
    }

    AdaptorProcessorResult result;
    result.success = true;
    return result;
}

bool AdaptorProcessor::tryGetNext(NormalizedFrame& output, TimePoint now)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const bool available = temporalController_->tryGetNext(output, now);
    return available;
}

void AdaptorProcessor::disconnectSource()
{
    std::lock_guard<std::mutex> lock(mutex_);
    inputAdapter_.clear();
    temporalController_->reset();
}

bool AdaptorProcessor::hasInputFrame() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return inputAdapter_.hasFrame();
}

InputFrameInfo AdaptorProcessor::inputInfo() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return inputAdapter_.latestInfo();
}

TemporalController::Stats AdaptorProcessor::temporalStats() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return temporalController_->stats();
}

ProcessingProfile AdaptorProcessor::profile() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return profile_;
}

} // namespace adaptor

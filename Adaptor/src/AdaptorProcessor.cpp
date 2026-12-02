#include "Adaptor/AdaptorProcessor.h"

#include "Adaptor/FrameNormalizer.h"
#include "Adaptor/ProfileValidator.h"

#include <iostream>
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
    std::cerr << "[ ADAPTOR TRACE ] compatibility overload: begin" << std::endl;
    framecore::SourceDescriptor descriptor;
    std::cerr << "[ ADAPTOR TRACE ] source descriptor: begin" << std::endl;
    descriptor.displayName = sourceLabel.toStdString();
    descriptor.available = sourceConnected;
    std::cerr << "[ ADAPTOR TRACE ] source descriptor: complete" << std::endl;
    auto result = submitFrame(frame, descriptor, sourceLabel, sourceConnected);
    std::cerr << "[ ADAPTOR TRACE ] compatibility overload: complete" << std::endl;
    return result;
}

AdaptorProcessorResult AdaptorProcessor::submitFrame(
    const framecore::StandardFrame& frame,
    const framecore::SourceDescriptor& sourceDescriptor,
    const QString& sourceLabel,
    bool sourceConnected)
{
    std::cerr << "[ ADAPTOR TRACE ] descriptor overload: entered" << std::endl;
    std::lock_guard<std::mutex> lock(mutex_);
    std::cerr << "[ ADAPTOR TRACE ] processor mutex: acquired" << std::endl;

    std::cerr << "[ ADAPTOR TRACE ] StandardFrame validity: begin" << std::endl;
    if (!frame.isValid())
        return failure("Input frame is invalid; expected a non-empty BGR8 StandardFrame.");
    std::cerr << "[ ADAPTOR TRACE ] StandardFrame validity: complete" << std::endl;

    std::cerr << "[ ADAPTOR TRACE ] source label validation: begin" << std::endl;
    if (sourceLabel.trimmed().isEmpty())
        return failure("Source label must not be empty.");
    std::cerr << "[ ADAPTOR TRACE ] source label validation: complete" << std::endl;

    // A source identity change starts a new input and temporal stream. This
    // also prevents FPS measurement from spanning two different devices.
    std::cerr << "[ ADAPTOR TRACE ] descriptor source ID conversion: begin" << std::endl;
    const QString descriptorSourceId = sourceDescriptor.sourceId.empty()
        ? QStringLiteral("Unavailable")
        : QString::fromUtf8(sourceDescriptor.sourceId.data(),
            static_cast<qsizetype>(sourceDescriptor.sourceId.size()));
    std::cerr << "[ ADAPTOR TRACE ] descriptor source ID conversion: complete" << std::endl;
    std::cerr << "[ ADAPTOR TRACE ] source identity comparison: begin" << std::endl;
    if (inputAdapter_.hasFrame() &&
        (inputAdapter_.latestInfo().sourceName != sourceLabel ||
         inputAdapter_.latestInfo().sourceId != descriptorSourceId))
    {
        inputAdapter_.clear();
        temporalController_->reset();
    }
    std::cerr << "[ ADAPTOR TRACE ] source identity comparison: complete" << std::endl;

    std::cerr << "[ ADAPTOR TRACE ] InputFrameAdapter::submitFrame: begin" << std::endl;
    if (!inputAdapter_.submitFrame(frame, sourceDescriptor, sourceLabel, sourceConnected))
        return failure("InputFrameAdapter rejected the standardized frame.");
    std::cerr << "[ ADAPTOR TRACE ] InputFrameAdapter::submitFrame: complete" << std::endl;

    std::cerr << "[ ADAPTOR TRACE ] SourceFrameInfo construction: begin" << std::endl;
    const auto sourceInfo = makeSourceInfo(inputAdapter_.latestInfo());
    std::cerr << "[ ADAPTOR TRACE ] SourceFrameInfo construction: complete" << std::endl;
    std::cerr << "[ ADAPTOR TRACE ] ProfileValidator::validate: begin" << std::endl;
    const auto validation = ProfileValidator::validate(profile_, algorithmSpec_, sourceInfo);
    std::cerr << "[ ADAPTOR TRACE ] ProfileValidator::validate: complete" << std::endl;
    if (!validation.isCompatible())
    {
        temporalController_->reset();
        AdaptorProcessorResult result;
        result.errors = validation.errors;
        return result;
    }

    std::cerr << "[ ADAPTOR TRACE ] FrameNormalizer::normalize: begin" << std::endl;
    const auto normalized = FrameNormalizer::normalize(
        *inputAdapter_.latestFrame(), profile_,
        inputAdapter_.latestSourceDescriptor());
    std::cerr << "[ ADAPTOR TRACE ] FrameNormalizer::normalize: complete" << std::endl;
    if (!normalized.succeeded())
    {
        temporalController_->reset();
        AdaptorProcessorResult result;
        appendErrors(result.errors, normalized.errors, "Normalization failed: ");
        return result;
    }

    std::cerr << "[ ADAPTOR TRACE ] TemporalController::submit: begin" << std::endl;
    if (!temporalController_->submit(normalized.frame))
    {
        temporalController_->reset();
        return failure("TemporalController rejected the normalized frame.");
    }
    std::cerr << "[ ADAPTOR TRACE ] TemporalController::submit: complete" << std::endl;

    AdaptorProcessorResult result;
    result.success = true;
    std::cerr << "[ ADAPTOR TRACE ] descriptor overload: complete" << std::endl;
    return result;
}

bool AdaptorProcessor::tryGetNext(NormalizedFrame& output, TimePoint now)
{
    std::cerr << "[ ADAPTOR TRACE ] tryGetNext: entered" << std::endl;
    std::lock_guard<std::mutex> lock(mutex_);
    std::cerr << "[ ADAPTOR TRACE ] tryGetNext: processor mutex acquired" << std::endl;
    std::cerr << "[ ADAPTOR TRACE ] TemporalController::tryGetNext: begin" << std::endl;
    const bool available = temporalController_->tryGetNext(output, now);
    std::cerr << "[ ADAPTOR TRACE ] TemporalController::tryGetNext: complete (available="
              << (available ? "true" : "false") << ")" << std::endl;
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

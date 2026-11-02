#pragma once

#include "Adaptor/AlgorithmInputSpec.h"
#include "Adaptor/InputFrameAdapter.h"
#include "Adaptor/NormalizedFrame.h"
#include "Adaptor/ProcessingProfile.h"
#include "Adaptor/ProfileValidator.h"
#include "Adaptor/TemporalController.h"
#include "FrameSource.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace adaptor
{

struct AdaptorProcessorResult final
{
    bool success = false;
    std::vector<std::string> errors;

    bool succeeded() const noexcept
    {
        return success && errors.empty();
    }
};

// Coordinates the independent input, validation, spatial-normalization and
// temporal-control components. It does not capture frames or know algorithms.
class AdaptorProcessor final
{
public:
    using TimePoint = TemporalController::TimePoint;

    AdaptorProcessor();

    AdaptorProcessor(const AdaptorProcessor&) = delete;
    AdaptorProcessor& operator=(const AdaptorProcessor&) = delete;

    // Applies a profile/specification as one transaction. If a source frame is
    // already available, the new configuration is validated and that latest
    // frame is normalized into a fresh temporal stream before commit.
    AdaptorProcessorResult configure(
        const ProcessingProfile& profile,
        const AlgorithmInputSpec& algorithmSpec);

    // Accepts one standardized frame, validates the active contract, performs
    // spatial/pixel normalization, then submits the result to temporal control.
    AdaptorProcessorResult submitFrame(
        const framecore::StandardFrame& frame,
        const framecore::SourceDescriptor& sourceDescriptor,
        const QString& sourceLabel,
        bool sourceConnected = true);

    // Compatibility overload for callers without source metadata.
    AdaptorProcessorResult submitFrame(
        const framecore::StandardFrame& frame,
        const QString& sourceLabel,
        bool sourceConnected = true);

    // Pulls at most one fresh normalized frame according to the active policy.
    bool tryGetNext(
        NormalizedFrame& output,
        TimePoint now = TemporalController::Clock::now());

    // A disconnect invalidates the current input and any pending output while
    // preserving cumulative temporal statistics.
    void disconnectSource();

    bool hasInputFrame() const;
    InputFrameInfo inputInfo() const;
    TemporalController::Stats temporalStats() const;
    ProcessingProfile profile() const;

private:
    static SourceFrameInfo makeSourceInfo(const InputFrameInfo& info);
    static void appendErrors(
        std::vector<std::string>& destination,
        const std::vector<std::string>& source,
        const std::string& prefix);

    mutable std::mutex mutex_;
    InputFrameAdapter inputAdapter_;
    ProcessingProfile profile_;
    AlgorithmInputSpec algorithmSpec_;
    std::unique_ptr<TemporalController> temporalController_;
};

} // namespace adaptor

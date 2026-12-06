#include "Adaptor/AdaptorProcessor.h"

#include <opencv2/core.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>

namespace
{

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

void expect(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

framecore::StandardFrame makeFrame(
    std::uint64_t sequence,
    Clock::time_point capturedAt,
    int width = 4,
    int height = 2)
{
    framecore::StandardFrame frame;
    frame.image = cv::Mat(height, width, CV_8UC3, cv::Scalar(10, 20, 30));
    frame.sourceName = "test-source";
    frame.sequence = sequence;
    frame.mediaTimestamp = framecore::MediaTimestamp{std::chrono::milliseconds(1234),
        framecore::MediaTimestampClockDomain::MediaTimeline};
    frame.capturedAt = capturedAt;
    frame.standardizedAt = capturedAt;
    return frame;
}

void testEndToEndDefaultPipeline()
{
    adaptor::AdaptorProcessor processor;

    const auto start = Clock::time_point{} + 10s;
    const auto input = makeFrame(1, start);
    const auto accepted = processor.submitFrame(input, QStringLiteral("Direct"));
    expect(accepted.succeeded(), "valid standardized frame passes the full pipeline");
    adaptor::NormalizedFrame output;
    const bool available = processor.tryGetNext(output, start);
    expect(available, "normalized frame is available to downstream");
    expect(output.isValid(), "pipeline output satisfies NormalizedFrame contract");
    expect(output.sequence == 1 && output.sourceName == "test-source",
           "pipeline preserves source identity and sequence");
    expect(output.mediaTimestamp.has_value() &&
           output.mediaTimestamp->value == std::chrono::milliseconds(1234) &&
           output.mediaTimestamp->clockDomain == framecore::MediaTimestampClockDomain::MediaTimeline,
           "algorithm-facing normalized frame preserves media time and its clock domain");
    expect(output.image.size() == cv::Size(4, 2),
           "default profile preserves source dimensions");
}

void testSourceDescriptorPassesThroughProcessor()
{
    adaptor::AdaptorProcessor processor;
    const auto start = Clock::time_point{} + 15s;

    framecore::SourceDescriptor descriptor;
    descriptor.sourceId = "recording://session-17";
    descriptor.displayName = "test-recording.mp4";
    descriptor.sourceKind = framecore::SourceKind::RecordedFile;
    descriptor.connectionKind = framecore::ConnectionKind::File;
    descriptor.backendId = "OpenCV.VideoCapture";
    descriptor.nominalFps = 60.0;
    descriptor.available = true;
    descriptor.identityStable = false;
    descriptor.sourceGeneration = 7;
    descriptor.sourceSessionId = "capture-pipeline:2:7";

    adaptor::ProcessingProfile fpsProfile;
    expect(fpsProfile.setTargetFps(30.0), "delivery cap configured");
    adaptor::AlgorithmInputSpec fpsSpec;
    expect(fpsSpec.setMinimumFps(25.0), "minimum source capability configured");
    expect(processor.configure(fpsProfile, fpsSpec).succeeded(),
           "60 FPS nominal source satisfies a 25 FPS capability requirement under a 30 FPS cap");

    const auto result = processor.submitFrame(
        makeFrame(5, start), descriptor, QStringLiteral("Recorded"));
    expect(result.succeeded(), "frame with source descriptor passes the processor");

    const auto info = processor.inputInfo();
    expect(info.sourceId == QStringLiteral("recording://session-17"),
           "source ID reaches Adaptor input metadata");
    expect(info.sourceKind == QStringLiteral("RecordedFile"),
           "source kind reaches Adaptor input metadata");
    expect(info.connectionKind == QStringLiteral("File"),
           "connection kind reaches Adaptor input metadata");
    expect(info.backendId == QStringLiteral("OpenCV.VideoCapture"),
           "backend ID reaches Adaptor input metadata");
    expect(info.nominalFps == 60.0,
           "nominal source capability reaches Adaptor input metadata separately from measured FPS");

    adaptor::NormalizedFrame output;
    expect(processor.tryGetNext(output, start), "descriptor-bearing normalized output is delivered");
    expect(output.mediaTimestamp.has_value() &&
           output.mediaTimestamp->value == std::chrono::milliseconds(1234),
           "media timestamp remains available at the algorithm-facing boundary");
    expect(output.sourceDescriptor.sourceId == descriptor.sourceId &&
           output.sourceDescriptor.displayName == descriptor.displayName &&
           output.sourceDescriptor.sourceKind == descriptor.sourceKind &&
           output.sourceDescriptor.connectionKind == descriptor.connectionKind &&
           output.sourceDescriptor.backendId == descriptor.backendId &&
           output.sourceDescriptor.nominalFps == descriptor.nominalFps &&
           output.sourceDescriptor.sourceGeneration == descriptor.sourceGeneration &&
           output.sourceDescriptor.sourceSessionId == descriptor.sourceSessionId &&
           output.sourceDescriptor.available == descriptor.available &&
           output.sourceDescriptor.identityStable == descriptor.identityStable,
           "all descriptor fields reach the algorithm-facing normalized frame");

    adaptor::ProcessingProfile replacement;
    expect(replacement.setTargetDimensions(8, 4), "replacement profile dimensions configured");
    expect(processor.configure(replacement, adaptor::AlgorithmInputSpec{}).succeeded(),
           "profile reconfiguration succeeds with the latest source descriptor");
    expect(processor.tryGetNext(output, start), "reconfigured normalized output is delivered");
    expect(output.sourceDescriptor.sourceId == descriptor.sourceId &&
           output.sourceDescriptor.backendId == descriptor.backendId &&
           output.sourceDescriptor.identityStable == descriptor.identityStable &&
           output.sourceDescriptor.sourceGeneration == descriptor.sourceGeneration &&
           output.sourceDescriptor.sourceSessionId == descriptor.sourceSessionId,
           "source descriptor survives profile re-normalization");
    expect(output.mediaTimestamp.has_value() &&
           output.mediaTimestamp->value == std::chrono::milliseconds(1234),
           "media timestamp survives profile re-normalization");
}

void testProfileControlsSpatialAndPixelNormalization()
{
    adaptor::AdaptorProcessor processor;
    adaptor::ProcessingProfile profile;
    expect(profile.setTargetDimensions(8, 8), "target dimensions configured");
    expect(profile.setAspectRatioPolicy(adaptor::AspectRatioPolicy::Stretch),
           "aspect policy configured");
    expect(profile.setPixelFormat(adaptor::PixelFormat::GRAY8), "gray format configured");
    expect(profile.setColorSpace(adaptor::ColorSpace::Gray), "gray color space configured");

    adaptor::AlgorithmInputSpec spec;
    expect(spec.setMinimumDimensions(8, 8), "algorithm minimum dimensions configured");
    expect(spec.setMaximumDimensions(8, 8), "algorithm maximum dimensions configured");
    expect(spec.setAcceptedPixelFormats({adaptor::PixelFormat::GRAY8}),
           "algorithm accepts gray frames");
    expect(spec.setAcceptedColorSpaces({adaptor::ColorSpace::Gray}),
           "algorithm accepts gray color space");

    expect(processor.configure(profile, spec).succeeded(),
           "compatible profile and algorithm specification are configured");

    const auto start = Clock::time_point{} + 20s;
    expect(processor.submitFrame(makeFrame(1, start), QStringLiteral("Recorded")).succeeded(),
           "source frame is accepted under configured profile");

    adaptor::NormalizedFrame output;
    expect(processor.tryGetNext(output, start), "configured output is delivered");
    expect(output.image.size() == cv::Size(8, 8), "profile target dimensions are applied");
    expect(output.image.type() == CV_8UC1, "profile gray conversion is applied");
    expect(output.pixelFormat == adaptor::PixelFormat::GRAY8,
           "normalized pixel format is reported");
}

void testIncompatibleProfileIsRejectedWithoutReplacingActiveProfile()
{
    adaptor::AdaptorProcessor processor;
    adaptor::ProcessingProfile initial;
    expect(initial.setTargetDimensions(4, 2), "initial profile configured");
    expect(processor.configure(initial, adaptor::AlgorithmInputSpec{}).succeeded(),
           "initial profile is active");

    adaptor::ProcessingProfile incompatible;
    expect(incompatible.setTargetDimensions(16, 16), "replacement dimensions configured");
    adaptor::AlgorithmInputSpec restrictive;
    expect(restrictive.setMaximumDimensions(8, 8), "algorithm maximum configured");

    const auto start = Clock::time_point{} + 30s;
    expect(processor.submitFrame(makeFrame(1, start), QStringLiteral("Direct")).succeeded(),
           "source frame accepted under active profile");

    const auto rejected = processor.configure(incompatible, restrictive);
    expect(!rejected.succeeded(), "incompatible profile change is rejected");
    expect(processor.profile().targetWidth() == 4 &&
           processor.profile().targetHeight() == 2,
           "rejected profile change leaves active profile unchanged");

    adaptor::NormalizedFrame output;
    expect(processor.tryGetNext(output, start), "old valid pending frame remains deliverable");
    expect(output.image.size() == cv::Size(4, 2),
           "pending frame retains the old active profile");
}

void testProfileChangeReplacesPendingFrameAndStream()
{
    adaptor::AdaptorProcessor processor;
    const auto start = Clock::time_point{} + 40s;

    expect(processor.submitFrame(makeFrame(1, start), QStringLiteral("Direct")).succeeded(),
           "first frame accepted");

    adaptor::ProcessingProfile replacement;
    expect(replacement.setTargetDimensions(8, 4), "replacement dimensions configured");
    expect(processor.configure(replacement, adaptor::AlgorithmInputSpec{}).succeeded(),
           "profile change commits successfully");

    adaptor::NormalizedFrame output;
    expect(processor.tryGetNext(output, start), "latest source frame is re-normalized on profile change");
    expect(output.image.size() == cv::Size(8, 4),
           "no pending output from the previous profile is delivered");
    expect(output.sequence == 1, "re-normalized latest frame keeps its source sequence");
    expect(processor.temporalStats().accepted == 1,
           "replacement temporal stream starts with one freshly normalized frame");
}

void testDisconnectClearsInputAndPendingOutput()
{
    adaptor::AdaptorProcessor processor;
    const auto start = Clock::time_point{} + 50s;
    expect(processor.submitFrame(makeFrame(1, start), QStringLiteral("Webcam")).succeeded(),
           "webcam frame accepted");

    processor.disconnectSource();

    adaptor::NormalizedFrame output;
    expect(!processor.hasInputFrame(), "disconnect clears current input frame");
    expect(!processor.tryGetNext(output, start), "disconnect clears pending normalized output");
    expect(!processor.temporalStats().streamActive,
           "disconnect marks temporal stream inactive");
    expect(processor.temporalStats().accepted == 1,
           "disconnect retains cumulative temporal statistics");
}

void testTemporaryForwardingPausePreservesAdaptorInput()
{
    adaptor::AdaptorProcessor processor;
    const auto start = Clock::time_point{} + 70s;

    auto first = makeFrame(1, start);
    first.displayFrameNumber = 41;
    expect(processor.submitFrame(first, QStringLiteral("Direct")).succeeded(),
           "first frame is accepted before temporary forwarding pause");

    adaptor::NormalizedFrame output;
    expect(processor.tryGetNext(output, start),
           "first frame is delivered before temporary forwarding pause");
    expect(output.sequence == 1, "initial processing sequence is one");
    expect(processor.hasInputFrame(), "Adaptor retains its latest input while forwarding is paused");
    expect(processor.inputInfo().frameNumber == 41,
           "Adaptor metadata remains available during the pause");

    // No disconnect/reset occurs during the pause; the next frame arrives later
    // but continues the same processing sequence and temporal stream.
    auto resumed = makeFrame(2, start + 5s);
    resumed.displayFrameNumber = 42;
    expect(processor.submitFrame(resumed, QStringLiteral("Direct")).succeeded(),
           "resumed frame is accepted without disconnecting the Adaptor");
    expect(processor.tryGetNext(output, start + 5s),
           "resumed frame is delivered through the existing temporal stream");
    expect(output.sequence == 2,
           "processing sequence continues monotonically after the pause");
    expect(processor.inputInfo().frameNumber == 42,
           "Adaptor metadata advances to the resumed frame");

    const auto stats = processor.temporalStats();
    expect(stats.accepted == 2 && stats.delivered == 2,
           "accepted/delivered temporal statistics are preserved across pause and resume");
    expect(stats.droppedOutOfOrder == 0,
           "resuming after a pause does not produce an out-of-order frame");
}

void testAdaptorFrameNumberCanBeIndependentFromSourceFrameNumber()
{
    adaptor::AdaptorProcessor processor;
    const auto start = Clock::time_point{} + 75s;

    auto first = makeFrame(9001, start);
    first.displayFrameNumber = 1;
    expect(processor.submitFrame(first, QStringLiteral("Direct")).succeeded(),
           "first Adaptor-stamped frame is accepted");
    expect(processor.inputInfo().frameNumber == 1,
           "Adaptor metadata uses its own display counter, not the source sequence");

    auto second = makeFrame(9002, start + 1s);
    second.displayFrameNumber = 2;
    expect(processor.submitFrame(second, QStringLiteral("Direct")).succeeded(),
           "second Adaptor-stamped frame is accepted");
    expect(processor.inputInfo().frameNumber == 2,
           "Adaptor frame counter advances independently of the source sequence");
}

void testDirectWindowIdentityStartsFreshStream()
{
    adaptor::AdaptorProcessor processor;
    const auto start = Clock::time_point{} + 80s;

    framecore::SourceDescriptor firstWindow;
    firstWindow.sourceId = "windows-hwnd:100:4096";
    firstWindow.displayName = "Direct";
    firstWindow.sourceKind = framecore::SourceKind::ScreenCapture;
    firstWindow.connectionKind = framecore::ConnectionKind::LocalDevice;
    firstWindow.backendId = "Windows.Graphics.Capture";
    firstWindow.available = true;
    firstWindow.identityStable = false;

    expect(processor.submitFrame(
        makeFrame(1, start), firstWindow, QStringLiteral("Direct")).succeeded(),
        "first Direct window frame is accepted");
    adaptor::NormalizedFrame output;
    expect(processor.tryGetNext(output, start) && output.sequence == 1,
        "first Direct window starts its sequence at one");

    framecore::SourceDescriptor secondWindow = firstWindow;
    secondWindow.sourceId = "windows-hwnd:200:8192";
    expect(processor.submitFrame(
        makeFrame(1, start + 1s), secondWindow, QStringLiteral("Direct")).succeeded(),
        "a different Direct window is recognized as a new source despite the shared label");
    expect(processor.tryGetNext(output, start + 1s),
        "the first frame from the replacement Direct window is deliverable");
    expect(output.sequence == 1,
        "the replacement Direct window may restart its source sequence at one");
    expect(output.sourceDescriptor.sourceId == secondWindow.sourceId,
        "normalized output carries the replacement window identity");
    expect(processor.temporalStats().droppedOutOfOrder == 0,
        "the replacement window's first frame is not rejected as out of order");
}

void testReopenedSameSourceStartsFreshSessionStream()
{
    adaptor::AdaptorProcessor processor;
    const auto start = Clock::time_point{} + 85s;

    framecore::SourceDescriptor firstSession;
    firstSession.sourceId = "camera://stable-device";
    firstSession.sourceKind = framecore::SourceKind::Camera;
    firstSession.sourceGeneration = 3;
    firstSession.sourceSessionId = "capture-pipeline:10:3";

    expect(processor.submitFrame(
        makeFrame(1, start), firstSession, QStringLiteral("Webcam")).succeeded(),
        "first worker session frame is accepted");
    adaptor::NormalizedFrame output;
    expect(processor.tryGetNext(output, start) && output.sequence == 1,
        "first worker session starts at processing sequence one");

    auto replacementSession = firstSession;
    replacementSession.sourceGeneration = 4;
    replacementSession.sourceSessionId = "capture-pipeline:11:4";
    expect(processor.submitFrame(
        makeFrame(1, start + 1s), replacementSession,
        QStringLiteral("Webcam")).succeeded(),
        "reopening the same physical device with a new session is accepted");
    expect(processor.tryGetNext(output, start + 1s),
        "first frame from replacement session is delivered");
    expect(output.sequence == 1 &&
           output.sourceDescriptor.sourceGeneration == 4 &&
           output.sourceDescriptor.sourceSessionId == "capture-pipeline:11:4",
        "replacement session provenance is preserved with a fresh temporal sequence");
    expect(output.coordinateTransform->sourceGeneration == 4 &&
           output.coordinateTransform->sourceSessionId == "capture-pipeline:11:4",
        "coordinate transform is bound to the replacement worker session");
    expect(processor.temporalStats().droppedOutOfOrder == 0,
        "new session generation is not rejected as an out-of-order frame");
}

void testInvalidFrameDoesNotCorruptPendingOutput()
{
    adaptor::AdaptorProcessor processor;
    const auto start = Clock::time_point{} + 60s;
    expect(processor.submitFrame(makeFrame(1, start), QStringLiteral("Direct")).succeeded(),
           "valid frame accepted");

    framecore::StandardFrame invalid;
    expect(!processor.submitFrame(invalid, QStringLiteral("Direct")).succeeded(),
           "invalid input is rejected");

    adaptor::NormalizedFrame output;
    expect(processor.tryGetNext(output, start),
           "invalid input does not destroy the previous valid pending output");
    expect(output.sequence == 1, "previous valid output remains intact");
}

} // namespace

int main()
{
    testEndToEndDefaultPipeline();
    testSourceDescriptorPassesThroughProcessor();
    testProfileControlsSpatialAndPixelNormalization();
    testIncompatibleProfileIsRejectedWithoutReplacingActiveProfile();
    testProfileChangeReplacesPendingFrameAndStream();
    testDisconnectClearsInputAndPendingOutput();
    testTemporaryForwardingPausePreservesAdaptorInput();
    testAdaptorFrameNumberCanBeIndependentFromSourceFrameNumber();
    testDirectWindowIdentityStartsFreshStream();
    testReopenedSameSourceStartsFreshSessionStream();
    testInvalidFrameDoesNotCorruptPendingOutput();

    std::cout << "All AdaptorProcessor tests passed.\n";
    return EXIT_SUCCESS;
}

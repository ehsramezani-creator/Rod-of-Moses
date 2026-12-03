#include "Adaptor/TemporalController.h"

#include <opencv2/core.hpp>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{

using Clock = adaptor::TemporalController::Clock;
using TimePoint = adaptor::TemporalController::TimePoint;
using namespace std::chrono_literals;

void expect(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

adaptor::NormalizedFrame makeFrame(
    std::uint64_t sequence,
    TimePoint capturedAt,
    const std::string& source = "TestSource")
{
    adaptor::NormalizedFrame frame;
    frame.image = cv::Mat(2, 2, CV_8UC3, cv::Scalar(
        static_cast<unsigned char>(sequence % 255), 20, 30));
    frame.sourceName = source;
    frame.sequence = sequence;
    frame.capturedAt = capturedAt;
    frame.normalizedAt = capturedAt;
    return frame;
}

adaptor::ProcessingProfile makeProfile(
    adaptor::FrameSelectionPolicy policy,
    double fps)
{
    adaptor::ProcessingProfile profile;
    expect(profile.setFrameSelectionPolicy(policy), "selection policy configured");
    expect(profile.setTargetFps(fps), "target FPS configured");
    return profile;
}

void testDropRejectsFramesAboveTargetRate()
{
    const auto start = TimePoint{} + 10s;
    adaptor::TemporalController controller(
        makeProfile(adaptor::FrameSelectionPolicy::Drop, 10.0));

    auto firstFrame = makeFrame(1, start);
    const bool firstFrameValid = firstFrame.isValid();
    const bool firstFrameAccepted = controller.submit(std::move(firstFrame));
    if (!firstFrameAccepted)
    {
        const auto stats = controller.stats();
        std::cerr
            << "TemporalController diagnostic: valid=" << firstFrameValid
            << ", droppedInvalid=" << stats.droppedInvalid
            << ", droppedOutOfOrder=" << stats.droppedOutOfOrder
            << ", droppedRateLimit=" << stats.droppedRateLimit
            << ", accepted=" << stats.accepted
            << ", targetFps=" << stats.targetFps
            << '\n';
    }
    expect(firstFrameAccepted, "first frame is accepted");
    expect(controller.submit(makeFrame(2, start + 100ms)),
           "frame at exact interval boundary is accepted");
    expect(!controller.submit(makeFrame(3, start + 150ms)),
           "frame arriving before the next interval is dropped");

    adaptor::NormalizedFrame output;
    expect(controller.tryGetNext(output, start + 100ms), "accepted frame can be pulled");
    expect(output.sequence == 2, "pending frame is the latest accepted frame");
    const auto stats = controller.stats();
    expect(stats.droppedRateLimit == 1, "rate-limited frame is counted");
    expect(stats.delivered == 1, "one frame is counted as delivered");
}

void testLatestReplacesPendingAndLimitsDeliveryRate()
{
    const auto start = TimePoint{} + 20s;
    adaptor::TemporalController controller(
        makeProfile(adaptor::FrameSelectionPolicy::Latest, 10.0));

    expect(controller.submit(makeFrame(1, start)), "first frame accepted");
    adaptor::NormalizedFrame output;
    expect(controller.tryGetNext(output, start), "first frame delivered immediately");
    expect(output.sequence == 1, "first sequence delivered");

    expect(controller.submit(makeFrame(2, start + 20ms)), "second frame accepted");
    expect(controller.submit(makeFrame(3, start + 40ms)), "third frame accepted");
    expect(!controller.tryGetNext(output, start + 50ms),
           "delivery is blocked before target interval");
    expect(controller.tryGetNext(output, start + 100ms),
           "latest frame is delivered at target interval");
    expect(output.sequence == 3, "older pending frame was replaced by latest");
    const auto stats = controller.stats();
    expect(stats.replacedPending == 1,
           "replacement of a pending frame is counted");
    expect(stats.targetFps == 10.0, "configured target FPS is reported");
    expect(stats.measuredInputFps == 50.0, "input FPS is measured from capture timestamps");
    expect(stats.actualOutputFps == 10.0, "actual output FPS is measured from delivery timestamps");
}

void testFixedIntervalUsesScheduleAndSkipsMissedSlots()
{
    const auto start = TimePoint{} + 30s;
    adaptor::TemporalController controller(
        makeProfile(adaptor::FrameSelectionPolicy::FixedInterval, 10.0));

    expect(controller.submit(makeFrame(1, start)), "first frame accepted");
    adaptor::NormalizedFrame output;
    expect(!controller.tryGetNext(output, start - 1ms),
           "fixed interval does not deliver before its schedule origin");
    expect(controller.tryGetNext(output, start), "first scheduled frame delivered");
    expect(output.sequence == 1, "first scheduled sequence delivered");

    expect(controller.submit(makeFrame(2, start + 20ms)), "second frame accepted");
    expect(controller.submit(makeFrame(3, start + 250ms)), "third frame accepted");
    expect(!controller.tryGetNext(output, start + 99ms),
           "next fixed interval is not early");
    expect(controller.tryGetNext(output, start + 350ms),
           "late poll delivers one frame and skips missed schedule slots");
    expect(output.sequence == 3, "latest frame is selected at scheduled poll");
    expect(!controller.tryGetNext(output, start + 351ms),
           "missed slots do not cause a burst of duplicate deliveries");

    expect(controller.submit(makeFrame(4, start + 360ms)),
           "a fresh frame is accepted for the next schedule slot");
    expect(!controller.tryGetNext(output, start + 399ms),
           "next fixed interval is not delivered before its boundary");
    expect(controller.tryGetNext(output, start + 400ms),
           "next fixed schedule boundary is honored");
    expect(output.sequence == 4,
           "fresh frame is delivered at the next fixed schedule boundary");
}

void testZeroTargetFpsDisablesRateLimit()
{
    const auto start = TimePoint{} + 40s;
    adaptor::TemporalController controller(
        makeProfile(adaptor::FrameSelectionPolicy::Latest, 0.0));

    expect(controller.submit(makeFrame(1, start)), "first frame accepted");
    expect(controller.submit(makeFrame(2, start + 1ms)), "second frame accepted");
    adaptor::NormalizedFrame output;
    expect(controller.tryGetNext(output, start + 1ms),
           "zero target FPS allows immediate delivery");
    expect(output.sequence == 2, "latest pending frame is delivered");
}

void testFixedIntervalZeroTargetFpsDisablesSchedule()
{
    const auto start = TimePoint{} + 42s;
    adaptor::TemporalController controller(
        makeProfile(adaptor::FrameSelectionPolicy::FixedInterval, 0.0));

    expect(controller.submit(makeFrame(1, start)), "first fixed-interval frame accepted");
    expect(controller.submit(makeFrame(2, start + 1ms)), "second fixed-interval frame accepted");

    adaptor::NormalizedFrame output;
    expect(controller.tryGetNext(output, start + 1ms),
           "zero target FPS disables fixed-interval waiting");
    expect(output.sequence == 2, "latest pending frame is delivered without a schedule delay");
}
void testFutureDatedFrameIsNotDeliveredEarly()
{
    const auto start = TimePoint{} + 45s;
    adaptor::TemporalController controller(
        makeProfile(adaptor::FrameSelectionPolicy::Latest, 0.0));

    expect(controller.submit(makeFrame(1, start + 10ms)), "future-dated frame is accepted");
    adaptor::NormalizedFrame output;
    expect(!controller.tryGetNext(output, start),
           "frame is not delivered before its capture timestamp");
    expect(controller.tryGetNext(output, start + 10ms),
           "frame becomes eligible at its capture timestamp");
    expect(output.sequence == 1, "correct future-dated frame is delivered");
}

void testInvalidAndOutOfOrderFramesAreRejected()
{
    const auto start = TimePoint{} + 50s;
    adaptor::TemporalController controller(
        makeProfile(adaptor::FrameSelectionPolicy::Latest, 0.0));

    adaptor::NormalizedFrame invalid;
    expect(!controller.submit(std::move(invalid)), "invalid frame is rejected");
    expect(controller.submit(makeFrame(2, start)), "valid frame is accepted");
    expect(!controller.submit(makeFrame(1, start + 1ms)),
           "non-increasing sequence is rejected");
    expect(!controller.submit(makeFrame(3, start - 1ms)),
           "decreasing capture timestamp is rejected");

    const auto stats = controller.stats();
    expect(stats.droppedInvalid == 1, "invalid frame is counted");
    expect(stats.droppedOutOfOrder == 2, "out-of-order frames are counted");
}

void testSourceChangeStartsNewStream()
{
    const auto start = TimePoint{} + 60s;
    adaptor::TemporalController controller(
        makeProfile(adaptor::FrameSelectionPolicy::Latest, 30.0));

    expect(controller.submit(makeFrame(10, start, "SourceA")), "source A accepted");
    adaptor::NormalizedFrame output;
    expect(controller.tryGetNext(output, start), "source A delivered");

    expect(controller.submit(makeFrame(1, start + 1ms, "SourceB")),
           "new source can restart its sequence");
    expect(controller.tryGetNext(output, start + 1ms),
           "new source frame is immediately eligible");
    expect(output.sourceName == "SourceB" && output.sequence == 1,
           "new stream identity and sequence are preserved");
}

void testResetClearsPendingButRetainsCounters()
{
    const auto start = TimePoint{} + 70s;
    adaptor::TemporalController controller(
        makeProfile(adaptor::FrameSelectionPolicy::Latest, 0.0));

    expect(controller.submit(makeFrame(1, start)), "frame accepted before reset");
    controller.reset();

    adaptor::NormalizedFrame output;
    expect(!controller.tryGetNext(output), "reset clears pending frame");
    expect(!controller.stats().streamActive, "reset clears active stream state");
    expect(controller.stats().accepted == 1, "reset retains cumulative counters");
}


void testSourceBelowRequestedRateDoesNotSynthesizeFrames(
    adaptor::FrameSelectionPolicy policy,
    const std::string& policyName)
{
    const auto start = TimePoint{} + 80s;
    adaptor::TemporalController controller(makeProfile(policy, 10.0));
    adaptor::NormalizedFrame output;

    // A 5 FPS source supplies one frame every 200 ms while the requested
    // delivery cap is 10 FPS. Every policy must preserve source cadence.
    for (std::uint64_t sequence = 1; sequence <= 5; ++sequence)
    {
        const auto capturedAt = start +
            std::chrono::milliseconds(static_cast<long long>(sequence - 1) * 200);
        expect(controller.submit(makeFrame(sequence, capturedAt)),
               policyName + ": below-cap source frame is accepted");
        expect(controller.tryGetNext(output, capturedAt),
               policyName + ": available source frame is delivered without waiting for a synthetic frame");
        expect(output.sequence == sequence,
               policyName + ": source sequence is preserved");
    }

    const auto stats = controller.stats();
    expect(stats.delivered == 5,
           policyName + ": delivery count matches the five source frames");
    expect(std::abs(stats.measuredInputFps - 5.0) < 0.001,
           policyName + ": measured input FPS remains 5");
    expect(std::abs(stats.actualOutputFps - 5.0) < 0.001,
           policyName + ": actual output FPS remains 5 despite a 10 FPS cap");
    expect(stats.targetFps == 10.0,
           policyName + ": requested delivery cap remains separately observable");
}

void testAllRatePoliciesRespectBelowCapSourceRate()
{
    testSourceBelowRequestedRateDoesNotSynthesizeFrames(
        adaptor::FrameSelectionPolicy::Drop, "Drop");
    testSourceBelowRequestedRateDoesNotSynthesizeFrames(
        adaptor::FrameSelectionPolicy::Latest, "Latest");
    testSourceBelowRequestedRateDoesNotSynthesizeFrames(
        adaptor::FrameSelectionPolicy::FixedInterval, "FixedInterval");
}

} // namespace

int main()
{
    testDropRejectsFramesAboveTargetRate();
    testLatestReplacesPendingAndLimitsDeliveryRate();
    testFixedIntervalUsesScheduleAndSkipsMissedSlots();
    testZeroTargetFpsDisablesRateLimit();
    testFixedIntervalZeroTargetFpsDisablesSchedule();
    testFutureDatedFrameIsNotDeliveredEarly();
    testInvalidAndOutOfOrderFramesAreRejected();
    testSourceChangeStartsNewStream();
    testAllRatePoliciesRespectBelowCapSourceRate();
    testResetClearsPendingButRetainsCounters();

    std::cout << "All TemporalController tests passed.\n";
    return EXIT_SUCCESS;
}

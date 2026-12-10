#include "RodOfMoses/Contracts/S01ToS02/AcquiredFrameV1.h"

#include <cstdlib>
#include <iostream>
#include <string>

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

FrameAcquiredV1 makeFrame(
    std::uint64_t sequence = 1,
    std::uint64_t generation = 1,
    std::string sessionId = "opaque-session-a")
{
    FrameAcquiredV1 frame;
    frame.sessionId = std::move(sessionId);
    frame.generation = generation;
    frame.sequence = sequence;
    frame.image = cv::Mat(3, 5, CV_8UC3, cv::Scalar(10, 20, 30)).clone();
    frame.capturedAt = std::chrono::steady_clock::now();
    return frame;
}

void testValidLifecycleAndSequenceGaps()
{
    AcquiredFrameStreamValidatorV1 validator;
    require(validator.accept(SessionStartedV1{1, "opaque-session-a", 1}).accepted(),
        "valid session start should be accepted");
    require(validator.accept(makeFrame(1)).accepted(),
        "first frame should be accepted");
    require(validator.accept(makeFrame(4)).accepted(),
        "sequence gaps should be accepted without renumbering");
    require(validator.lastSequence() == 4,
        "validator should preserve the received sequence");
    require(validator.accept(SessionEndedV1{1, "opaque-session-a", 1,
        SessionEndReasonV1::UserStopped, {}}).accepted(),
        "matching session end should be accepted");
    require(!validator.hasActiveSession(), "session should be inactive after end");
}

void testSourceMetadataAndDisplayFrameNumber()
{
    AcquiredFrameStreamValidatorV1 validator;
    SessionStartedV1 start{1, "recorded-session", 1};
    start.source.sourceName = "Recorded";
    start.source.displayName = "sample.mp4";
    start.source.sourceId = "media/sample.mp4";
    start.source.sourceKind = SourceKindV1::RecordedFile;
    start.source.connectionKind = ConnectionKindV1::File;
    start.source.backendId = "OpenCV.VideoCapture";
    start.source.available = true;
    start.source.identityStable = true;
    start.source.nominalFps = 29.97;

    require(validator.accept(start).accepted(),
        "valid source metadata should be accepted");

    auto frame = makeFrame(1, 1, "recorded-session");
    frame.displayFrameNumber = 120;
    require(validator.accept(frame).accepted(),
        "frame with source-position number should be accepted");

    auto copied = frame;
    require(copied.displayFrameNumber == 120,
        "display frame number must survive contract value copies");
}

void testRejectInvalidSourceMetadata()
{
    AcquiredFrameStreamValidatorV1 validator;
    SessionStartedV1 start{1, "session", 1};
    start.source.sourceName.clear();
    require(validator.accept(start).code == ContractValidationCode::InvalidSourceMetadata,
        "empty source name should be rejected");

    AcquiredFrameStreamValidatorV1 fpsValidator;
    SessionStartedV1 invalidFps{1, "session", 1};
    invalidFps.source.nominalFps = -1.0;
    require(fpsValidator.accept(invalidFps).code == ContractValidationCode::InvalidSourceMetadata,
        "negative nominal FPS should be rejected");
}

void testRejectUnsupportedVersion()
{
    AcquiredFrameStreamValidatorV1 validator;
    auto start = SessionStartedV1{2, "session", 1};
    require(validator.accept(start).code == ContractValidationCode::UnsupportedVersion,
        "unknown contract version should be rejected");
}

void testRejectInvalidStartAndNestedStart()
{
    AcquiredFrameStreamValidatorV1 validator;
    require(validator.accept(SessionStartedV1{1, "", 1}).code ==
        ContractValidationCode::InvalidSessionId, "empty session ID should be rejected");
    require(validator.accept(SessionStartedV1{1, "session", 0}).code ==
        ContractValidationCode::InvalidGeneration, "zero generation should be rejected");
    require(validator.accept(SessionStartedV1{1, "session", 1}).accepted(),
        "valid session should start");
    require(validator.accept(SessionStartedV1{1, "other", 2}).code ==
        ContractValidationCode::SessionAlreadyActive, "nested session should be rejected");
}

void testRejectInvalidImages()
{
    AcquiredFrameStreamValidatorV1 validator;
    require(validator.accept(SessionStartedV1{1, "session", 1}).accepted(),
        "session should start");
    auto empty = makeFrame();
    empty.sessionId = "session";
    empty.image = cv::Mat{};
    require(empty.image.empty(),
        "empty-image test fixture must contain an actually empty matrix");
    require(validator.accept(empty).code == ContractValidationCode::InvalidImage,
        "empty image should be rejected");

    auto wrongType = makeFrame();
    wrongType.sessionId = "session";
    wrongType.image = cv::Mat(3, 5, CV_8UC1, cv::Scalar(1));
    require(validator.accept(wrongType).code == ContractValidationCode::InvalidImage,
        "non-BGR8 image should be rejected");
}

void testRejectSequenceAndStaleFrames()
{
    AcquiredFrameStreamValidatorV1 validator;
    require(validator.accept(SessionStartedV1{1, "session", 3}).accepted(),
        "session should start");
    require(validator.accept(makeFrame(2, 3, "session")).accepted(), "sequence 2 should be accepted");
    require(validator.accept(makeFrame(2, 3, "session")).code == ContractValidationCode::InvalidSequence,
        "duplicate sequence should be rejected");
    auto stale = makeFrame(3, 3, "session");
    stale.generation = 2;
    require(validator.accept(stale).code == ContractValidationCode::StaleGeneration,
        "stale generation should be rejected");
    auto wrongSession = makeFrame(3, 3, "different-session");
    wrongSession.sessionId = "different-session";
    require(validator.accept(wrongSession).code == ContractValidationCode::SessionMismatch,
        "different session should be rejected");
}

void testRejectPostEndAndOldGeneration()
{
    AcquiredFrameStreamValidatorV1 validator;
    require(validator.accept(SessionStartedV1{1, "session-a", 7}).accepted(),
        "first session should start");
    require(validator.accept(SessionEndedV1{1, "session-a", 7,
        SessionEndReasonV1::EndOfStream, {}}).accepted(),
        "first session should end");
    require(validator.accept(makeFrame()).code == ContractValidationCode::NoActiveSession,
        "late frame after end should be rejected");
    require(validator.accept(SessionStartedV1{1, "session-b", 7}).code ==
        ContractValidationCode::StaleGeneration,
        "reused generation should be rejected");
    require(validator.accept(SessionStartedV1{1, "session-b", 8}).accepted(),
        "newer generation should be accepted");
}

void testDeepCopyOwnsPixels()
{
    auto original = makeFrame();
    auto copy = original;
    original.image.setTo(cv::Scalar(0, 0, 0));
    require(copy.image.at<cv::Vec3b>(0, 0) == cv::Vec3b(10, 20, 30),
        "copy must own independent pixel storage");

    FrameAcquiredV1 assigned;
    assigned = copy;
    copy.image.setTo(cv::Scalar(1, 1, 1));
    require(assigned.image.at<cv::Vec3b>(0, 0) == cv::Vec3b(10, 20, 30),
        "copy assignment must own independent pixel storage");
}

void testMediaTimestampIsSeparate()
{
    auto frame = makeFrame();
    frame.mediaTimestamp = MediaTimestampV1{123456, MediaClockDomainV1::SourcePresentationTime};
    require(frame.capturedAt.time_since_epoch().count() != 123456,
        "steady capture clock and media timestamp must remain separate fields");
    require(frame.mediaTimestamp->clockDomain ==
        MediaClockDomainV1::SourcePresentationTime,
        "media timestamp must retain its clock-domain tag");
}

} // namespace

int main()
{
    testValidLifecycleAndSequenceGaps();
    testSourceMetadataAndDisplayFrameNumber();
    testRejectInvalidSourceMetadata();
    testRejectUnsupportedVersion();
    testRejectInvalidStartAndNestedStart();
    testRejectInvalidImages();
    testRejectSequenceAndStaleFrames();
    testRejectPostEndAndOldGeneration();
    testDeepCopyOwnsPixels();
    testMediaTimestampIsSeparate();
    std::cout << "All S01-to-S02 acquired-frame contract tests passed.\n";
    return EXIT_SUCCESS;
}

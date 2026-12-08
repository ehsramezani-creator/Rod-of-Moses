#include "RecordedFrameSource.h"

#include <iostream>
#include <chrono>
#include <filesystem>
#include <opencv2/videoio.hpp>
#include <string>

namespace
{

int failures = 0;

void check(bool condition, const std::string& description)
{
    if (condition)
    {
        std::cout << "[PASS] " << description << '\n';
    }
    else
    {
        std::cerr << "[FAIL] " << description << '\n';
        ++failures;
    }
}

void testSourceNameAndPath()
{
    recorded::RecordedFrameSource source("sample.mp4");

    check(source.name() == "Recorded",
          "Source name is Recorded");

    check(source.filePath() == "sample.mp4",
          "File path is preserved");

    check(!source.isOpened(),
          "Source starts closed");
}

void testDescriptorIdentifiesRecordedFileSource()
{
    recorded::RecordedFrameSource source("videos/sample.mp4");
    const auto descriptor = source.descriptor();

    check(descriptor.sourceKind == framecore::SourceKind::RecordedFile,
          "Descriptor identifies a recorded-file source");
    check(descriptor.connectionKind == framecore::ConnectionKind::File,
          "Descriptor identifies file-based connection");
    check(descriptor.sourceId == "videos/sample.mp4",
          "Descriptor preserves the selected file path");
    check(descriptor.backendId == "OpenCV.VideoCapture",
          "Descriptor identifies the capture backend");
    check(!descriptor.identityStable,
          "File path is not reported as a stable physical identity");
}

void testEmptyPath()
{
    recorded::RecordedFrameSource source("");

    check(!source.open(),
          "Opening an empty path fails");

    check(!source.isOpened(),
          "Source remains closed after empty-path failure");
}

void testInvalidPath()
{
    recorded::RecordedFrameSource source(
        "__recorded_test_file_that_does_not_exist__.mp4");

    check(!source.open(),
          "Opening a nonexistent video fails");

    check(!source.isOpened(),
          "Source remains closed after invalid-path failure");
}

void testCloseWhileClosed()
{
    recorded::RecordedFrameSource source("sample.mp4");

    source.close();

    check(!source.isOpened(),
          "Closing an already closed source is safe");
}


void testOpenReadCloseAndReopenSameFile()
{
    const auto uniqueSuffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto videoPath = std::filesystem::temp_directory_path() /
        ("RodOfMoses_RecordedLifecycle_" + uniqueSuffix + ".avi");

    {
        cv::VideoWriter writer(
            videoPath.string(),
            cv::CAP_OPENCV_MJPEG,
            cv::VideoWriter::fourcc('M', 'J', 'P', 'G'),
            10.0,
            cv::Size(64, 48));

        check(writer.isOpened(),
              "Temporary lifecycle video can be created");
        if (!writer.isOpened())
            return;

        for (int index = 0; index < 8; ++index)
        {
            cv::Mat image(48, 64, CV_8UC3,
                          cv::Scalar(index * 40, 80, 120));
            writer.write(image);
        }
        writer.release();
    }

    recorded::RecordedFrameSource source(videoPath.string());
    framecore::RawFrame frame;

    check(source.open(), "Valid recorded file opens");
    check(source.isOpened(), "Source reports opened after first open");
    const auto openedDescriptor = source.descriptor();
    check(openedDescriptor.nominalFps > 9.9 && openedDescriptor.nominalFps < 10.1,
          "Descriptor exposes the recorded file nominal FPS after open");
    check(source.read(frame) && !frame.image.empty(),
          "A frame can be read after first open");
    const auto firstMediaTime = frame.mediaTimestamp;
    const auto firstMediaTimeValue = firstMediaTime.value_or(framecore::MediaTimestamp{});
    const auto firstArrivalTime = frame.capturedAt;
    check(firstMediaTime.has_value() && firstMediaTime->isValid() &&
          firstMediaTime->clockDomain == framecore::MediaTimestampClockDomain::MediaTimeline &&
          firstMediaTimeValue.value == std::chrono::nanoseconds::zero(),
          "First decoded frame carries a valid zero-based media timeline timestamp");
    check(source.currentFrameNumber() == 0,
          "Decoded frame position starts at zero-based frame 0");
    check(source.read(frame) && !frame.image.empty(),
          "A second frame can be read");
    check(frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->value > firstMediaTimeValue.value,
          "Media timestamp advances independently for the next recorded frame");
    check(frame.capturedAt >= firstArrivalTime,
          "Monotonic decode-arrival timestamp does not reverse with media time");
    check(source.currentFrameNumber() == 1,
          "Decoded frame position advances with the video");
    check(source.seekMilliseconds(0.0),
          "Seeking to the beginning succeeds");
    check(source.read(frame) && !frame.image.empty(),
          "A frame can be decoded again after seeking");
    check(frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->value == firstMediaTimeValue.value,
          "Seeking backward restores the earlier media timestamp");
    check(frame.capturedAt >= firstArrivalTime,
          "Seeking backward does not reverse the monotonic arrival clock");
    check(source.currentFrameNumber() == 0,
          "Decoded frame position returns to frame 0 after replay");

    cv::VideoCapture backendProbe(videoPath.string());
    std::string backendName = "unavailable";
    if (backendProbe.isOpened())
    {
        try
        {
            backendName = backendProbe.getBackendName();
        }
        catch (...)
        {
            backendName = "unknown";
        }
    }

    std::cout << "[DIAG] Recorded backend=" << backendName
              << ", fps=" << source.fps()
              << ", duration_ms=" << source.durationSeconds() * 1000.0
              << ", frame_count=" << source.frameCount()
              << ", position_before_range_ms=" << source.positionMilliseconds()
              << ", frame_before_range=" << source.currentFrameNumber()
              << '\\n';

    check(source.setRangeMilliseconds(100.0, 500.0),
          "A half-open media range can be selected");

    std::cout << "[DIAG] Range=[100,500), position_after_seek_ms="
              << source.positionMilliseconds()
              << ", frame_after_seek=" << source.currentFrameNumber()
              << '\\n';

    int rangedFrames = 0;
    std::chrono::nanoseconds previousRangeTimestamp{};
    bool rangeTimestampsValid = true;
    while (source.read(frame))
    {
        const double timestampMilliseconds = frame.mediaTimestamp
            ? std::chrono::duration<double, std::milli>(
                  frame.mediaTimestamp->value).count()
            : -1.0;
        std::cout << "[DIAG] Range frame " << rangedFrames
                  << ": timestamp_ms=" << timestampMilliseconds
                  << ", source_position_ms=" << source.positionMilliseconds()
                  << ", frame_number=" << source.currentFrameNumber()
                  << ", image=" << frame.image.cols << 'x' << frame.image.rows
                  << '\\n';

        if (!frame.mediaTimestamp ||
            frame.mediaTimestamp->value < std::chrono::milliseconds(100) ||
            frame.mediaTimestamp->value >= std::chrono::milliseconds(500) ||
            (rangedFrames > 0 &&
             frame.mediaTimestamp->value <= previousRangeTimestamp))
        {
            rangeTimestampsValid = false;
        }
        if (frame.mediaTimestamp)
            previousRangeTimestamp = frame.mediaTimestamp->value;
        ++rangedFrames;
    }

    std::cout << "[DIAG] Range result: frames=" << rangedFrames
              << ", timestamps_valid=" << rangeTimestampsValid
              << ", final_position_ms=" << source.positionMilliseconds()
              << ", final_frame=" << source.currentFrameNumber()
              << '\\n';

    check(rangedFrames >= 2 && rangeTimestampsValid,
          "Selected range emits increasing backend-reported timestamps inside its half-open bounds");
    check(!frame.mediaTimestamp.has_value(),
          "Range end and failed reads clear stale media timestamps");

    const double fullDurationMilliseconds = source.durationSeconds() * 1000.0;
    check(source.setRangeMilliseconds(0.0, fullDurationMilliseconds),
          "Full media range can be selected before EOF replay regression");
    while (source.read(frame))
    {
    }
    check(source.setRangeMilliseconds(0.0, fullDurationMilliseconds),
          "Full media range can be reapplied after EOF");
    check(source.read(frame) && !frame.image.empty(),
          "A frame can be decoded after reapplying the full range at EOF");
    check(frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->value == firstMediaTimeValue.value,
          "Seeking to the beginning after EOF restores the media timeline origin");
    check(source.currentFrameNumber() == 0,
          "EOF replay restarts at zero-based frame 0");

    for (int index = 1; index < 8; ++index)
    {
        check(source.read(frame),
              "Remaining fixture frame can be consumed before nonzero EOF seek");
    }
    check(!source.read(frame),
          "Fixture reaches EOF before nonzero range seek");
    check(source.setRangeMilliseconds(100.0, 300.0),
          "Nonzero range can be selected after EOF");
    check(source.read(frame) && !frame.image.empty(),
          "First frame in nonzero range can be decoded after EOF");
    check(frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->value >= std::chrono::milliseconds(100),
          "Nonzero EOF seek returns a frame at or after the requested range start");
    check(source.currentFrameNumber() == 1,
          "Nonzero EOF seek returns the expected zero-based source frame");

    source.close();
    check(!source.isOpened(), "Source closes after first playback");

    check(source.open(), "Same recorded file reopens after close");
    check(source.isOpened(), "Source reports opened after reopening");
    check(source.read(frame) && !frame.image.empty(),
          "A frame can be read after reopening");
    check(frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->value == firstMediaTimeValue.value,
          "Reopening and replaying preserves the media timeline origin");

    source.close();
    std::error_code removeError;
    std::filesystem::remove(videoPath, removeError);
    check(!removeError, "Temporary lifecycle video is removed");
}

} // namespace

int main()
{
    testSourceNameAndPath();
    testDescriptorIdentifiesRecordedFileSource();
    testEmptyPath();
    testInvalidPath();
    testCloseWhileClosed();
    testOpenReadCloseAndReopenSameFile();

    if (failures != 0)
    {
        std::cerr << "\n" << failures
                  << " test(s) failed.\n";
        return 1;
    }

    std::cout << "\nAll RecordedFrameSource tests passed.\n";
    return 0;
}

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

        for (int index = 0; index < 3; ++index)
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

    check(source.setRangeMilliseconds(100.0, 300.0),
          "A half-open media range can be selected");

    // Diagnostic probe: report the selected OpenCV backend's raw seek/read
    // position behavior independently of RecordedFrameSource's range logic.
    {
        cv::VideoCapture probe(videoPath.string());
        if (probe.isOpened())
        {
            std::cout << "[DIAG] Range probe backend: "
                      << probe.getBackendName() << '\\n';
            const bool seekAccepted = probe.set(cv::CAP_PROP_POS_MSEC, 100.0);
            std::cout << "[DIAG] Seek 100ms accepted=" << seekAccepted
                      << ", posMsecBeforeRead="
                      << probe.get(cv::CAP_PROP_POS_MSEC)
                      << ", posFramesBeforeRead="
                      << probe.get(cv::CAP_PROP_POS_FRAMES) << '\\n';
            for (int index = 0; index < 2; ++index)
            {
                cv::Mat probeImage;
                const bool decoded = probe.read(probeImage);
                std::cout << "[DIAG] Range probe read " << index
                          << " decoded=" << decoded
                          << ", posMsecAfterRead="
                          << probe.get(cv::CAP_PROP_POS_MSEC)
                          << ", posFramesAfterRead="
                          << probe.get(cv::CAP_PROP_POS_FRAMES) << '\\n';
            }
        }
        else
        {
            std::cout << "[DIAG] Range probe could not open the fixture\\n";
        }
    }
    check(source.read(frame) && frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->value >= std::chrono::milliseconds(99) &&
          frame.mediaTimestamp->value <= std::chrono::milliseconds(101),
          "Selected range starts with its media-time position");
    check(source.read(frame) && frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->value >= std::chrono::milliseconds(199) &&
          frame.mediaTimestamp->value <= std::chrono::milliseconds(201),
          "Selected range preserves the next frame's media-time position");
    check(!source.read(frame) && !frame.mediaTimestamp.has_value(),
          "Range end is exclusive and failed reads clear stale media timestamps");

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

#include "RecordedFrameSource.h"

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>

namespace
{

int failures = 0;

void check(bool condition, const std::string& description)
{
    if (condition)
    {
        std::cout << "[PASS] " << description << '\n';
        return;
    }

    std::cerr << "[FAIL] " << description << '\n';
    ++failures;
}

bool createFixture(const std::filesystem::path& path)
{
    cv::VideoWriter writer(
        path.string(),
        cv::CAP_OPENCV_MJPEG,
        cv::VideoWriter::fourcc('M', 'J', 'P', 'G'),
        10.0,
        cv::Size(64, 48));

    if (!writer.isOpened())
        return false;

    for (int index = 0; index < 8; ++index)
    {
        const cv::Scalar color(index * 25, 80, 120);
        const cv::Mat image(48, 64, CV_8UC3, color);
        writer.write(image);
    }

    writer.release();
    return true;
}

std::filesystem::path uniqueFixturePath()
{
    const auto suffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());

    return std::filesystem::temp_directory_path() /
        ("RodOfMoses_ARecorded_" + suffix + ".avi");
}

void testConstructionAndDescriptor()
{
    recorded::RecordedFrameSource source("media/sample.avi");

    check(source.name() == "Recorded",
          "The source reports its stable provider name");
    check(source.filePath() == "media/sample.avi",
          "The selected file path is retained");
    check(!source.isOpened(),
          "A newly constructed source is closed");

    const auto descriptor = source.descriptor();
    check(descriptor.sourceKind == framecore::SourceKind::RecordedFile,
          "The descriptor identifies a recorded-file source");
    check(descriptor.connectionKind == framecore::ConnectionKind::File,
          "The descriptor identifies file-based connection");
    check(descriptor.displayName == "sample.avi",
          "The descriptor exposes the file name as its display name");
    check(descriptor.backendId == "OpenCV.VideoCapture",
          "The descriptor identifies the OpenCV backend");
    check(!descriptor.identityStable,
          "A file path is not represented as a stable physical identity");

    const auto lifecycle = source.lifecycleContract();
    check(!lifecycle.supportsBoundedLifecycle(),
          "The source is not admitted as bounded without operation evidence");
}

void testInvalidPaths()
{
    recorded::RecordedFrameSource emptySource("");
    check(!emptySource.open(), "An empty file path is rejected");
    check(!emptySource.isOpened(), "The empty-path source remains closed");

    recorded::RecordedFrameSource missingSource(
        "__a_recorded_test_file_that_does_not_exist__.avi");
    check(!missingSource.open(), "A nonexistent media file is rejected");
    check(!missingSource.isOpened(), "The missing-file source remains closed");

    missingSource.close();
    check(!missingSource.isOpened(), "Closing an already closed source is safe");
}

void testMediaLifecycleAndRange(const std::filesystem::path& videoPath)
{
    recorded::RecordedFrameSource source(videoPath.string());
    framecore::RawFrame frame;

    check(source.open(), "A valid media fixture opens");
    check(source.isOpened(), "The source reports its open state");
    check(source.width() == 64 && source.height() == 48,
          "Video dimensions are exposed safely");
    check(source.fps() > 9.9 && source.fps() < 10.1,
          "Nominal frame rate is exposed");
    check(source.frameCount() == 8U,
          "Frame count is exposed");
    check(source.durationSeconds() > 0.79 &&
          source.durationSeconds() < 0.81,
          "Duration is derived from frame count and nominal frame rate");

    const auto descriptor = source.descriptor();
    check(descriptor.available && descriptor.nominalFps > 9.9,
          "An open source reports availability and nominal FPS");

    check(source.read(frame) && !frame.image.empty(),
          "The first frame is decoded");
    check(frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->isValid() &&
          frame.mediaTimestamp->value == std::chrono::nanoseconds::zero(),
          "The first decoded frame has a valid zero-based media timestamp");
    check(source.currentFrameNumber() == 0U,
          "The decoded frame number starts at zero");

    const cv::Mat retainedFrame = frame.image;
    const cv::Mat firstFrameCopy = frame.image.clone();
    const auto firstArrival = frame.capturedAt;

    check(source.read(frame) && !frame.image.empty(),
          "A subsequent frame is decoded");
    check(frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->value > std::chrono::nanoseconds::zero(),
          "The media timeline advances after decoding");
    check(frame.capturedAt >= firstArrival,
          "The monotonic decode-arrival timestamp does not reverse");
    check(source.currentFrameNumber() == 1U,
          "The zero-based frame number advances");
    check(!retainedFrame.empty() &&
          cv::norm(retainedFrame, firstFrameCopy, cv::NORM_INF) == 0.0,
          "A retained frame remains unchanged after a subsequent read");

    check(source.seekMilliseconds(0.0),
          "Seeking to the beginning succeeds");
    check(source.read(frame) && !frame.image.empty(),
          "A frame can be decoded after seeking");
    check(frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->value == std::chrono::nanoseconds::zero(),
          "Seeking to the beginning restores the media timeline origin");
    check(frame.capturedAt >= firstArrival,
          "Seeking backward does not reverse the monotonic arrival clock");

    check(source.setRangeMilliseconds(100.0, 500.0),
          "A half-open media interval can be selected");

    int rangeFrameCount = 0;
    std::chrono::nanoseconds previousTimestamp{};
    bool timestampsValid = true;

    for (int attempt = 0; attempt < 9; ++attempt)
    {
        if (!source.read(frame))
            break;

        if (!frame.mediaTimestamp ||
            frame.mediaTimestamp->value < std::chrono::milliseconds(100) ||
            frame.mediaTimestamp->value >= std::chrono::milliseconds(500) ||
            (rangeFrameCount > 0 &&
             frame.mediaTimestamp->value <= previousTimestamp))
        {
            timestampsValid = false;
        }

        if (frame.mediaTimestamp)
            previousTimestamp = frame.mediaTimestamp->value;

        ++rangeFrameCount;
    }

    check(rangeFrameCount >= 2 && timestampsValid,
          "Decoded frames remain within the selected half-open interval");
    check(frame.image.empty() && !frame.mediaTimestamp.has_value(),
          "A failed read clears image and stale media timestamp data");

    const double previousStart = source.rangeStartMilliseconds();
    const double previousEnd = source.rangeEndMilliseconds();
    check(!source.setRangeMilliseconds(500.0, 100.0),
          "An invalid range is rejected");
    check(source.rangeStartMilliseconds() == previousStart &&
          source.rangeEndMilliseconds() == previousEnd,
          "A rejected range does not replace the configured range");

    const double durationMilliseconds = source.durationSeconds() * 1000.0;
    check(source.setRangeMilliseconds(0.0, durationMilliseconds),
          "The full media interval can be selected after EOF");
    check(source.read(frame) && !frame.image.empty(),
          "Playback can restart after EOF");
    check(frame.mediaTimestamp.has_value() &&
          frame.mediaTimestamp->value == std::chrono::nanoseconds::zero(),
          "Replay after EOF restores the media timeline origin");

    source.close();
    check(!source.isOpened(), "The source closes cleanly");
    check(!source.read(frame), "Reading after close fails safely");

    check(source.open(), "The same media file can be reopened");
    check(source.read(frame) && !frame.image.empty(),
          "A frame can be decoded after reopening");
    source.close();
}

} // namespace

int main()
{
    testConstructionAndDescriptor();
    testInvalidPaths();

    const auto videoPath = uniqueFixturePath();
    if (!createFixture(videoPath))
    {
        check(false, "The OpenCV MJPEG test fixture can be created");
        return 1;
    }

    testMediaLifecycleAndRange(videoPath);

    std::error_code removeError;
    std::filesystem::remove(videoPath, removeError);
    check(!removeError, "The temporary media fixture is removed");

    if (failures != 0)
    {
        std::cerr << "\n" << failures << " test(s) failed.\n";
        return 1;
    }

    std::cout << "\nAll A-Recorded tests passed.\n";
    return 0;
}

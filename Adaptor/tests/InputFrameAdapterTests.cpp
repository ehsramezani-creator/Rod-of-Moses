
#include "Adaptor/InputFrameAdapter.h"

#include <opencv2/core.hpp>

#include <cstdlib>
#include <chrono>
#include <iostream>

namespace
{

void check(bool condition, const char* expression, int line)
{
    if (condition)
        return;

    std::cerr << "[FAIL] Line " << line << ": " << expression << '\\n';
    std::abort();
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

framecore::StandardFrame makeFrame(
    std::uint64_t sequence,
    std::chrono::steady_clock::time_point capturedAt)
{
    framecore::StandardFrame frame;
    frame.image = cv::Mat(240, 320, CV_8UC3, cv::Scalar(0, 0, 0));
    frame.capturedAt = capturedAt;
    frame.standardizedAt = capturedAt;
    frame.sourceName = "test-source";
    frame.sequence = sequence;
    return frame;
}

void testSubmitFrameExposesFrameAndMetadata()
{
    adaptor::InputFrameAdapter adapter;
    const auto capturedAt = std::chrono::steady_clock::now();
    auto frame = makeFrame(42, capturedAt);
    frame.displayFrameNumber = 77;

    CHECK(adapter.submitFrame(frame, QStringLiteral("WEBCam"), true));
    CHECK(adapter.hasFrame());
    CHECK(adapter.latestFrame() != nullptr);
    CHECK(adapter.latestFrame()->sequence == 42);
    CHECK(adapter.latestInfo().frameNumber == 77);
    CHECK(adapter.latestInfo().sourceName == QStringLiteral("WEBCam"));
    CHECK(adapter.latestInfo().connectionStatus == QStringLiteral("Connected"));
    CHECK(adapter.latestInfo().width == 320);
    CHECK(adapter.latestInfo().height == 240);
    CHECK(adapter.latestInfo().frameAvailable);
    CHECK(adapter.latestInfo().pixelFormat == QStringLiteral("BGR8 (CV_8UC3)"));
}

void testSourceDescriptorIsPreservedAsMetadata()
{
    adaptor::InputFrameAdapter adapter;
    const auto frame = makeFrame(11, std::chrono::steady_clock::now());

    framecore::SourceDescriptor descriptor;
    descriptor.sourceId = "camera://stable-device-42";
    descriptor.displayName = "Example Camera";
    descriptor.sourceKind = framecore::SourceKind::Camera;
    descriptor.connectionKind = framecore::ConnectionKind::USB;
    descriptor.backendId = "Media Foundation";
    descriptor.nominalFps = 59.94;
    descriptor.available = true;
    descriptor.identityStable = true;

    CHECK(adapter.submitFrame(
        frame, descriptor, QStringLiteral("WEBCam"), true));

    const auto& info = adapter.latestInfo();
    CHECK(info.sourceId == QStringLiteral("camera://stable-device-42"));
    CHECK(info.sourceKind == QStringLiteral("Camera"));
    CHECK(info.connectionKind == QStringLiteral("USB"));
    CHECK(info.backendId == QStringLiteral("Media Foundation"));
    CHECK(info.nominalFps > 59.9 && info.nominalFps < 60.0);
    CHECK(info.fps == 0.0); // nominal capability is not measured arrival rate
    CHECK(info.identityStable);
}

void testDisconnectedSourceCanRetainLastValidFrame()
{
    adaptor::InputFrameAdapter adapter;
    const auto capturedAt = std::chrono::steady_clock::now();
    const auto frame = makeFrame(7, capturedAt);

    CHECK(adapter.submitFrame(frame, QStringLiteral("Direct"), false));

    // Connection state and frame validity are independent pieces of information.
    CHECK(adapter.hasFrame());
    CHECK(adapter.latestFrame() != nullptr);
    CHECK(adapter.latestFrame()->sequence == 7);
    CHECK(adapter.latestInfo().frameAvailable);
    CHECK(adapter.latestInfo().connectionStatus == QStringLiteral("Disconnected"));
    CHECK(adapter.latestInfo().sourceName == QStringLiteral("Direct"));
}

void testSecondFrameUpdatesMeasuredFps()
{
    adaptor::InputFrameAdapter adapter;
    const auto start = std::chrono::steady_clock::now();

    CHECK(adapter.submitFrame(
        makeFrame(1, start), QStringLiteral("Direct"), true));
    CHECK(adapter.latestInfo().fps == 0.0);

    CHECK(adapter.submitFrame(
        makeFrame(2, start + std::chrono::milliseconds(40)),
        QStringLiteral("Direct"), true));

    CHECK(adapter.latestInfo().nominalFps == 0.0);
    CHECK(adapter.latestInfo().fps > 24.0);
    CHECK(adapter.latestInfo().fps < 26.0);
    CHECK(adapter.latestInfo().frameNumber == 2);
}

void testInvalidFrameIsRejected()
{
    adaptor::InputFrameAdapter adapter;
    framecore::StandardFrame invalid;

    CHECK(!adapter.submitFrame(invalid, QStringLiteral("WEBCam"), true));
    CHECK(!adapter.hasFrame());
    CHECK(adapter.latestFrame() == nullptr);
}

void testClearResetsAdapterState()
{
    adaptor::InputFrameAdapter adapter;
    CHECK(adapter.submitFrame(
        makeFrame(1, std::chrono::steady_clock::now()),
        QStringLiteral("Recorded"), true));

    adapter.clear();

    CHECK(!adapter.hasFrame());
    CHECK(adapter.latestFrame() == nullptr);
    CHECK(!adapter.latestInfo().frameAvailable);
    CHECK(adapter.latestInfo().sourceName == QStringLiteral("Unknown"));
    CHECK(adapter.latestInfo().fps == 0.0);
}

void testAdapterOwnsIndependentImageData()
{
    adaptor::InputFrameAdapter adapter;
    auto input = makeFrame(1, std::chrono::steady_clock::now());
    input.image.setTo(cv::Scalar(10, 20, 30));

    CHECK(adapter.submitFrame(input, QStringLiteral("Direct"), true));

    // Modifying the original image must not alter the adapter's copy.
    input.image.setTo(cv::Scalar(90, 80, 70));

    const cv::Vec3b pixel =
        adapter.latestFrame()->image.at<cv::Vec3b>(0, 0);

    CHECK(pixel[0] == 10);
    CHECK(pixel[1] == 20);
    CHECK(pixel[2] == 30);
}

} // namespace

int main()
{
    testSubmitFrameExposesFrameAndMetadata();
    testSourceDescriptorIsPreservedAsMetadata();
    testDisconnectedSourceCanRetainLastValidFrame();
    testSecondFrameUpdatesMeasuredFps();
    testInvalidFrameIsRejected();
    testClearResetsAdapterState();
    testAdapterOwnsIndependentImageData();

    std::cout << "All InputFrameAdapter tests passed.\n";
    return 0;
}

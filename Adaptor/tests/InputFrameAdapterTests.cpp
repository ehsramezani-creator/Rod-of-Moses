
#include "Adaptor/InputFrameAdapter.h"

#include <opencv2/core.hpp>

#include <cassert>
#include <chrono>
#include <iostream>

namespace
{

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

    assert(adapter.submitFrame(frame, QStringLiteral("WEBCam"), true));
    assert(adapter.hasFrame());
    assert(adapter.latestFrame() != nullptr);
    assert(adapter.latestFrame()->sequence == 42);
    assert(adapter.latestInfo().frameNumber == 77);
    assert(adapter.latestInfo().sourceName == QStringLiteral("WEBCam"));
    assert(adapter.latestInfo().connectionStatus == QStringLiteral("Connected"));
    assert(adapter.latestInfo().width == 320);
    assert(adapter.latestInfo().height == 240);
    assert(adapter.latestInfo().frameAvailable);
    assert(adapter.latestInfo().pixelFormat == QStringLiteral("BGR8 (CV_8UC3)"));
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

    assert(adapter.submitFrame(
        frame, descriptor, QStringLiteral("WEBCam"), true));

    const auto& info = adapter.latestInfo();
    assert(info.sourceId == QStringLiteral("camera://stable-device-42"));
    assert(info.sourceKind == QStringLiteral("Camera"));
    assert(info.connectionKind == QStringLiteral("USB"));
    assert(info.backendId == QStringLiteral("Media Foundation"));
    assert(info.nominalFps > 59.9 && info.nominalFps < 60.0);
    assert(info.fps == 0.0); // nominal capability is not measured arrival rate
    assert(info.identityStable);
}

void testDisconnectedSourceCanRetainLastValidFrame()
{
    adaptor::InputFrameAdapter adapter;
    const auto capturedAt = std::chrono::steady_clock::now();
    const auto frame = makeFrame(7, capturedAt);

    assert(adapter.submitFrame(frame, QStringLiteral("Direct"), false));

    // Connection state and frame validity are independent pieces of information.
    assert(adapter.hasFrame());
    assert(adapter.latestFrame() != nullptr);
    assert(adapter.latestFrame()->sequence == 7);
    assert(adapter.latestInfo().frameAvailable);
    assert(adapter.latestInfo().connectionStatus == QStringLiteral("Disconnected"));
    assert(adapter.latestInfo().sourceName == QStringLiteral("Direct"));
}

void testSecondFrameUpdatesMeasuredFps()
{
    adaptor::InputFrameAdapter adapter;
    const auto start = std::chrono::steady_clock::now();

    assert(adapter.submitFrame(
        makeFrame(1, start), QStringLiteral("Direct"), true));
    assert(adapter.latestInfo().fps == 0.0);

    assert(adapter.submitFrame(
        makeFrame(2, start + std::chrono::milliseconds(40)),
        QStringLiteral("Direct"), true));

    assert(adapter.latestInfo().nominalFps == 0.0);
    assert(adapter.latestInfo().fps > 24.0);
    assert(adapter.latestInfo().fps < 26.0);
    assert(adapter.latestInfo().frameNumber == 2);
}

void testInvalidFrameIsRejected()
{
    adaptor::InputFrameAdapter adapter;
    framecore::StandardFrame invalid;

    assert(!adapter.submitFrame(invalid, QStringLiteral("WEBCam"), true));
    assert(!adapter.hasFrame());
    assert(adapter.latestFrame() == nullptr);
}

void testClearResetsAdapterState()
{
    adaptor::InputFrameAdapter adapter;
    assert(adapter.submitFrame(
        makeFrame(1, std::chrono::steady_clock::now()),
        QStringLiteral("Recorded"), true));

    adapter.clear();

    assert(!adapter.hasFrame());
    assert(adapter.latestFrame() == nullptr);
    assert(!adapter.latestInfo().frameAvailable);
    assert(adapter.latestInfo().sourceName == QStringLiteral("Unknown"));
    assert(adapter.latestInfo().fps == 0.0);
}

void testAdapterOwnsIndependentImageData()
{
    adaptor::InputFrameAdapter adapter;
    auto input = makeFrame(1, std::chrono::steady_clock::now());
    input.image.setTo(cv::Scalar(10, 20, 30));

    assert(adapter.submitFrame(input, QStringLiteral("Direct"), true));

    // Modifying the original image must not alter the adapter's copy.
    input.image.setTo(cv::Scalar(90, 80, 70));

    const cv::Vec3b pixel =
        adapter.latestFrame()->image.at<cv::Vec3b>(0, 0);

    assert(pixel[0] == 10);
    assert(pixel[1] == 20);
    assert(pixel[2] == 30);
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

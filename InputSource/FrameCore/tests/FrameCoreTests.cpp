#include "FrameManager.h"
#include "FramePipeline.h"
#include "FrameSource.h"

#include <opencv2/core.hpp>

#include <chrono>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

using namespace framecore;

namespace
{

int failures = 0;

void check(bool condition, const char* expression, int line)
{
    if (condition)
        return;

    std::cerr << "[FAIL] Line " << line << ": " << expression << '\n';
    ++failures;
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

void testSourceLifecycleContractFailsClosedByDefault()
{
    class DefaultSource final : public IFrameSource
    {
    public:
        bool open() override { return true; }
        bool read(RawFrame&) override { return false; }
        bool isOpened() const override { return false; }
        void close() noexcept override {}
        std::string name() const override { return "default-source"; }
    } source;

    const auto admission = evaluateBoundedLifecycleAdmission(source);
    CHECK(!admission.admitted);
    CHECK(admission.failedOperation == SourceOperation::Open);
    CHECK(!admission.reason.empty());
}

void testDeclaredQualifiedSourcePassesBoundedAdmission()
{
    class QualifiedSource final : public IFrameSource
    {
    public:
        QualifiedSource()
        {
            const auto qualify = [](SourceOperationGuarantee& operation,
                                    const char* evidence)
            {
                operation.mode = SourceCancellationMode::AsynchronousAcknowledgement;
                operation.maxStopToReturn = std::chrono::milliseconds(15);
                operation.evidenceId = evidence;
                operation.environment = "Pinned deterministic test backend";
            };
            qualify(contract_.open, "open");
            qualify(contract_.read, "read");
            qualify(contract_.close, "close");
        }

        bool open() override { return true; }
        bool read(RawFrame&) override { return false; }
        bool isOpened() const override { return false; }
        void close() noexcept override {}
        std::string name() const override { return "qualified-source"; }
        SourceLifecycleContract lifecycleContract() const override
        {
            return contract_;
        }

    private:
        SourceLifecycleContract contract_;
    } source;

    const auto admission = evaluateBoundedLifecycleAdmission(source);
    CHECK(admission.admitted);
    CHECK(!admission.failedOperation.has_value());
}

void testSourceLifecycleContractRequiresEvidenceAndFiniteBounds()
{
    SourceLifecycleContract contract;
    const auto qualify = [](SourceOperationGuarantee& operation,
                            const char* evidence)
    {
        operation.mode = SourceCancellationMode::InterruptibleCall;
        operation.maxStopToReturn = std::chrono::milliseconds(20);
        operation.evidenceId = evidence;
        operation.environment = "Windows test backend / version pinned";
    };

    qualify(contract.open, "open-cancel-test");
    qualify(contract.read, "read-cancel-test");
    qualify(contract.close, "close-cancel-test");
    CHECK(contract.supportsBoundedLifecycle());

    contract.read.evidenceId.clear();
    CHECK(!contract.supportsBoundedLifecycle());
    CHECK(contract.firstUnqualifiedOperation() == SourceOperation::Read);

    contract.read.evidenceId = "read-cancel-test";
    contract.close.maxStopToReturn = std::chrono::nanoseconds::zero();
    CHECK(!contract.supportsBoundedLifecycle());
    CHECK(contract.firstUnqualifiedOperation() == SourceOperation::Close);

    contract.close.maxStopToReturn = std::chrono::milliseconds(20);
    contract.seek.required = true;
    CHECK(!contract.supportsBoundedLifecycle());
    CHECK(contract.firstUnqualifiedOperation() == SourceOperation::Seek);
}

void testBgrFramePreservesNativeSize()
{
    FrameManager manager;

    RawFrame input;
    input.image = cv::Mat(100, 200, CV_8UC3, cv::Scalar(10, 20, 30));
    input.mediaTimestamp = MediaTimestamp{std::chrono::milliseconds(125),
        MediaTimestampClockDomain::MediaTimeline};

    const auto output = manager.process(input, "test", 7);

    CHECK(output.isValid());
    CHECK(output.image.cols == 200);
    CHECK(output.image.rows == 100);
    CHECK(output.image.type() == CV_8UC3);
    CHECK(output.sequence == 7);
    CHECK(output.displayFrameNumber == 7);
    CHECK(output.sourceName == "test");
    CHECK(output.mediaTimestamp.has_value());
    CHECK(output.mediaTimestamp->isValid());
    CHECK(output.mediaTimestamp->value == std::chrono::milliseconds(125));

    StandardFrame copied = output;
    CHECK(copied.displayFrameNumber == 7);
    CHECK(copied.mediaTimestamp == output.mediaTimestamp);
}

void testWebcamPerspectiveCalibrationAndRectifiedGeometry()
{
    WebcamPerspectiveCalibrationV1 calibration;
    calibration.sourceWidth = 640;
    calibration.sourceHeight = 480;
    calibration.revision = 2;
    calibration.corners = {100.0, 50.0, 540.0, 60.0,
                           520.0, 420.0, 120.0, 410.0};
    CHECK(calibration.isValid());

    auto crossed = calibration;
    crossed.corners = {100.0, 50.0, 520.0, 420.0,
                       540.0, 60.0, 120.0, 410.0};
    CHECK(!crossed.isValid());

    SourceGeometryV1 geometry;
    geometry.revision = 8;
    geometry.sourceWidth = 640;
    geometry.sourceHeight = 480;
    geometry.space = SourceGeometrySpace::RectifiedFramePixels;
    geometry.rectifiedToSourceAvailable = true;
    geometry.calibrationRevision = calibration.revision;
    geometry.rectifiedToSource = {1.0, 0.0, 0.0,
                                   0.0, 1.0, 0.0,
                                   0.0, 0.0, 1.0};
    CHECK(geometry.isValidFor(640, 480));

    auto missingRevision = geometry;
    missingRevision.calibrationRevision = 0;
    CHECK(!missingRevision.isValid());

    auto invalidHomography = geometry;
    invalidHomography.rectifiedToSource[0] =
        std::numeric_limits<double>::quiet_NaN();
    CHECK(!invalidHomography.isValid());
}

void testSourceGeometrySurvivesStandardizationAndCopy()
{
    FrameManager manager;
    RawFrame input;
    input.image = cv::Mat(48, 64, CV_8UC3, cv::Scalar(1, 2, 3));
    SourceGeometryV1 geometry;
    geometry.revision = 7;
    geometry.sourceWidth = 64;
    geometry.sourceHeight = 48;
    geometry.space = SourceGeometrySpace::CameraSensorPixels;
    geometry.sourceToDesktopAvailable = true;
    geometry.sourceToDesktop = {1.0, 0.0, -1920.0, 0.0, 1.0, 120.0};
    CHECK(geometry.isValidFor(64, 48));
    auto invalidGeometry = geometry;
    invalidGeometry.sourceToDesktop[0] = std::numeric_limits<double>::quiet_NaN();
    CHECK(!invalidGeometry.isValid());
    geometry.sourceToDesktopAvailable = false;
    geometry.sourceToDesktop = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    input.geometry = geometry;

    const auto frame = manager.process(input, "geometry-source", 4);
    CHECK(frame.geometry.has_value());
    CHECK(frame.geometry->revision == 7);
    CHECK(frame.geometry->isValidFor(64, 48));

    StandardFrame copied = frame;
    CHECK(copied.geometry == frame.geometry);

    input.geometry->sourceWidth = 32;
    bool rejected = false;
    try
    {
        (void)manager.process(input, "geometry-source", 5);
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    CHECK(rejected);
}

void testMissingMediaTimestampRemainsUnavailable()
{
    MediaTimestamp unknownTimestamp;
    CHECK(!unknownTimestamp.isValid());

    FrameManager manager;
    RawFrame input;
    input.image = cv::Mat(8, 8, CV_8UC3, cv::Scalar(0, 0, 0));

    const auto output = manager.process(input, "live-source", 1);
    CHECK(!output.mediaTimestamp.has_value());
}

void testFrameManagerOwnsIndependentImageData()
{
    FrameManager manager;

    RawFrame input;
    input.image = cv::Mat(60, 80, CV_8UC3, cv::Scalar(10, 20, 30));

    const auto output = manager.process(input, "ownership-test", 1);

    input.image.setTo(cv::Scalar(90, 80, 70));

    const cv::Vec3b pixel = output.image.at<cv::Vec3b>(0, 0);
    CHECK(pixel[0] == 10);
    CHECK(pixel[1] == 20);
    CHECK(pixel[2] == 30);
}

void testGrayFrameConvertsToBgr()
{
    FrameManager manager;

    RawFrame input;
    input.image = cv::Mat(60, 80, CV_8UC1, cv::Scalar(127));

    const auto output = manager.process(input, "gray-test", 1);

    CHECK(output.image.type() == CV_8UC3);
    CHECK(output.image.cols == 80);
    CHECK(output.image.rows == 60);
    const cv::Vec3b pixel = output.image.at<cv::Vec3b>(30, 40);
    CHECK(pixel[0] == 127 && pixel[1] == 127 && pixel[2] == 127);
}

void testPipelineDropsOldestFrameWhenFull()
{
    FramePipeline pipeline(2);

    for (std::uint64_t sequence = 1; sequence <= 3; ++sequence)
    {
        StandardFrame frame;
        frame.image = cv::Mat(4, 4, CV_8UC3, cv::Scalar(0, 0, 0));
        frame.sourceName = "unit-test";
        frame.sequence = sequence;
        frame.capturedAt = std::chrono::steady_clock::now();
        frame.standardizedAt = frame.capturedAt;
        CHECK(pipeline.push(std::move(frame)));
    }

    const auto stats = pipeline.stats();
    CHECK(stats.queued == 2);
    CHECK(stats.droppedOldest == 1);

    StandardFrame first;
    StandardFrame second;
    CHECK(pipeline.tryPop(first));
    CHECK(pipeline.tryPop(second));
    CHECK(first.sequence == 2);
    CHECK(second.sequence == 3);
}

void testPipelinePoppedFrameSurvivesOtherFrameMutation()
{
    FramePipeline pipeline(2);

    StandardFrame original;
    original.image = cv::Mat(4, 4, CV_8UC3, cv::Scalar(10, 20, 30));
    original.sourceName = "ownership-test";
    original.sequence = 1;
    original.capturedAt = std::chrono::steady_clock::now();
    original.standardizedAt = original.capturedAt;

    CHECK(pipeline.push(original));

    StandardFrame popped;
    CHECK(pipeline.tryPop(popped));

    // Deliberately share the popped frame's image storage.
    StandardFrame alias = popped;
    alias.image.setTo(cv::Scalar(90, 80, 70));

    // This assertion documents whether a shallow StandardFrame copy can
    // mutate another frame that references the same OpenCV allocation.
    const cv::Vec3b pixel = popped.image.at<cv::Vec3b>(0, 0);
    CHECK(pixel[0] == 10);
    CHECK(pixel[1] == 20);
    CHECK(pixel[2] == 30);
}

void testEmptyInputIsRejected()
{
    FrameManager manager;
    RawFrame input;

    bool threw = false;
    try
    {
        (void)manager.process(input, "test", 1);
    }
    catch (const std::invalid_argument&)
    {
        threw = true;
    }

    CHECK(threw);
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc == 2 && std::string(argv[1]) == "--verify-check-failure")
    {
        CHECK(false);
        return failures == 0 ? 0 : 1;
    }

    testSourceLifecycleContractFailsClosedByDefault();
    testSourceLifecycleContractRequiresEvidenceAndFiniteBounds();
    testDeclaredQualifiedSourcePassesBoundedAdmission();
    testBgrFramePreservesNativeSize();
    testWebcamPerspectiveCalibrationAndRectifiedGeometry();
    testSourceGeometrySurvivesStandardizationAndCopy();
    testMissingMediaTimestampRemainsUnavailable();
    testFrameManagerOwnsIndependentImageData();
    testGrayFrameConvertsToBgr();
    testPipelineDropsOldestFrameWhenFull();
    testPipelinePoppedFrameSurvivesOtherFrameMutation();
    testEmptyInputIsRejected();

    if (failures == 0)
        std::cout << "All FrameCore tests passed.\n";
    else
        std::cerr << "FrameCore test failures: " << failures << '\n';

    return failures == 0 ? 0 : 1;
}

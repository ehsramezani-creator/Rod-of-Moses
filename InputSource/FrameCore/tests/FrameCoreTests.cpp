#include "FrameManager.h"
#include "FramePipeline.h"
#include "FrameSource.h"
#include "Diagnostics.h"

#include <opencv2/core.hpp>

#include <chrono>
#include <iostream>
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


void testDiagnosticsCollectorIsBoundedAndCursorBased()
{
    diagnostics::Collector collector;
    diagnostics::LifecycleRecord record;
    record.backend = diagnostics::Backend::MediaFoundationSourceReader;
    record.operation = diagnostics::Operation::Flush;
    record.stage = diagnostics::Stage::FlushCall;
    record.outcome = diagnostics::Outcome::Completed;
    record.startTicks = 100;
    record.endTicks = 140;
    record.qpcFrequency = 10000000;
    record.clockDomain = 1;

    CHECK(collector.record(record));
    const auto first = collector.snapshot();
    CHECK(first.recordCount == 1);
    CHECK(first.records[0].cursor == 1);
    CHECK(first.records[0].operationId == 1);
    CHECK(first.records[0].stage == diagnostics::Stage::FlushCall);
    CHECK(first.complete);
    CHECK(first.aggregates[static_cast<std::size_t>(diagnostics::Operation::Flush)].count == 1);
    CHECK(first.aggregates[static_cast<std::size_t>(diagnostics::Operation::Flush)].maximumDurationTicks == 40);
    CHECK(first.stageAggregates[static_cast<std::size_t>(diagnostics::Stage::FlushCall)].count == 1);
    CHECK(first.stageAggregates[static_cast<std::size_t>(diagnostics::Stage::FlushCall)].maximumDurationTicks == 40);
    auto readRecord = record;
    readRecord.operation = diagnostics::Operation::Read;
    readRecord.stage = diagnostics::Stage::Unknown;
    CHECK(collector.record(readRecord));
    const auto afterRead = collector.snapshot();
    CHECK(afterRead.recordCount == 1);
    CHECK(afterRead.aggregates[static_cast<std::size_t>(diagnostics::Operation::Read)].count == 1);

    for (std::size_t i = 0; i < diagnostics::LifecycleCapacity + 8; ++i)
        CHECK(collector.record(record));

    const auto wrapped = collector.snapshot();
    CHECK(wrapped.recordCount == diagnostics::LifecycleCapacity);
    CHECK(wrapped.nextCursor == diagnostics::LifecycleCapacity + 9);
    CHECK(wrapped.droppedRecordCount == 9);
    CHECK(wrapped.aggregates[static_cast<std::size_t>(diagnostics::Operation::Flush)].count == diagnostics::LifecycleCapacity + 9);
    CHECK(!wrapped.complete);

    const auto incremental = collector.snapshot(wrapped.nextCursor - 2);
    CHECK(incremental.recordCount == 2);
    CHECK(incremental.records[0].cursor == wrapped.nextCursor - 1);
    CHECK(incremental.records[1].cursor == wrapped.nextCursor);
    CHECK(incremental.complete);
}

void testDiagnosticsTimersAndCallbackAggregation()
{
    diagnostics::Collector collector;
    {
        diagnostics::ScopedStageTimer callbackTimer(&collector,
            diagnostics::Backend::MediaFoundationSourceReader,
            diagnostics::Operation::ReadSampleCallback,
            diagnostics::Stage::OnReadSampleEnter, 17, 3);
        callbackTimer.setOutcome(diagnostics::Outcome::Completed);
    }
    diagnostics::recordInstant(&collector,
        diagnostics::Backend::MediaFoundationSourceReader,
        diagnostics::Operation::ReadSampleCallback,
        diagnostics::Stage::OnFlush, 18, 3,
        diagnostics::Outcome::Completed);
    const auto snapshot = collector.snapshot();
    CHECK(snapshot.recordCount == 0);
    CHECK(snapshot.aggregates[static_cast<std::size_t>(diagnostics::Operation::ReadSampleCallback)].count == 2);
    CHECK(snapshot.stageAggregates[static_cast<std::size_t>(diagnostics::Stage::OnReadSampleEnter)].count == 1);
    CHECK(snapshot.stageAggregates[static_cast<std::size_t>(diagnostics::Stage::OnFlush)].count == 1);
}

void testDiagnosticsClockReportsAUsableDomain()
{
    const auto sample = diagnostics::sampleClock();
    CHECK(sample.ticks > 0);
    CHECK(sample.frequency > 0);
    CHECK(sample.domain != 0);
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc == 2 && std::string(argv[1]) == "--verify-check-failure")
    {
        CHECK(false);
        return failures == 0 ? 0 : 1;
    }

    testDiagnosticsCollectorIsBoundedAndCursorBased();
    testDiagnosticsTimersAndCallbackAggregation();
    testDiagnosticsClockReportsAUsableDomain();
    testSourceLifecycleContractFailsClosedByDefault();
    testSourceLifecycleContractRequiresEvidenceAndFiniteBounds();
    testDeclaredQualifiedSourcePassesBoundedAdmission();
    testBgrFramePreservesNativeSize();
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

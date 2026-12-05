#include "CaptureDiagnostics.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>

namespace
{
void check(bool value, const char* message)
{
    if (!value)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

captureipc::DiagnosticRecord record(
    captureipc::DiagnosticOperation operation,
    captureipc::DiagnosticOutcome outcome,
    std::uint64_t id)
{
    captureipc::DiagnosticRecord value;
    value.operationId = id;
    value.sourceGeneration = 3;
    value.startQpcTicks = id * 100;
    value.endQpcTicks = id * 100 + 50;
    value.qpcFrequency = 1000;
    value.operation = operation;
    value.outcome = outcome;
    return value;
}

void disabledCollectorDoesNotRecord()
{
    captureipc::CaptureDiagnosticsCollector collector(1000);
    collector.record(record(captureipc::DiagnosticOperation::Open,
                            captureipc::DiagnosticOutcome::Completed, 1));
    const auto snapshot = collector.snapshot();
    check(snapshot.nextCursor == 0 && snapshot.recordCount == 0,
          "diagnostics are disabled by default");
    check(snapshot.aggregates[static_cast<std::size_t>(
              captureipc::DiagnosticOperation::Open)].count == 0,
          "disabled collector leaves aggregates unchanged");
}

void aggregateAndCursorBehavior()
{
    captureipc::CaptureDiagnosticsCollector collector(1000);
    collector.setEnabled(true);
    collector.setContext(3, captureipc::DiagnosticBackend::RecordedOpenCv, 9);
    collector.record(record(captureipc::DiagnosticOperation::Read,
                            captureipc::DiagnosticOutcome::Completed, 1), false);
    collector.record(record(captureipc::DiagnosticOperation::Open,
                            captureipc::DiagnosticOutcome::Completed, 2));
    collector.record(record(captureipc::DiagnosticOperation::Close,
                            captureipc::DiagnosticOutcome::BackendError, 3));

    const auto snapshot = collector.snapshot();
    check(snapshot.sourceGeneration == 9 &&
          snapshot.backend == captureipc::DiagnosticBackend::RecordedOpenCv,
          "snapshot retains source context");
    check(snapshot.recordCount == 2 && snapshot.nextCursor == 2,
          "only retained lifecycle records advance the snapshot cursor");
    const auto& read = snapshot.aggregates[
        static_cast<std::size_t>(captureipc::DiagnosticOperation::Read)];
    check(read.count == 1 && read.maximumDurationNanoseconds == 50000000,
          "high-frequency Read aggregate records duration without ring allocation");
    check(snapshot.records[0].cursor == 1 && snapshot.records[1].cursor == 2,
          "snapshot records are cursor ordered");
    const auto incremental = collector.snapshot(snapshot.nextCursor);
    check(incremental.recordCount == 0 && incremental.nextCursor == snapshot.nextCursor,
          "incremental snapshot after the current cursor is empty");
}

void ringOverflowIsBounded()
{
    captureipc::CaptureDiagnosticsCollector collector(1000);
    collector.setEnabled(true);
    for (std::uint64_t i = 1; i <= captureipc::DiagnosticsRingCapacity + 7; ++i)
        collector.record(record(captureipc::DiagnosticOperation::Callback,
                                captureipc::DiagnosticOutcome::Completed, i));

    const auto snapshot = collector.snapshot();
    check(snapshot.recordCount == captureipc::DiagnosticsRingCapacity,
          "ring snapshot never exceeds its fixed capacity");
    check(snapshot.droppedRecordCount == 7,
          "ring overwrite count is reported");
    check(snapshot.records[0].cursor == 8 &&
          snapshot.records[snapshot.recordCount - 1].cursor ==
              captureipc::DiagnosticsRingCapacity + 7,
          "ring retains the newest records in cursor order");
}

void concurrentCallbackRecordingIsBounded()
{
    captureipc::CaptureDiagnosticsCollector collector(1000000);
    collector.setEnabled(true);
    constexpr int threadCount = 4;
    constexpr int recordsPerThread = 500;
    std::vector<std::thread> threads;
    for (int t = 0; t < threadCount; ++t)
    {
        threads.emplace_back([&, t]
        {
            for (int i = 0; i < recordsPerThread; ++i)
                collector.record(record(captureipc::DiagnosticOperation::Callback,
                                        captureipc::DiagnosticOutcome::Completed,
                                        static_cast<std::uint64_t>(t * recordsPerThread + i + 1)));
        });
    }
    for (auto& thread : threads)
        thread.join();

    const auto snapshot = collector.snapshot();
    check(snapshot.aggregates[static_cast<std::size_t>(
              captureipc::DiagnosticOperation::Callback)].count ==
              static_cast<std::uint64_t>(threadCount * recordsPerThread),
          "concurrent callback aggregate counts every operation");
    check(snapshot.recordCount <= captureipc::DiagnosticsRingCapacity,
          "concurrent callback ring remains bounded");
}
}

int main()
{
    disabledCollectorDoesNotRecord();
    aggregateAndCursorBehavior();
    ringOverflowIsBounded();
    concurrentCallbackRecordingIsBounded();
    std::cout << "All CaptureDiagnostics tests passed.\n";
    return EXIT_SUCCESS;
}

# ENG-R22 / DS-01 — Common Capture-Worker Diagnostics Design

**Status:** Owner-approved implementation committed; validation pending (2026-12-05); see implementation checkpoint in Section 12  
**Branch:** develop  
**Design baseline:** \`1bb628aaa2cea5e593401b0d8e5c14d3c74ad12a\`  
**Owning task:** ENG-R22 — Bounded off-GUI capture/normalization scheduling  
**Work-log entry:** \`doc/work-logs/ENG-R22-work-log.txt\`, Sections 5.8 and 5.13

## 1. Purpose

DS-01 is reopened because the completed normal GUI/device Batch A did not expose the operation-level evidence required to qualify the three Windows capture backends. The current worker protocol carries frames and command results, but no common diagnostic snapshot. DirectCapture has internal timing counters, but they are concrete-source-local and disappear with source destruction. Recorded/OpenCV has no equivalent retained report. Webcam/Media Foundation has asynchronous callback and Flush coordination, but no common retained report for request-to-callback, Flush acknowledgement, callback quiescence, or final COM/MF release.

This design specifies one bounded, opt-in diagnostics path that can report:

1. Parent-observed command, transport, Stop, worker termination/reap, pipe completion, and pipeline-retirement milestones.
2. Worker-observed source-operation timing and outcomes.
3. Backend-specific sub-operation timing and lifecycle events where the backend can actually expose them.
4. Explicit absence of evidence when an operation blocks, the worker is terminated, or a backend does not expose a sub-operation.

The design is an observability prerequisite for WL-07. It is not a cancellation implementation, a source-admission change, or evidence that any backend is bounded.

## 2. Current implementation facts at the design baseline

The following were read from the exact \`develop\` baseline:

| Area | Current source fact |
|---|---|
| Wire protocol | \`CaptureWorkerProtocol.h\` declares protocol 1.2, a 44-byte header, message types 1–17, a 16-byte session nonce, request IDs, and a bounded payload decoder. \`decodeMessage\` rejects a newer minor version but accepts an older minor version; the current Hello/HelloAck payloads are empty. |
| Worker scheduling | \`InputSourceWorker.cpp\` runs one sequential command loop. Source Open, Read, Seek, and Close are invoked synchronously on the worker thread. A backend call that does not return prevents the worker from processing another command. |
| Parent scheduling | \`CaptureProcessAsyncController\` serializes operations through its lifecycle runner. Default timeouts are startup 5,000 ms, request 10,000 ms, graceful shutdown 5,000 ms, and termination/reap 5,000 ms. These are supervisor deadlines, not measured end-to-end Stop guarantees. |
| Parent containment | \`CaptureProcessSupervisor.cpp\` correlates responses by request ID and session nonce, applies a shared send/receive request deadline, and escalates failures to process termination/reap. Unconfirmed process exit or pipe completion becomes Unreaped and retains state. |
| Direct/WGC | \`DirectFrameSource.cpp\` already maintains per-operation timing counters and a diagnostic summary for Open, Read, TryGetNextFrame, Map, Unmap, CopyResource, frame-pool recreation, event unregistration, session Close, frame-pool Close, and overall Close. The summary is not exposed through the common source interface or worker protocol. |
| Recorded/OpenCV | \`RecordedFrameSource.cpp\` uses synchronous \`cv::VideoCapture\` Open/Read/Seek/Release calls. There is no common retained worker report for these operations. |
| Webcam/MF | \`AsyncSourceReaderSession\` owns one outstanding asynchronous read and Flush/callback-quiescence coordination. The failed-Flush path deliberately waits for outstanding read/callback completion and can wait indefinitely. The real Source Reader is not exercised by the existing fake adapter tests. |
| Frame identity | The wire protocol already carries source generation, frame sequence, and worker QPC capture timestamp/frequency in the frame descriptor. |

The current ordinary owner-run GUI/device evidence is recorded in Work Log Section 5.12. It does not provide operation timestamps, backend sub-operation results, Stop-to-return measurements, worker-reap records, or callback-quiescence evidence.

## 3. Goals and non-goals

### Goals

- Use one consistent diagnostic vocabulary and report schema for Direct/WGC, Recorded/OpenCV, and Webcam/Media Foundation.
- Correlate each parent request with the worker operation, source generation, worker process instance, and backend sub-operations.
- Preserve parent-side evidence when a worker operation times out or is forcibly terminated.
- Preserve worker-side evidence after normal Close and graceful Shutdown, including final Close/Flush metrics before source destruction.
- Keep memory, payload size, CPU overhead, and report volume bounded.
- Make diagnostics opt-in and non-authoritative for normal capture behavior.
- Distinguish observed sample maxima from contractual upper bounds.

### Explicit non-goals

- Implementing cooperative cancellation in WGC, OpenCV, or Media Foundation.
- Changing the current worker/thread ownership or source replacement policy.
- Wiring \`evaluateBoundedLifecycleAdmission()\` into production source admission.
- Qualifying a backend merely because diagnostics exist or a timeout is configured.
- Claiming hard real-time behavior or a universal maximum Stop duration.
- Capturing frames, image pixels, media contents, source paths, camera symbolic links, HWND values, window titles, or other user content.

## 4. Proposed architecture

Use two complementary evidence planes. Neither plane is allowed to block, cancel, or change the result of a capture operation.

### 4.1 Parent-owned lifecycle telemetry

Instrument the existing parent-side lifecycle boundaries:

- CapturePipeline: Stop accepted, source retirement requested, retirement completed/failed, replacement allowed/blocked, and GUI completion notification queued.
- CaptureWorkerSession / CaptureProcessAsyncController: operation queued, operation started, completion callback, operation classification, worker PID, source generation, and request ID.
- CaptureProcessSupervisor: pipe send start/completion, response receive start/completion, request deadline, termination requested, process signaled/reaped, and pipe I/O completion confirmed/unconfirmed.
- WindowsNamedPipe: record only externally observable transport milestones and the final completion classification. Do not expose buffer contents.

Parent telemetry remains available when the worker cannot report. If the worker is killed during a blocked backend call, the report must state that the worker snapshot is unavailable and retain the parent-observed timeout/termination/reap sequence.

### 4.2 Worker-owned source telemetry

Introduce an optional diagnostics-provider boundary for source implementations without making diagnostic support a prerequisite for implementing \`IFrameSource\`. The preferred shape is a small FrameCore-side optional interface (for example, \`ISourceDiagnosticsProvider\`) returning typed, versioned data. The worker must use a capability check; absence means \`NOT_AVAILABLE\`, not zero and not success.

The worker wraps each source Open/Read/Seek/Close call with a monotonic timer and a typed outcome. Backend providers add the sub-operation data listed in Section 8. The worker owns a fixed-capacity collector and snapshots it before destroying a source. The collector survives source Close and remains available until graceful worker shutdown completes.

No source may be closed or destroyed concurrently from a diagnostics thread. All backend snapshots must be taken on the owning worker after the operation has returned and at the backend's documented safe snapshot point.

### 4.3 Snapshot transport

Add an explicit, bounded request/response pair to the worker protocol:

- \`DiagnosticsSnapshot\`: parent requests records newer than a supplied snapshot cursor.
- \`DiagnosticsSnapshotResult\`: worker returns the schema version, next cursor, dropped-record count, aggregate counters/maxima, and bounded lifecycle records.

The worker processes this command only between source commands because its current command loop is sequential. The parent must not expect a snapshot while Open/Read/Seek/Close is blocked.

For graceful shutdown, add a final \`ShutdownResult\` response containing the last snapshot after the worker has attempted its normal source Close and before the process exits. If the shutdown/Close path blocks and the supervisor terminates the worker, no final child snapshot is expected; parent telemetry is authoritative for the observed containment sequence.

The ordinary Frame payload remains unchanged. Do not append telemetry to every frame or create an unbounded per-frame event stream.

### 4.4 Protocol compatibility and deployment

The current app and \`InputSourceWorker.exe\` are deployed as a colocated pair. The current 1.2 Hello/HelloAck exchange has empty payloads and does not negotiate diagnostic capabilities.

The implementation proposal is to bump the worker protocol minor version to 1.3 and add the diagnostic message types, snapshot schema, and explicit matched-version handshake. The app and worker must be built and packaged together. A mismatched pair must fail startup with a clear protocol-version diagnostic; it must not silently pretend diagnostics are available. Backward compatibility with independently deployed 1.2 binaries is not currently a product requirement established by the repository. If that requirement is later introduced, capability negotiation must be designed and tested explicitly rather than inferred from the current permissive minor-version decoder.

The protocol change was a material cross-process contract change and required explicit Project Owner approval. That approval was granted on 2026-12-05. Protocol 1.3, exact app/worker version matching, the diagnostics handshake descriptor, DiagnosticsSnapshot, and final ShutdownResult are implemented in `35b95ae08339c01e186608e4a608ef7f1a6afe36`. Protocol 1.2 is not accepted as a compatible peer; mismatched app/worker pairs fail the strict handshake.

## 5. Common diagnostic data model

Use a versioned, fixed-width, enum-based wire schema. Do not serialize arbitrary backend strings or unbounded maps.

### 5.1 Report envelope

Each exported report should contain:

- \`schemaVersion\`
- \`protocolMajor\` and \`protocolMinor\`
- \`buildCommit\` and build configuration (Debug/Release), supplied by the test/build harness
- Windows version/build and process architecture
- worker process ID and worker-instance/session nonce
- source type and backend enum
- source generation and snapshot cursor
- QPC frequency and clock-domain identifier
- record count, dropped-record count, and diagnostics completeness flags

A local test manifest may add hardware/driver identity and a human-readable device alias. Those fields are supplied deliberately by the owner/test harness and must not be inferred from private device identifiers.

### 5.2 Operation identity and correlation

Every worker operation record must include:

- monotonically increasing worker-local \`operationId\`
- parent IPC \`requestId\` when one exists
- worker-instance/session identity
- source generation
- source type and backend enum
- operation enum: Start, Open, Read, Seek, Close, Shutdown, Flush, callback, and resource-release stages where applicable
- phase/outcome enums
- start/end QPC ticks, QPC frequency, and derived duration
- optional native status code (HRESULT, Win32 error, or OpenCV status category) with no raw user content

Use request ID + worker instance + source generation + operation ID as the correlation key. Request IDs are transport correlation, not substitutes for source generation or worker identity.

### 5.3 Outcomes and cancellation classification

Keep the following independent fields; do not collapse them into one PASS/FAIL:

**Operation outcome**
- COMPLETED
- NO_FRAME_YET
- END_OF_STREAM
- SOURCE_LOST
- BACKEND_ERROR
- INVALID_REQUEST
- TRANSPORT_ERROR
- REQUEST_TIMEOUT
- FORCED_PROCESS_TERMINATION
- UNREAPED
- TEST_HARNESS_FAILURE
- NOT_OBSERVABLE

**Cancellation disposition**
- NOT_REQUESTED
- COOPERATIVE_REQUESTED
- COOPERATIVE_ACKNOWLEDGED
- BACKEND_INTERRUPT_ACKNOWLEDGED
- NOT_SUPPORTED
- SUPERVISOR_TIMEOUT
- FORCED_TERMINATION
- UNCONFIRMED

A supervisor timeout or successful TerminateProcess is not a cooperative cancellation acknowledgement. A process that is not confirmed exited is UNREAPED, even if termination was requested.

### 5.4 Clock and duration semantics

- Use Windows QueryPerformanceCounter (QPC) and QueryPerformanceFrequency as the canonical Windows diagnostics clock. Store raw ticks and frequency; calculate durations only from two timestamps in the same clock domain.
- Record parent and worker clock-domain identifiers and frequencies. Cross-process timestamp subtraction is permitted only after the implementation verifies that the QPC domain/frequency is compatible for the run. Otherwise retain each process's durations separately and mark cross-process alignment unavailable.
- Do not use wall-clock time for duration calculations. UTC timestamps may be included in the outer report for human ordering only.
- Record the event being measured precisely: backend call duration, callback-arrival delay, Flush acknowledgement, callback-quiescence wait, worker termination/reap, and pipeline Stop completion are separate measurements.
- A sample maximum is an observed maximum for the captured workload/environment. It is not a contractual upper bound.

### 5.5 Bounded storage and reporting

- Use a preallocated fixed-capacity ring for lifecycle event records; proposed initial capacity: 256 records per worker.
- Use fixed-size aggregate counters for high-frequency Read operations: count, last duration, maximum duration, and outcome counts. Do not allocate or serialize one verbose record per frame.
- Proposed maximum diagnostics snapshot payload: 64 KiB. Reject over-limit or malformed snapshots; report the omission explicitly.
- On ring overwrite or non-blocking recorder contention, retain the newest available records and increment the cumulative `droppedRecordCount`. Allocate a cursor for each lifecycle-record attempt so a contention drop leaves a detectable cursor gap.
- Snapshot requests use a cursor so repeated reads can retrieve only newer events. The returned cursor must be monotonic and tied to the worker instance.
- `complete` describes only the requested cursor interval; cumulative historical drops remain visible in `droppedRecordCount` but do not invalidate a later fully observed incremental interval.
- No disk writes from callback threads. The test harness or parent-side collector writes the final JSON artifact after receiving the snapshot.

The values 256 records and 64 KiB are initial design limits, not yet benchmarked. Confirm their memory/serialization cost in implementation tests.

## 6. Stop and worker-retirement measurement contract

For each owner-run Stop/source-switch scenario, record these separate milestones:

1. Stop intent accepted by CapturePipeline.
2. Source retirement requested.
3. Parent Close request started and pipe send completed.
4. Worker backend Close started and returned, if observable.
5. For Webcam/MF: Flush called, Flush result, OnFlush acknowledgement, pending ReadSample completion, active callback count reaching zero, and final COM/MF reader/source release.
6. Close response received by the parent.
7. Graceful Shutdown requested and acknowledged, if used.
8. Worker termination requested, if escalation is needed.
9. Process signaled and confirmed reaped, or explicitly UNREAPED.
10. Pending named-pipe I/O completion confirmed, or explicitly unconfirmed.
11. CapturePipeline retirement completion and replacement-worker admission decision.
12. GUI completion notification delivered.

Report at least:
- Stop-intent-to-backend-Close-return
- Stop-intent-to-worker-reap
- Stop-intent-to-pipe-completion
- Stop-intent-to-pipeline-retirement
- Stop-intent-to-GUI-completion

If any terminal milestone is not observed, report the exact missing milestone and do not manufacture a duration. The existing configured 5/10/5/5-second supervisor timeouts remain unchanged by this design and must not be presented as an end-to-end Stop bound.

## 7. Privacy, security, and failure isolation

- Diagnostics are opt-in per validation run; default application behavior remains unchanged.
- Do not record source file paths, file names, camera symbolic links, camera serials, HWND values, window titles, process command lines, frame pixels, media payloads, or arbitrary exception text.
- Use enums and bounded numeric fields. Any owner-supplied device alias is local test metadata and must be reviewed before artifact upload.
- Keep reports in the existing owner-controlled local/Actions report area with the repository's existing retention policy. Do not add a new external telemetry service, network endpoint, or third-party dependency.
- Diagnostics collection failure must not change a successful source result, suppress a source error, or trigger source termination. A malformed diagnostic snapshot invalidates that snapshot; transport framing/session corruption remains a protocol/transport fault and follows the existing fail-safe worker policy.
- A missing worker snapshot after timeout/forced termination is expected and must be represented as unavailable. Never block a backend operation waiting for diagnostics.
- The collector must be thread-safe for callback observations, bounded in memory, and non-blocking on the Media Foundation callback path. Callback code must not perform file I/O, JSON serialization, heap-heavy formatting, or wait for the diagnostics consumer.

## 8. Backend-specific measurements

### 8.1 Direct / Windows Graphics Capture

Capture top-level Open, Read, and Close durations plus existing internal stages:

- TryGetNextFrame
- staging Map / Unmap
- CopyResource
- frame-pool recreation
- FrameArrived unregistration
- capture-session Close
- frame-pool Close
- overall source Close

Preserve the existing Direct counters and snapshot them before source destruction. Record HRESULT/DXGI status categories and retryable \`DXGI_ERROR_WAS_STILL_DRAWING\` counts separately. A nonblocking Map attempt does not establish a bound for the complete Read or Close. If a WGC/WinRT/D3D call blocks and the worker is killed, internal child diagnostics may be absent; parent timeout/termination evidence remains available.

### 8.2 Recorded / OpenCV

Capture top-level Open, Read, Seek, range update, and Close/Release durations and outcomes. Record the selected OpenCV backend identifier/name only when available and safe; do not record the media path or content. The report must include the test harness's media fixture alias, codec/container identity, file size, and cryptographic hash only when the owner explicitly supplies/approves that test metadata.

A blocked synchronous OpenCV call cannot process a later worker command. If the supervisor terminates the worker, record forced termination and no cooperative cancellation. Normal media tests and generated MJPEG fixtures do not establish worst-case behavior for arbitrary codecs, long-GOP media, damaged files, or slow storage.

### 8.3 Webcam / Media Foundation

Capture:
- Source Reader creation and media-type negotiation
- ReadSample request submission
- OnReadSample callback entry/exit and request-to-callback delay
- sample conversion/copy stages where available
- Flush call duration and HRESULT
- OnFlush acknowledgement
- pending read terminal completion
- active callback count and callback-quiescence completion
- IMFSourceReader / media-source / COM release stages
- source removal/preemption/error event classification

Flush remains a mandatory sub-operation of source Close, not a new public SourceOperation. A successful Flush return is not the same as OnFlush acknowledgement. OnFlush acknowledgement is not the same as pending-read completion or callback quiescence. COM/MF objects must not be released until callback ownership is safely retired.

If Flush fails or a callback never arrives, preserve the current conservative lifetime behavior. Do not add an unsafe timeout that releases callback-owned COM state. If the worker is forcibly terminated, parent telemetry records the containment result; child-side Flush/callback details may remain unavailable.

### 8.4 Webcam / OpenCV fallback

Treat the fallback as a separate backend identity and qualification row. First establish whether it is a supported Windows deployment path and how it can be selected. If unsupported or unreachable from the supported UI, record NOT_SUPPORTED / NOT_EXPOSED rather than claiming qualification. If support is approved, instrument OpenCV open/read/release independently; do not reuse Media Foundation evidence.

## 9. Implementation work packages and dependency order

Implementation must remain one coherent, reviewable task, but the code work is ordered as follows:

1. **Typed schema and collector:** define fixed enums/records, QPC clock helper, bounded ring/aggregates, serialization validation, opt-in configuration, and privacy tests.
2. **Parent lifecycle instrumentation:** capture request/Stop/transport/termination/reap/pipe/pipeline milestones and persist a parent report even when the child is unavailable.
3. **Worker protocol extension:** add the versioned DiagnosticsSnapshot request/response and final ShutdownResult; validate request/session/source correlation and payload limits.
4. **Worker operation instrumentation:** wrap Open/Read/Seek/Close and preserve snapshots before source reset/Shutdown.
5. **Backend providers:** expose Direct existing counters; add Recorded top-level timings; add MF callback/Flush/quiescence/release metrics; handle the Webcam OpenCV fallback only after its support disposition.
6. **Integration and test coverage:** verify snapshots after success/error/Close/Shutdown, ring overflow, malformed payloads, missing snapshot after timeout, forced termination, Unreaped retention, and no effect on normal capture.
7. **Windows acceptance:** run the focused and full Debug/Release test suites, then the owner-run real WGC, representative real media, and real Media Foundation device scenarios with diagnostics enabled.

Do not start a later package before the preceding interface and tests are stable. Do not split this into unrelated backend rewrites.

## 10. Test and acceptance matrix

| Layer | Required evidence |
|---|---|
| Schema/codec | Round-trip, version mismatch, unknown enum, truncation, overflow, oversized payload, invalid cursor, and bounded-memory tests |
| Collector | Fixed capacity, wrap/drop count, monotonic cursor, multi-thread callback recording, and no per-frame allocation |
| Parent lifecycle | Correct request correlation; separate send/receive/deadline/termination/reap/pipe/pipeline milestones; exact UNREAPED handling |
| Worker protocol | Diagnostics request/response, session nonce, request ID, source generation, version handshake, final ShutdownResult |
| Worker source lifecycle | Open/Read/Seek/Close normal/error outcomes; final Close metrics retained before source destruction |
| Direct | Existing stage counters transported and retained; WGC failure/close cases; child snapshot unavailable on forced termination |
| Recorded | OpenCV backend identity, Open/Read/Seek/Release timing, EOF/error behavior, and representative real media |
| Webcam/MF | Real Source Reader request/callback, successful and failed Flush, pending read, OnFlush, callback quiescence, source removal, and COM/MF release |
| Webcam/OpenCV fallback | Separate support decision and real-path evidence if the fallback is supported |
| Process/transport | Request timeout, forced termination, process signaled/reap, pending pipe I/O completion, and Unreaped preservation |
| Privacy | No path/device symbolic link/HWND/title/frame bytes/command line in reports |
| Performance | Compare diagnostics disabled/enabled on the same workload; quantify CPU, memory, allocations, report size, and frame-rate/latency impact |
| Windows integration | Exact commit, OS/driver/device/media identity, Debug/Release, test counts, report artifact, and owner GUI/device evidence |

**Acceptance rule:** a diagnostics implementation is complete only when the report schema and transport tests pass, all required parent milestones are represented, the three active backends expose their specified measurable stages or explicitly mark them unavailable, and diagnostics do not change source behavior or violate resource lifetime. This closes DS-01 implementation only; it does not close ENG-R22.

**ENG-R22 qualification rule:** each backend remains Containment-only until the evidence independently establishes its required operation cancellation/acknowledgement, owner-thread teardown, process/pipe retirement behavior, and a defensible environment-scoped maximum stop-to-return contract. A sampled maximum is not automatically a contractual bound. No backend is Bounded-qualified by this design.

## 11. GitHub Actions and owner-computer validation boundary

### GitHub Actions

The existing \`.github/workflows/windows-ci.yml\` is the applicable hosted validator after implementation. It runs on \`develop\`, performs Configure, Debug/Release Build and CTest, collects the existing validation report, and uploads the standalone Release package. It has no workflow inputs. The workflow is manual-dispatch only.

- Direct dispatch page: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/workflows/windows-ci.yml
- Required branch: \`develop\`
- Inputs: none
- The design-only commit was not dispatched. The implementation is now committed as `35b95ae08339c01e186608e4a608ef7f1a6afe36`; the Project Owner may manually dispatch this workflow on `develop`. This assistant does not dispatch it.
- \`automation-ci.yml\` is not relevant unless PowerShell automation fixtures are changed.
- \`windows-dependencies.yml\` is not relevant unless the vcpkg manifest/toolchain cache inputs change.

### Project Owner's Windows computer

After the Project Owner completes hosted validation, the owner must:
1. Fast-forward the existing authorized working copy at `C:\\Users\\ehsra\\Documents\\GitHub\\Rod-of-Moses` to the latest `develop` HEAD, which contains the DS-01 implementation and current documentation. The implementation commit is `35b95ae08339c01e186608e4a608ef7f1a6afe36`. Preserve all untracked files and the existing LDM build/cache.
2. Run the existing \`tools/rod-dev.ps1 validate\` full validation entry point; retain its summary/report.
3. Run focused diagnostics/protocol/worker tests in Debug and Release if the implementation defines focused CTest names; then inspect the full Debug/Release CTest result.
4. Launch the standalone Release package and run the already-defined normal WGC/Recorded/Webcam scenarios with diagnostics enabled.
5. Run the operation-level scenarios: Stop during an in-flight Read, source replacement, Direct target destruction, Recorded long-GOP/damaged fixture, Webcam Stop while ReadSample is outstanding, Flush success/failure, physical disconnect/preemption where safe, and graceful/forced worker retirement.
6. Return the exact commit, summary report, diagnostics JSON, and a concise per-scenario result. Record unavailable evidence as NOT_OBSERVABLE.

No owner-computer command, build, CTest, GUI, hardware, profiling, package, or Actions run was performed while preparing this design.

## 12. Owner approval and implementation checkpoint — 2026-12-05

The Project Owner explicitly approved the typed FrameCore diagnostics contract, worker protocol 1.3, matched app/worker compatibility policy, and dependent implementation/tests/docs on `develop`. This approval does not authorize changes to cancellation behavior, source admission, worker scheduling, account settings, paid/cloud usage, or workflow execution.

### Implementation code prepared

- **FrameCore collector:** typed fixed-width lifecycle records; QPC clock; 256-entry bounded lifecycle ring; operation aggregates and per-stage aggregates; monotonic cursor snapshots; dropped-record accounting and explicit incompleteness. High-frequency Read and Media Foundation callback stages update atomics only and do not write per-frame lifecycle records. `ScopedStageTimer` and `recordInstant` are shared helpers.
- **Worker protocol 1.3:** exact app/worker version matching; diagnostics schema/size/opt-in flags in Hello/HelloAck; correlated DiagnosticsSnapshot request/response; final ShutdownResult snapshot; exact-size codec validation, cursor/order checks, enum checks, and 64 KiB snapshot payload cap.
- **Worker lifecycle:** Open/Read/Seek/Close records carry backend, request ID, source generation, outcome, and QPC timing. Collector lifetime outlives source destruction and callback retirement.
- **Direct/WGC:** typed stages for TryGetNextFrame, staging Map/Unmap, CopyResource, frame-pool recreation, FrameArrived unregistration, capture-session Close, frame-pool Close, and an aggregate FrameArrived count.
- **Recorded/OpenCV:** Open, Read, Seek, range update, release/reopen stages and OpenCV backend identity as a numeric status. No media path or file name is recorded.
- **Webcam/Media Foundation:** Source Reader creation and media-type negotiation; ReadSample submission; callback entry/exit and request-to-callback delay; pending-read completion; Flush call and OnFlush acknowledgement delay; callback-quiescence wait; device removed/preempted/error classification; and COM/MF release. Callback observations use aggregate-only paths and do not serialize or write files.
- **Webcam/OpenCV fallback:** independently identified and instrumented for Open/Read/Release. This does not establish that the fallback is exposed by the supported Windows UI or qualify it.
- **Parent and pipeline:** pipe send/receive, request-deadline, graceful shutdown, forced termination, process reap, and pipe-I/O completion; CapturePipeline Stop intent, source-retirement request, pipeline-retirement completion, and GUI event-delivery completion.
- **Reporting:** opt-in through `ROD_CAPTURE_DIAGNOSTICS=1`; default behavior remains off. A compact local JSON report contains worker, parent, and pipeline snapshots; 64-bit counters are serialized as decimal strings; report output is atomic and capped at 160 KiB. It is written under the application's `AppLocalDataLocation/diagnostics` directory and the report path/error is returned in the pipeline event. No file paths, camera symbolic links/serials, HWNDs, window titles, command lines, frame pixels, or arbitrary exception text are included.
- **Snapshot API:** the async controller and CaptureWorkerSession expose cursor-based snapshot requests; final shutdown preserves the worker snapshot when available and parent telemetry when the worker snapshot is absent.

### Focused test definitions added/extended

- FrameCore tests cover bounded/cursor-based collection, stage aggregates, QPC clock metadata, and aggregate-only callback observations.
- Protocol tests cover stage-aggregate round-trip and bounded schema validation.
- Recorded worker integration requests a live snapshot and checks OpenCV Open/Read/Seek/RangeUpdate/Release aggregates.
- Webcam tests assert ReadSample submission, Flush, and callback-quiescence aggregation with the injectable Source Reader session.
- Direct/WGC integration asserts internal stage observations when the Windows Graphics Capture integration path is available.

### Status and remaining validation

**Implementation code and focused test definitions are prepared; DS-01 is not yet acceptance-complete.** No build, CTest, GUI, hardware, profiling, package, or GitHub Actions run was performed during this implementation pass. Compilation and all test results therefore remain UNKNOWN.

Next validation sequence:

1. Implementation committed on `develop`: `35b95ae08339c01e186608e4a608ef7f1a6afe36` (parent `498353fe66886fc23bc72993b30374a8bea7bb44`); all 34 changed files were read back from Git.
2. The Project Owner manually dispatches the existing Windows Build and Test workflow on `develop`: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/workflows/windows-ci.yml (no inputs; this assistant does not dispatch it).
3. Fast-forward the owner's existing Windows working copy without deleting or replacing unrelated/untracked files, then run the repository's full Debug/Release validation entry point.
4. Launch the Release package with `ROD_CAPTURE_DIAGNOSTICS=1`, perform WGC, representative Recorded/OpenCV, and both physical Media Foundation camera scenarios, and inspect the generated JSON report. Measure diagnostics-off/on overhead on the same workload.

All three active backends remain **Containment-only / not Bounded-qualified**. Instrumentation is observational; it does not add cooperative cancellation, change the existing timeout values, alter source admission, or prove an end-to-end Stop bound. The Webcam OpenCV fallback remains a separate support/qualification decision. WL-06 remains untriggered absent a reproducible defect; WL-07/WL-08 remain open.


## 13. Run #706 — Open aggregate semantics and Recorded session SegFault (2026-12-05)

Run #706 (47552134445, job 145774007176) on develop commit 04b0b9e894b6b329c63c4d692852923818192ed9 passed Configure and Debug Build but failed Debug CTest (41/43).

### 13.1 Open aggregate interpretation

The collector's OperationAggregate is a cross-layer aggregate, not a worker-request-only counter: every Collector::record call increments the aggregate for the record's operation. Therefore both the worker's top-level Open timing and backend ScopedStageTimer records contribute to Operation::Open.

The Recorded supervisor fixture performs one worker-level Open. Its decoder performs one initial RecordedFrameSource::open(), then reopens after the test reaches EOF and seeks back to the beginning. Those two backend timers are Operation::Open / Stage::OpenCvOpen. The observed snapshot is internally consistent: 13 lifecycle records, next cursor 13, zero dropped records, Operation::Open aggregate 3, Stage::OpenCvOpen aggregate 2, and one worker-level Open lifecycle record (Stage::Unknown).

The supervisor test's old Open==1 assertion was invalid. It has been replaced with separate worker-level record counting and the accounting invariant Open == OpenCvOpen + workerOpenRecords. No production collector or backend behavior changed.

### 13.2 RecordedWorkerSessionIntegrationTests SegFault

The same run reports RecordedWorkerSessionIntegrationTests as SegFault. Static inspection covered the test, CaptureWorkerSession, CaptureProcessAsyncController, LifecycleTaskRunner, CMake registration, and worker executable placement. The job log does not contain a Windows exception address, stack trace, or crash dump. The root cause is not established; no speculative production lifecycle change is justified.

The owner should rerun the existing Windows Build and Test workflow after this test-only correction. If the session SegFault reproduces, capture a Windows debugger/Page Heap or crash-dump trace for that exact executable before changing concurrency or lifetime code. This document does not claim the session crash is fixed, nor that the aggregate correction has passed a subsequent run.

# Process Isolation Architecture for Capture Sources

**Status:** Phase 1/2A and Windows Recorded Phase 2B owner-validated; Phase 2C capture-worker/process-isolation implementation committed; ENG-R18 GUI lifecycle and ENG-R26-PI PID-ordering/pending-I/O regression closeouts owner-reported PASS; ENG-R22 backend cancellation/maximum-blocking, ENG-R21 performance/memory, ENG-R27 rate-policy acceptance, ENG-R28 geometry/transform, and clean-machine package acceptance remain open
**Repository:** ehsramezani-creator/Rod-of-Moses
**Branch:** develop
**Direction approved:** 2026-12-02
**Scope:** Windows desktop Direct, Recorded, and Webcam capture sources

## 1. Purpose

The current application invokes source operations in-process. A blocked backend call can retain COM, WinRT, D3D, OpenCV, or driver-owned state and prevent a C++ thread from returning. A timeout around that call does not interrupt it, and forcibly terminating or detaching its C++ thread is unsafe.

The Project Owner approved reopening process isolation on 2026-12-02. The intended boundary is an operating-system process, not another thread. The main application supervises a dedicated worker process that owns exactly one capture-source session and every backend-specific resource used by that session.

This document defines the first implementation target. It does not claim that process hosting, IPC, or bounded termination already exists.

## 2. Scope and non-goals

In scope:
- Isolate each Direct, Recorded, or Webcam capture session in a supervised child process.
- Preserve HWND-specific Windows Graphics Capture semantics for Direct.
- Keep Media Foundation, COM, WinRT, D3D11, OpenCV VideoCapture, and backend callbacks inside the worker that created them.
- Use explicit versioned IPC for lifecycle commands, source status, descriptors, frame metadata, and frame payloads.
- Bound outstanding frame requests and maximum accepted IPC payload.
- Detect worker crash, pipe loss, protocol mismatch, timeout, and invalid/stale session responses.
- Escalate an unresponsive worker through a Windows Job Object/process handle and confirm process exit before releasing process-owned transport state.
- Keep GUI presentation and Qt widget access in the main process and GUI thread.

Out of scope:
- Process-isolating algorithm connectors or third-party algorithm plugins. The cooperative-only in-process algorithm policy remains unchanged.
- Hard real-time guarantees or numeric shutdown bounds without supported-Windows evidence.
- Changing Direct capture semantics, camera identity semantics, Recorded range/seek semantics, or source-selection UX.
- Moving FrameManager/AdaptorProcessor or integrating AlgorithmManager as part of the initial host foundation.
- Automatic worker restart, silent in-process fallback, or an unbounded compatibility mode.
- Dependency, vcpkg, account, workflow-trigger, or paid/cloud changes.

## 3. Selected topology

Use one worker process per active source session:

    Main Application
      GUI / source selection / preview
      CaptureProcessSupervisor
        process handle + Job Object
        versioned control channel
        bounded frame-response channel
        source-session/generation validation
      FrameCore / Adaptor ownership (later ENG-R22 integration)

    InputSourceWorker.exe (one instance per source session)
      worker protocol endpoint
      source factory (Direct | Recorded | Webcam)
      exactly one IFrameSource instance
      backend-owned COM / WinRT / D3D / OpenCV resources

The child must not create GUI widgets, own MainWindow state, call AdaptorProcessor, or share C++ objects/pointers with the parent. Source switching closes and reaps the old worker before activating a new session. Parallel source workers are not introduced until an explicit resource-budget decision permits them.

## 4. IPC design baseline

### 4.1 Control plane

Use a local Windows named pipe with:
- per-launch unpredictable endpoint name and nonce;
- DACL restricted to the launching user/logon context;
- remote-client rejection;
- protocol-version and worker-instance/session-nonce handshake;
- length-prefixed bounded messages with strict enum/string validation;
- one serialized request at a time per worker and monotonically increasing request IDs;
- Open, Read, Seek, Pause, Resume, Close, Shutdown, and Status messages as supported by each source;
- typed responses for success, no-frame-yet, end-of-stream, source-lost, cancelled, recoverable error, fatal error, and protocol error.

Reject wrong protocol versions, nonmatching nonces, stale request IDs, invalid source types, invalid dimensions, oversized fields/payloads, and malformed records. A broken pipe is a worker failure, not a successful close.

### 4.2 Frame data plane — first implementation

Start with one bounded request/response frame transfer over the named-pipe transport. Do not introduce shared-memory rings in the first implementation. The parent issues at most one Read request at a time; the worker responds with one bounded frame record or a no-frame/end/error result. This favors simple ownership and recoverable framing over unmeasured zero-copy optimization.

The frame record carries pixel format/type, width, height, row stride, payload byte count, source session ID, source generation, source sequence/display-frame number, source-read monotonic timestamp, optional media-timeline timestamp and clock-domain tag, and source descriptor metadata when it changes.

Before allocation/copy, both endpoints validate positive dimensions, supported pixel types, overflow-safe stride/byte calculations, configured maximum dimensions, and configured maximum frame bytes. No numeric resolution or memory budget is invented here; ENG-R21 must supply it. A future shared-memory transport requires profiling and a separately versioned implementation.

### 4.3 Ordering and time

- Every response correlates to exactly one outstanding request.
- The parent rejects responses from an obsolete worker instance, source generation, or request ID.
- Source sequence is not replaced by the Adaptor forwarding sequence.
- Media timestamps remain in the media timeline and are never substituted for monotonic arrival time.
- The Windows monotonic-time wire representation must be explicit (for example QPC ticks plus frequency); do not serialize an implementation-defined steady_clock object layout.
- SourceDescriptor is a separately versioned record, not a raw C++ struct dump.

## 5. Worker creation and containment

Launch the colocated InputSourceWorker.exe by explicit executable path and a validated argument contract; do not rely on current working directory or PATH.

On Windows:
1. Create a Job Object before resuming the child.
2. Configure JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE and do not permit breakaway.
3. Create the process suspended, assign it to the Job Object, and resume only after successful assignment. If assignment fails, terminate the still-suspended child and report startup failure.
4. Do not inherit unrelated application handles; use an explicit handle list if a bootstrap handle must be inherited.
5. Run under the same interactive user/session and integrity level; do not elevate.
6. Apply a user-restricted named-pipe ACL and reject remote pipe clients.
7. Do not add process memory/CPU quotas until ENG-R21 defines defensible limits.

The worker receives only validated source configuration. Direct receives a validated HWND value and rechecks IsWindow/target identity in the worker. Webcam uses a provider-issued symbolic link where available; an OpenCV index is not upgraded into a stable identity. Recorded receives a validated file path and explicit range/seek settings.

## 6. Timeout, termination, and resource lifetime

Timeouts are supervisor deadlines for IPC/lifecycle responsiveness; they are not claims that a backend call was interrupted.

On timeout, protocol corruption, or fatal worker failure:
1. Mark the source session failed and stop accepting new requests/frames.
2. Request graceful Shutdown only when the control channel is responsive and retry is safe.
3. At the configured escalation deadline, terminate the worker through its process handle/Job Object.
4. Wait for process termination using a finite supervisor wait.
5. Release process/transport state only after the process is confirmed signaled and no I/O operation can still reference it.
6. If termination cannot be confirmed, enter an explicit unreaped/faulted state, retain required handles/mappings, block unsafe replacement of that session, and surface the condition.

Process termination lets the OS reclaim the child's user-mode handles and address space after exit. It is not a hard-real-time guarantee against kernel, driver, or system stalls. No C++ thread is forcibly terminated or detached. A crash/timeout does not silently restart a worker or fall back to in-process capture.

## 7. Source-specific behavior

| Source | Worker-owned backend | Bootstrap identity/configuration | Special behavior |
|---|---|---|---|
| Direct | Windows Graphics Capture, WinRT, D3D11 | HWND plus validated target-window identity | Preserve selected-HWND capture and frame-pool resize; detect HWND destruction/reuse; never pass COM/WinRT pointers |
| Recorded | OpenCV VideoCapture | File path, selected range, playback/seek configuration | Preserve half-open ranges, media timestamps, frame number and seek semantics; use bounded FIFO/backpressure |
| Webcam | Media Foundation Source Reader or existing OpenCV fallback | Provider-issued symbolic link, backend and requested dimensions | Keep COM/MF callback state inside worker; preserve callback timestamps and terminal device-removal/preemption status |

A source is not eligible for a bounded-lifecycle claim until its real Windows worker integration, timeout/kill/reap behavior, resource cleanup, and failure cases are tested on the supported environment.

## 8. Parent ownership and GUI integration

The CaptureProcessSupervisor API remains serialized and synchronous and must be owned by a dedicated non-GUI execution lane. The Qt-facing CaptureProcessAsyncController is now implemented as an intermediate adapter: it runs Start, Open, Read, Seek, Close, and Shutdown through the existing LifecycleTaskRunner; accepts only one outstanding operation; and delivers completion callbacks on the controller's QObject owner thread. A second operation submitted while one is outstanding is rejected synchronously. No pipe I/O, process wait, source close, or termination wait is performed by the calling GUI thread.

The adapter reconstructs frame payloads only after validating the descriptor, configured dimensions/byte limits, exact wire payload length, nonzero source generation, monotonic generation changes across opens, and consecutive source sequence within an open source. It returns the descriptor and takes ownership of the validated wire-payload buffer; pixelBytes() exposes a read-only span over the pixel portion without a second full-frame copy. Its configured timeouts are finite defaults, not measured stop-to-return guarantees. The controller must remain alive until its accepted operation completes; callers should explicitly await Shutdown before destroying it. Emergency destruction joins an active LifecycleTaskRunner task and can therefore block until the supervisor's finite operation/termination path returns.

This adapter is not the full ENG-R22 capture pipeline. It does not own FrameCore, FrameManager, AdaptorProcessor, polling policy, live latest-frame replacement, Recorded FIFO/backpressure, or GUI presentation state. MainWindow is unchanged and does not instantiate the controller. The later ENG-R22 integration stage must provide one single-owner capture lane for source commands, frame reconstruction, FrameCore/Adaptor processing, bounded queue policy, generation invalidation, stale-response rejection, and queued immutable presentation results.

### Phase 2B — Windows Recorded worker application integration (owner-validated on develop commit `a1a10a6a22c9a084a6ccbf81666ff244c3d018a7`)

The Windows InputSourceApp Recorded path now uses `RecordedWorkerSession`, a QObject-owned wrapper over CaptureProcessAsyncController. MainWindow starts the colocated InputSourceWorker and opens the selected UTF-8 path asynchronously. Start/Open/Read/Seek/Close/Shutdown and all pipe/process waits execute through the controller's LifecycleTaskRunner lane; completion callbacks return to the QObject owner/GUI thread. The UI never waits synchronously for normal worker operations.

The session validates the BGR24 layout against the descriptor and exact payload size, copies pixels into an independently owned cv::Mat, reconstructs the RawFrame media timestamp, and maps worker QPC capture ticks into the application's steady-clock domain. MainWindow passes the RawFrame through FrameManager and the resulting StandardFrame through the existing GUI-thread showFrame/preview/Adaptor forwarding path. IPC sequence remains distinct from the one-based UI display frame number.

Backpressure is one in-flight Read. The frame timer skips ticks while the worker is busy; no unbounded frame queue is introduced. Pause stops scheduling new Reads; a Read already accepted before Pause may complete and present its single frame. Timeline Seek requests are coalesced to the latest pending target. MainWindow source epochs and worker source generations suppress stale completions after close/reopen. The implementation preserves half-open range Seek, full-file timeline endpoint preview followed by restoration of the applied range, Play/Pause timer scheduling, Stop/pause retention, and EOF/replay behavior. The worker's NoFrame response stops playback without closing the loaded source.

Source switching and window close request asynchronous cleanup and wait for confirmed worker termination. If shutdown cannot confirm process exit/reap, the worker session and its resources are retained and further source access is locked. Worker, protocol, timeout, or frame-conversion failure never triggers silent in-process fallback. Non-Windows builds retain the legacy in-process Recorded source because the current worker process host is Windows-only; this is a platform path, not a runtime fallback after worker failure.

A new `RecordedWorkerSessionIntegrationTests` CTest target uses generated MJPEG media and the real InputSourceWorker to cover Open metadata, owned BGR24 reconstruction, one-operation-at-a-time rejection, sequential Reads, EOF, Seek after EOF, source frame index, callback thread affinity, event-loop responsiveness, and orderly Shutdown.

**Owner-reported validation on `a1a10a6a22c9a084a6ccbf81666ff244c3d018a7`:** Configure PASS; Debug Build PASS; focused Recorded session/source tests 2/2 PASS; full Debug CTest 36/36 PASS; Release Build PASS; full Release CTest 36/36 PASS. The Project Owner confirmed that the standalone Release main window opened, remained error-free and interactive, and manually passed Recorded Open/Play/Pause/Seek/EOF/Replay after EOF. This is local Windows evidence for Recorded only; it is not Webcam/Direct, clean-machine package, hosted CI, or performance acceptance.

Webcam, Direct, shared memory, multi-frame queues, and broad GUI redesign remain out of scope.

## 9. Deployment and build graph

- Add InputSourceWorker as a dedicated executable target under InputSource.
- Link only required capture libraries and protocol/runtime components; do not link AlgorithmManager or GUI-only windows into the worker.
- Keep InputSourceApp and InputSourceWorker in the same deployment directory with compatible Debug/Release runtime dependencies.
- Extend DeployWindows.cmake to stage the worker executable and required runtime DLLs without unrelated build artifacts.
- Resolve the worker relative to the application executable and verify protocol version before opening a source.
- Fail closed with a clear diagnostic if the worker or a required runtime DLL is missing.

## 10. Phased implementation and acceptance

### Phase 0 — direction and design baseline
Owner approval is recorded on 2026-12-02. This architecture document and ENG-R26-PI define scope, protocol direction, security, lifecycle, and validation gates. No runtime implementation or validation is claimed.

### Phase 1 — protocol and process supervisor
Define versioned wire records and overflow-safe serialization; implement Windows worker launch, Job Object containment, named-pipe handshake, request correlation, bounded frame framing, graceful stop, terminate/escalate, and confirmed-reap state. Add a deterministic fake worker for handshake, delayed response, malformed protocol, crash, hung request, and clean shutdown. Test malformed magic/version/type, partial headers and payloads, a truncated Frame pixel payload, overlapped I/O cancellation with deliberately unconfirmed completion, stale IDs, oversized payloads, worker exit during transfer, Job Object cleanup, and no release-before-reap. Keep the existing in-process source path untouched until the host is proven.

### Phase 2 — Recorded worker
Preserve range/seek/media timestamp behavior. Add generated-fixture tests for end-of-stream, seek, read timeout, crash, and termination. Do not silently drop Recorded frames; define bounded FIFO/backpressure. The initial Recorded-only Open/Read/Close/EOF worker path and generated-video IPC test are implemented and owner-validated at commit 006ffc3d9981fc7d235367f6cc72cd8fe21928fb. Seek and range-aware Open metadata are implemented under protocol v1.1/schema v2 and were owner-validated on commit 8072df69; Pause/Resume and explicit Recorded FIFO/backpressure remain open.

### Phase 2A — asynchronous supervisor adapter (intermediate host API)
Wrap the synchronous CaptureProcessSupervisor with a Qt Core adapter using LifecycleTaskRunner. Serialize Start/Open/Read/Close/Shutdown, reject overlapping operations, deliver completion on the QObject owner thread, and validate frame descriptor/generation/sequence/payload before publishing frame bytes. The adapter and a real-worker generated-video integration test are owner-validated on commit 8072df69 as part of the full 35/35 Debug and Release CTest results. This is not the full Phase 5 ENG-R22 application integration and does not move FrameCore/Adaptor or MainWindow work off the GUI thread.

### Phase 3 — Webcam worker
Move camera activation, Media Foundation/OpenCV capture, callbacks, and teardown wholly into the worker. Select devices by provider-issued symbolic link where available. Test actual device removal/preemption, callback/Flush behavior, hung read/close escalation, process exit, and re-open after confirmed reap.

### Phase 4 — Direct worker
Move WinRT apartment, GraphicsCaptureItem/session/frame pool, D3D11 device/context, and readback resources wholly into the worker. Preserve HWND-specific capture, frame-pool resize, Map/Unmap RAII, and window identity. Test destroyed/reused HWND, resize/minimize/restore, delayed delivery, close during pending frame, crash, and process termination.

### Phase 5 — ENG-R22 application integration
Integrate the asynchronous supervisor adapter into the application-owned capture lane. Move source polling and FrameCore/Adaptor processing off the GUI thread without concurrent access to source/processor state. Add bounded queues/mailboxes, generation invalidation, stale-response rejection, GUI-thread-only presentation, and source-switch/stop/restart/close tests. Add no unbounded in-process fallback. The intermediate adapter alone does not satisfy this phase.

### Phase 6 — measurement and release acceptance
Use ENG-R21 budgets to measure IPC copy cost, frame age, throughput, queue depth, process memory, startup/stop latency, and repeated-session leaks. Compare named-pipe transfer with shared memory only if profiling demonstrates a material bottleneck. Run owner-authorized Debug/Release, failure-injection, GUI/hardware, and packaging acceptance. Publish only measured environment-specific operational bounds; do not claim hard real-time behavior.

## 11. Failure matrix

| Scenario | Required behavior |
|---|---|
| Wrong protocol | Reject handshake; source never becomes active |
| Worker exits before handshake | Startup fails; no in-process fallback |
| Read exceeds deadline | Mark failed and begin escalation |
| Worker crashes mid-frame | Discard partial response |
| Dimensions/length overflow | Reject before allocation/copy |
| Stale request/session/generation | Reject; never publish |
| Named pipe disconnects | Worker/session failure |
| Graceful close hangs | Terminate/escalate; GUI remains responsive |
| Process exit not confirmed | Retain resources and enter unreaped state |
| Overlapped I/O cancellation not confirmed | Retain OVERLAPPED/event/buffer storage; close transport only after peer exit and I/O completion |
| Direct HWND destroyed/reused | Invalidate source; never bind to another window |
| Webcam removed/preempted | Propagate terminal status; reap worker |
| Recorded seek/range/end | Preserve current semantics |
| Repeated start/stop/crash | No orphan worker, handle leak, stale frame, or overlapping owner |

## 12. Open engineering decisions

ENG-R21 must supply maximum frame dimensions/bytes and resource budgets. Exact operation deadlines must be selected from measured startup/read/seek/close distributions and acceptance targets. Windows clock wire representation, identity validation against HWND reuse/device substitution, supported Windows/session/integrity restrictions, antivirus/EDR interaction, and deployment runtime closure require implementation evidence. Shared memory remains a measured optimization, not a first-phase prerequisite.

## 13. Current implementation status

On Windows, MainWindow now uses RecordedWorkerSession and the ProcessIsolation worker path for Recorded files; DirectFrameSource and WebcamFrameSource remain in-process and are not migrated in this phase. Non-Windows builds retain the legacy in-process RecordedFrameSource because the current worker host is Windows-only. The ProcessIsolation module contains the versioned message/frame codec, versioned UTF-8 Recorded-file configuration, Recorded-only Source Factory, Windows Job Object process wrapper, per-user/remote-rejecting named-pipe transport, production InputSourceWorker.exe, synchronous CaptureProcessSupervisor, Qt CaptureProcessAsyncController, and the new InputSourceApp RecordedWorkerSession integration. The worker implements Open, Read, Close, NoFrame/end-of-stream, Seek, and BGR24 Frame transfer. Frame descriptors carry dimensions, packed stride, bounded payload length, source generation, IPC sequence, zero-based source display-frame number, QPC ticks/frequency, and optional Recorded media-timeline nanoseconds.

The async controller serializes Start/Open/Read/Seek/Close/Shutdown on LifecycleTaskRunner, rejects overlapping operations, delivers completion callbacks on the QObject owner thread, and validates frame descriptor metadata, generation, sequence, and exact payload length. RecordedWorkerSession uses it to reconstruct an owned BGR24 cv::Mat, map QPC capture timing into steady_clock, and preserve the media timestamp. MainWindow then sends the RawFrame through FrameManager and the existing GUI-thread showFrame/Adaptor path. The UI limits acquisition to one in-flight Read, coalesces pending timeline Seek requests, and invalidates stale results by source epoch and worker generation. A new real-worker generated-media session integration test covers conversion, overlap rejection, EOF, Seek after EOF, callback affinity, event-loop responsiveness, and shutdown.

**Owner-reported validation:** commit fa743a5ea55df53d688693ae12cb569651fdaed4 passed the four-target ProcessIsolation test set in Debug and Release. Commit d658d90966dfa264c25c0109cf0f7beb5d66e621 passed app/worker builds, deployment package checks, and 4/4 ProcessIsolation tests in both configurations. The Project Owner reported commit 006ffc3d9981fc7d235367f6cc72cd8fe21928fb with Configure PASS; Debug and Release builds PASS; 6/6 CTest tests passing in each configuration; Debug and Release package checks PASS; and no dependency warnings. On the later develop commit 8072df69cdbf1a080f8b5a4c35cec95337e56a52, the Project Owner reported Configure PASS, Debug and Release Build PASS, and full Debug and Release CTest results of 35/35 passed in each configuration. The owner also ran the standalone Release application through rod-dev.ps1 run; the process started successfully from the deployment directory, but visible-window/interactivity confirmation is not recorded. These are owner-reported local results, not hosted CI, clean-machine package, real-camera/Direct, profiling, or performance acceptance.

**Phase 1 and Phase 2A are owner-validated at their stated commit/evidence boundaries. Phase 2B Windows Recorded application integration is owner-validated on commit `a1a10a6a22c9a084a6ccbf81666ff244c3d018a7` within the local Windows evidence above.** Webcam and Direct remain in-process and are not migrated. Phase 2C is a proposed unified architecture in Section 18 and requires the Project Owner's acceptance of its protocol, session, pipeline-thread, and source-identity contracts before implementation.


## 14. Recorded worker source adapter — first executable backend

The worker's Open payload is a versioned source configuration: little-endian 16-bit schema version 2, little-endian 16-bit source type, 64-bit nanosecond range start/end, then a non-empty UTF-8 file path (maximum 32,768 bytes, no embedded NUL). Schema v2 admits only `RecordedFile`; an end value of zero means the full media duration. OpenResult carries a fixed 40-byte validated metadata record (width, height, total frame count, micro-FPS, media duration in nanoseconds, and source generation). Seek carries a fixed 24-byte target/range record; the target must lie inside the half-open range. SeekResult and Close/Status responses have empty payloads. Read returns either an empty NoFrame at end-of-stream or a Frame payload consisting of the fixed 80-byte FrameDescriptor followed by packed BGR24 pixels. The descriptor's payload length must equal rowStride × height; width/height are capped at 8192 and pixel bytes at 256 MiB. QPC ticks/frequency represent monotonic worker-side frame-transfer/decode observation time; the optional media timestamp remains in the Recorded source's media-timeline domain and is never substituted for QPC time.

The adapter now implements Seek and range updates for Recorded files. Pause/Resume, Webcam, and Direct remain unimplemented. The worker owns and destroys the RecordedFrameSource. This does not yet move MainWindow or any live source out of process. The synchronous CaptureProcessSupervisor remains a low-level single-owner API; application callers should use CaptureProcessAsyncController so pipe/process operations run away from the calling thread. Source open/read/close may still block inside the worker; the parent process boundary provides a termination escalation path but no hard-real-time or exact stop-to-return guarantee.

## 15. Qt asynchronous supervisor adapter — intermediate host API

CaptureProcessAsyncController is a Windows-only Qt Core library layered above CaptureProcessSupervisor. It provides asynchronous Start, Open, Read, Seek, Close, and Shutdown operations without moving supervisor I/O onto the caller thread. One operation may be outstanding; callers chain subsequent commands from the owner-thread completion callback. A rejected call returns false and does not schedule a callback. Successful Read results carry a validated FrameDescriptor and an owned wire-payload vector with a read-only pixel-byte span; end-of-stream is represented by Status::NoFrame. Open returns validated source metadata, and Seek validates and applies a media-time target plus half-open range. Worker Error messages are returned as failed operation results while a still-running worker remains available for orderly Shutdown.

The controller tracks the worker state and source-open state on its QObject thread. It rejects frame responses with invalid descriptor bounds, byte-count mismatch, zero/stale source generation, or non-consecutive source sequence. The adapter's default limits match the current Recorded worker (8192 × 8192 dimensions, 256 MiB frame bytes); timeout defaults are provisional operation deadlines, not measured guarantees. The controller is deliberately not wired into InputSourceApp or MainWindow; no FrameCore/Adaptor ownership, polling, buffering, source selection, or presentation migration is implied. Its integration test is registered with CTest and uses the real worker plus a generated MJPEG file. Build/CTest execution remains owner-controlled.


## 16. Protocol v1.1 / schema v2 and Recorded Seek owner validation — 2026-12-02

On develop commit `8072df69cdbf1a080f8b5a4c35cec95337e56a52`, the Project Owner reported CMake Configure PASS, Debug Build PASS, full Debug CTest 35/35 PASS, Release Build PASS, and full Release CTest 35/35 PASS. The focused Recorded seek-after-EOF failure was corrected by reopening the decoder and retrying a frame-index seek when the backend rejected both millisecond and frame-index seeks after EOF.

The owner also ran `rod-dev.ps1 run -Configuration Release`; the standalone InputSourceApp process started successfully from the Release deployment directory. This is process-launch evidence only. Visible GUI lifetime and interactivity have not yet been confirmed.

**Current boundary:** Phase 1/2A are owner-validated at commit 8072df69. Windows Recorded Phase 2B MainWindow/session integration and its CTest target are now present in source, but no Configure/Build/CTest or GUI/package validation has yet been reported for this revision. No Webcam/Direct migration, clean-machine package acceptance, hosted CI, hardware qualification, or performance bound is implied.


## 17. Windows Recorded Phase 2B source integration checkpoint — 2026-12-02

The Windows MainWindow Recorded path now owns a `RecordedWorkerSession` instead of opening/reading RecordedFrameSource in the application process. The session uses the colocated InputSourceWorker and CaptureProcessAsyncController. All normal lifecycle and IPC operations are asynchronous. The GUI thread receives completion callbacks, reconstructs/standardizes the frame, and uses the existing preview and Adaptor path. The non-Windows build retains the existing in-process implementation because InputSourceWorker is Windows-only.

The integration enforces one in-flight Read and no queued frame backlog, coalesces timeline seeks, preserves media timestamps and source frame numbering separately from IPC sequence, checks source epoch/generation before presentation, and handles EOF without losing the loaded source. Range endpoint preview temporarily uses the full file range and then restores the applied half-open range. Source switches and window close wait for confirmed worker shutdown; unconfirmed process termination retains session state and locks further source access. No automatic fallback occurs after worker failure.

The new `RecordedWorkerSessionIntegrationTests` target validates the session wrapper with generated media and the real worker, including owned BGR24 conversion, overlapping-operation rejection, EOF, Seek after EOF, owner-thread callbacks, event-loop responsiveness, and shutdown. It does not replace owner validation of the full InputSourceApp GUI path.

**Validation status:** Source/CMake/test changes are committed on develop, but the Project Owner has not yet run Configure, Debug/Release Build, CTest, GUI smoke testing, or package validation against this revision. The prior 35/35 test evidence belongs to commit 8072df69 only. The new session test adds one CTest test after successful CMake reconfiguration; the resulting total must be taken from the owner's actual CTest output.


## 18. Phase 2C — Unified Asynchronous Capture Pipeline

**Status: OWNER-ACCEPTED DESIGN — IMPLEMENTATION IN PROGRESS (2026-12-02).** The Project Owner accepted the four architecture decisions in Section 18.11. Protocol/source-factory/worker-adapter and generic-session changes are implemented in source on develop; MainWindow live-source migration and dedicated pipeline-thread ownership remain pending. No runtime validation is claimed for these new changes.

### 18.1 Current source baseline

- Windows Recorded uses `RecordedWorkerSession` over `CaptureProcessAsyncController`. It performs asynchronous Open/Read/Seek/Shutdown, reconstructs owned BGR24 pixels, and routes frames through FrameManager and the existing GUI-thread preview/Adaptor path. The Project Owner reported Configure, Debug/Release Build, 36/36 Debug and Release CTest, GUI interactivity, and successful manual Recorded Open/Play/Pause/Seek/EOF/Replay on commit `a1a10a6a22c9a084a6ccbf81666ff244c3d018a7`.
- Windows Webcam and Direct still use `WebcamFrameSource` and `DirectFrameSource` in MainWindow. Their reads and FrameManager/Adaptor work remain on the GUI timer path. The Webcam Media Foundation callback/session seam has focused Debug/Release test evidence, but real-device callback/Flush/teardown bounds are not established. Direct WGC open/read/close also has no qualified backend cancellation bound.
- `CaptureWorkerSourceFactory` and `InputSourceWorker` now admit RecordedFile, WebcamDevice, and DirectWindow. Protocol is 1.2; source configuration schema is 3. The worker normalizes supported backend frames to BGR24 and distinguishes NoFrameYet, EndOfStream, and SourceLost. `CaptureWorkerSession` is now the source-neutral QObject session API; `RecordedWorkerSession` remains a compatibility type alias for the existing MainWindow call sites. MainWindow still selects only the Recorded worker path; Webcam and Direct selectors remain in-process. FrameManager and AdaptorProcessor are still owned and invoked by MainWindow on the GUI thread.

### 18.2 Design goals and invariants

1. One common lifecycle and result contract for Recorded, Webcam, Direct, and future capture sources.
2. One supervised worker process per active source session; the worker owns exactly one concrete `IFrameSource` and all backend COM/WinRT/D3D11/Media Foundation/OpenCV resources.
3. One serialized owner lane in the parent for source commands, frame reconstruction, FrameManager, AdaptorProcessor, source generation, and stream sequencing.
4. No pipe I/O, process wait, source call, frame conversion, or Adaptor normalization on the GUI thread.
5. At most one outstanding worker operation and one in-flight Read. Do not introduce an unbounded frame queue or multiple simultaneous source workers.
6. Preserve the existing `RawFrame → FrameManager → StandardFrame → AdaptorProcessor` path and its timestamps, SourceDescriptor, source sequence, display-frame number, and Adaptor stream sequence semantics.
7. Deliver only owned, immutable, generation-tagged presentation snapshots to MainWindow. All QWidget, QImage/QPixmap creation, and presentation remain on the GUI thread.
8. On worker failure, stop delivery and escalate through the existing terminate/confirm-reap policy. If exit is unconfirmed, retain the session/resources and lock source replacement. Never silently fall back or automatically restart.
9. Keep the existing non-Windows in-process Recorded path unchanged unless a separate cross-platform worker host is approved.
10. Do not claim a hard-real-time or backend cancellation guarantee from process isolation. A child process is a containment/reclamation boundary; the supervisor still requires confirmed exit before release.

### 18.3 Proposed topology and ownership

```text
MainWindow (GUI thread)
  - source selection and controls
  - preview rendering / dialogs / status widgets
  - sends queued commands; receives immutable snapshots
              |
              v
CapturePipelineWorker (one dedicated Qt thread; single serial owner)
  - source epoch and stream sequence
  - CaptureWorkerSession
  - FrameManager
  - AdaptorForwardingGate state
  - AdaptorProcessor
  - playback/read scheduling and backpressure
              |
              v
CaptureWorkerSession (source-neutral QObject API)
  - CaptureProcessAsyncController
  - configuration/capabilities/metadata/state
  - validates and reconstructs owned RawFrame + SourceDescriptor
              |
              v
CaptureProcessAsyncController / LifecycleTaskRunner
              |
              v
CaptureProcessSupervisor / Job Object / local named pipe
              |
              v
InputSourceWorker.exe (one process, one IFrameSource)
  - RecordedFrameSource | WebcamFrameSource | DirectFrameSource
  - backend-specific initialization and resource teardown
```

The pipeline worker is the sole application-side owner of the session and frame-processing state. The asynchronous controller's QObject owner thread is the pipeline thread; its internal blocking supervisor work remains on LifecycleTaskRunner. Completion callbacks return to the pipeline thread, where payload validation/reconstruction and FrameManager/Adaptor processing are serialized. MainWindow never calls source/session/FrameManager/AdaptorProcessor methods directly.

### 18.4 Common source and session contracts

**Accepted protocol contract; first implementation is present in source:** protocol 1.2 and source-configuration schema 3.

- Replace the Recorded-only configuration payload with a strictly tagged, versioned source union:
  - `RecordedFile`: UTF-8 path and existing half-open range start/end semantics.
  - `WebcamDevice`: provider-issued Media Foundation symbolic link where available, requested backend, optional requested dimensions, and an explicitly marked unstable OpenCV index only when no stable provider identity exists.
  - `DirectWindow`: HWND value serialized as an integer, plus a bounded target identity snapshot (at minimum process ID and process creation identity, with class/window identity fields as available). The worker rechecks that the HWND still identifies the selected target before opening and rejects destroyed/reused handles. No HWND pointer, COM interface, WinRT object, or C++ object crosses IPC.
- Open metadata becomes source-neutral: SourceDescriptor plus optional dimensions, nominal FPS, frame count, duration, and capability flags (for example Seek and timeline support). Unknown values remain unknown; do not invent FPS or duration for live sources.
- Frame transfer retains the existing bounded descriptor and QPC/media-time separation. The receiver validates pixel format, dimensions, stride, overflow-safe byte count, generation, request ID, and session nonce before allocating. The session reconstructs owned BGR24/BGRA32/Gray8 RawFrame storage only for formats explicitly supported by the protocol; FrameManager remains responsible for conversion to StandardFrame BGR8.
- Add distinct read outcomes: `Frame`, `NoFrameYet` (live source has no new sample at this poll), `EndOfStream` (Recorded range/media exhausted), `SourceLost`, and typed recoverable/fatal/protocol failure. The current Recorded `NoFrame` behavior must map to EndOfStream; it must not be reused to represent an empty Direct/Webcam poll.
- The generic `CaptureWorkerSession` exposes Start/Open/Read/optional Seek/Close/Shutdown, state, capabilities, metadata, SourceDescriptor, and a single Completion contract. Unsupported operations are rejected synchronously. The current RecordedWorkerSession is migrated behind this common implementation; retain a thin compatibility facade only if it reduces migration risk, then remove duplication after call sites move.
- Source-specific initialization is performed inside the worker before constructing the source: Direct initializes the required WinRT apartment; Webcam initializes the required COM/Media Foundation environment; Recorded initializes its decoder resources. Teardown occurs in the same worker process before normal exit; process termination remains the escalation path if backend teardown blocks.

### 18.5 Scheduling and backpressure policy

- **Recorded:** ordered sequential delivery; no frame skipping by the capture pipeline. Issue the next Read only after the previous frame has completed FrameManager/Adaptor processing. Preserve media timestamp, zero-based source display-frame number, range, seek, EOF, and replay semantics. Pending timeline seeks may be coalesced to the latest target, as in the validated Phase 2B path.
- **Webcam and Direct:** live/latest semantics. At most one Read is in flight; no FIFO backlog is accumulated. A `NoFrameYet` result schedules the next poll without treating the source as disconnected or ended. While paused, stop issuing Reads but keep the worker/source open; on resume, the first delivered frame is the newest available frame supported by the backend's mailbox/frame-pool behavior.
- **Shared rule:** do not schedule another Read until the previous result has been reconstructed and processed on the serial pipeline lane. This bounds application-side in-flight frame storage to one result plus the currently processed frame. Any future queue depth greater than one requires an explicit resource/latency decision under ENG-R21.

### 18.6 FrameCore and Adaptor integration

The pipeline worker preserves the existing processing order:

1. Receive and validate the worker frame and SourceDescriptor.
2. Reconstruct an owned RawFrame with its monotonic capture/read timestamp and optional media-timeline timestamp kept in separate clock domains.
3. Call `FrameManager::process` to create the owned BGR8 StandardFrame; maintain the worker source frame number separately from the monotonically increasing application processing sequence.
4. If Adaptor forwarding is active, assign the existing Adaptor stream sequence and call `AdaptorProcessor::submitFrame` with the StandardFrame, SourceDescriptor, and source label.
5. Drain `AdaptorProcessor::tryGetNext` according to the existing temporal policy and publish the resulting counters/statistics/input metadata as a value snapshot. Do not move Adaptor logic into the worker process and do not add AlgorithmManager/AlgorithmDispatcher integration in this phase.
6. Publish an immutable StandardFrame presentation snapshot to the GUI thread. The GUI creates QImage/QPixmap and updates widgets; no worker or pipeline thread touches widgets.

Adaptor configure/reset/activate/deactivate commands must be serialized through the same pipeline owner. MainWindow may mirror the resulting state for controls, but it must not concurrently mutate AdaptorProcessor or its sequence state.

### 18.7 Source identity and failure behavior

- Each worker launch has a process/session nonce; each successful Open increments worker sourceGeneration. The pipeline maintains a separate source epoch incremented on every source change/stop/reopen. A result is publishable only if both epoch and generation match the active session.
- Recorded identity is the selected file/session plus media range. Webcam uses the provider symbolic link as the preferred identity; an OpenCV index is explicitly transient and must not be represented as stable. Direct uses the selected HWND plus its verified process/window identity snapshot; title alone is not identity.
- Source switch sequence: stop scheduling; invalidate the pipeline epoch immediately; request Close/Shutdown; wait asynchronously for confirmed worker exit/reap; only then release the old session and create the next. If reap is unconfirmed, preserve all required state and disable new source activation.
- Fatal backend/source-lost/protocol/timeout results stop new Reads, invalidate pending output, and surface a typed error. No silent in-process fallback, automatic restart, or hidden retry loop is introduced.
- A process-level kill/reap path does not make the underlying `SourceLifecycleContract` qualified. That contract continues to describe per-operation backend guarantees and remains fail-closed until evidence exists for each operation and environment.

### 18.8 Build graph and module boundaries

- Extend the worker source factory to depend on the three existing capture libraries while keeping the worker free of Qt Widgets, MainWindow, Adaptor, and algorithm modules. The worker links only FrameCore, the selected source implementations, protocol/process infrastructure, and the platform APIs each backend needs.
- Add a source-neutral session/pipeline library to the InputSource application layer. The pipeline library owns FrameManager and AdaptorProcessor; MainWindow links the facade and GUI presentation only.
- Preserve independent source-library and unit-test targets. The app must not link a second in-process Windows capture path merely as an implicit fallback. The non-Windows Recorded path remains explicitly platform-specific.
- Keep shared memory, parallel workers, algorithm process isolation, dynamic plugin loading, and new dependencies out of this phase.

### 18.9 Required test matrix

1. Protocol/config: schema-v3 round trips and rejection for each source type; invalid/oversized UTF-8; invalid range; zero/invalid HWND; invalid/reused window identity; missing Webcam symbolic link; explicit unstable index; unknown capability values; unsupported message/status.
2. Worker factory: one factory path per source type; source-specific initialization/teardown; invalid configuration; backend unavailable; open failure; source lost; exception and shutdown.
3. Session contract: Start/Open/Read/optional Seek/Close/Shutdown; unsupported Seek; overlap rejection; callback thread affinity; metadata/descriptor fidelity; BGR24/BGRA32/Gray8 ownership; exact frame-size validation; generation/sequence rejection.
4. Recorded regressions: existing 36-test behavior baseline, range/seek/EOF/replay, no frame loss, source switch, close while operation pending.
5. Live-source semantics: NoFrameYet does not mean EOF; repeated no-frame polls; camera removal/preemption; HWND destruction/reuse; Direct resize/minimize/restore; recoverable versus fatal errors.
6. Pipeline: GUI heartbeat under delayed/hung worker; one in-flight Read; bounded memory/no queue growth; latest-live versus ordered-Recorded semantics; no stale frame after source switch; Adaptor activation/deactivation/configuration/reset; sequence continuity; GUI-thread-only presentation.
7. Lifecycle/fault injection: worker crash during frame transfer; timeout and termination; unconfirmed reap retains state; repeated source switches and start/stop; no overlapping workers; no use-after-free or resource release before confirmed exit.
8. Windows acceptance: Debug/Release build and focused/full CTest, GUI Recorded regression, Webcam physical-device tests, Direct HWND tests, and package deployment. Performance/resource measurements remain under ENG-R21 and are not inferred from functional tests.

### 18.10 Accepted implementation sequence and remaining gates

- **2C-0 — Design acceptance: COMPLETE.** The Project Owner accepted all four architecture decisions on 2026-12-02.
- **2C-1 — Common protocol and worker adapters: IMPLEMENTED IN SOURCE.** Protocol 1.2/schema 3, tagged RecordedFile/WebcamDevice/DirectWindow configuration, source factory, worker initialization, BGR24 normalization, Direct identity checks, and typed live/EOF/source-loss results are present. Deterministic protocol/factory tests were updated but not executed.
- **2C-2 — Generic session: IMPLEMENTED IN SOURCE.** CaptureWorkerSession now accepts a tagged source configuration, preserves typed read outcomes, reconstructs owned BGR24 RawFrame data, and attaches SourceDescriptor. RecordedWorkerSession is a compatibility alias. The current MainWindow call site still uses the Recorded compatibility overload.
- **2C-3 — Unified pipeline owner: NOT YET IMPLEMENTED.** Move session, FrameManager, AdaptorForwardingGate, and AdaptorProcessor to one dedicated Qt pipeline thread; convert MainWindow to queued commands and immutable result presentation; migrate all three selectors.
- **2C-4 — Acceptance and closeout: PENDING.** Requires owner-authorized local Debug/Release, failure-injection, and GUI Recorded/Webcam/Direct source-switch/shutdown validation. Keep ENG-R21 resource/performance evidence separate.

The user requested compatible work be combined and Git automation used. Once the design gate is accepted, combine 2C-1 and compatible 2C-2 changes into coherent commits where doing so does not obscure regression isolation; retain focused validation gates and do not combine source implementation with unapproved GUI/product changes.

### 18.11 Owner acceptance record

The Project Owner accepted the following four material decisions on 2026-12-02:
1. Protocol 1.2 / source-configuration schema 3 with a tagged DirectWindow/WebcamDevice/RecordedFile union and explicit live `NoFrameYet` versus Recorded `EndOfStream` outcomes.
2. One generic CaptureWorkerSession API replacing source-specific lifecycle wrappers.
3. One dedicated serial Qt pipeline thread owning the session, FrameManager, AdaptorForwardingGate, and AdaptorProcessor, with MainWindow restricted to GUI/presentation.
4. The proposed Direct HWND identity snapshot and Webcam symbolic-link-first identity rule, with OpenCV index marked unstable when it is the only available identifier.

The design gate is closed. Protocol, public API, source adapter, CMake, generic-session, and MainWindow implementation changes are authorized within Phase 2C on develop. Owner acceptance is not evidence that implementation has been built or tested.


### 18.12 Phase 2C-1 / 2C-2 implementation checkpoint — 2026-12-02

**Source changes committed on develop:**

- `3c762d32885c7d031a9fee1a8ad79252dddf4e4b` — protocol 1.2/schema 3, tagged source configuration, three worker factory backends, Direct HWND identity verification and worker-local WinRT MTA, source-specific worker initialization, typed read results, and BGR24 normalization.
- `1ae93e654bf70cbffbd504b1eeb22ee9ad006169` — async controller/supervisor response handling, source metadata support for unknown live values, protocol/factory tests, and CMake dependency ordering.
- `d5b730ac44f936c97ee1b83faf2c3981fc6655cd` — source-neutral CaptureWorkerSession API and RecordedWorkerSession compatibility alias; frames carry SourceDescriptor.
- `2c491b54babaa70c29f876750020a9a78a81b775` and `a9d5e4015a4011a60dd74e3431ce922d5a70bd2c` — typed EOF/status test updates and worker imgproc link requirement.

**Important boundary:** these commits establish source code and test definitions, not verified execution. MainWindow still routes only Recorded through the worker; Webcam and Direct remain in-process. FrameManager, AdaptorForwardingGate, and AdaptorProcessor have not yet moved to a dedicated pipeline thread. No Configure, Build, CTest, GUI, hardware, package, CI, or cloud validation was run by the assistant for these commits. The Project Owner must run local Configure/Build/focused tests before further runtime acceptance claims.


### 18.13 Documentation and backlog reconciliation — 2026-12-02

The Project Owner requested a documentation-only checkpoint before ending the work session. The central register is `doc/DEVELOPMENT-BACKLOG.txt`; ENG-R26-PI is the sole active task for the process-isolated capture migration. The former ENG-R29 Recorded-only entry was closed as a duplicate and its owner-reported Phase 2B acceptance was retained as provenance under the ENG-R26-PI history.

**Current implementation boundary:** Phase 2C design acceptance, protocol 1.2/schema 3, the three worker source-factory adapters, and generic `CaptureWorkerSession` are present in source. The Windows Recorded GUI path remains the owner-validated baseline at commit `a1a10a6a22c9a084a6ccbf81666ff244c3d018a7`. The current `develop` MainWindow/pipeline state has not been validated at HEAD `1036c6e61ce8c16311f5d92ce402b1a8a34d8474`; Webcam and Direct are not yet migrated in MainWindow, and `FrameManager`, `AdaptorForwardingGate`, and `AdaptorProcessor` have not been moved to the dedicated pipeline thread.

**Next work is tracked in ENG-R26-PI:** implement the unified serial pipeline owner and queued MainWindow facade, migrate Recorded/Webcam/Direct through generic tagged worker configurations, preserve identity/generation and confirmed-reap rules, add deterministic lifecycle/failure/source-switch tests, then obtain owner-run Debug/Release, CTest, GUI, and physical-device evidence. No source code or tests were changed in this documentation checkpoint; no Build, CTest, GUI, hardware, package, hosted CI, or cloud validation was performed.



### 18.14 Serial CapturePipeline foundation — 2026-12-02

A source-neutral `CapturePipeline` module has been added under `InputSource/src` and registered as a Windows static library. Its QObject is designed to be moved to one dedicated Qt thread. The module owns the generic `CaptureWorkerSession`, `FrameManager`, `AdaptorForwardingGate`, and `AdaptorProcessor`; source/session and Adaptor operations are serialized on that owner thread. The internal async controller continues to run blocking supervisor operations through its own lifecycle runner.

The current pipeline implementation provides:
- queued commands for Open, Read, Seek, playback start/pause, Adaptor activate/deactivate/reset, Stop, and Shutdown;
- at most one in-flight Read and no application-side frame FIFO;
- distinct NoFrameYet, EndOfStream, SourceLost, and failure handling;
- worker source-generation validation before frame processing;
- coalescing of Seek requests while a Read/Seek is in flight, with stale pre-seek Read results discarded;
- FrameManager conversion and Adaptor processing on the pipeline owner thread;
- queued value events to a presentation QObject, leaving image/widget rendering to the presentation side;
- source retirement only after the session reports confirmed worker shutdown; rejected/unconfirmed shutdown retains the session/controller state and reports failure.

`CaptureWorkerSession::shutdown` now permits a completion callback to attach to a shutdown already initiated internally, and reports a supervisor rejection rather than silently leaving the pipeline waiting. A generated-Recorded integration-test definition covers presentation-thread callback affinity, Open metadata, four ordered standardized frames, distinct EOF, and confirmed shutdown. CMake builds the pipeline as a separate module and places the worker executable beside that integration-test executable.

**Current boundary:** this is a committed pipeline foundation, not yet the production MainWindow migration. MainWindow still needs to create/move the pipeline to its dedicated QThread, route all three source types through tagged worker configurations, remove its direct source/session/FrameManager/AdaptorProcessor ownership, and consume queued events. No Configure, Build, CTest, GUI, hardware, package, hosted CI, or cloud validation was run for this checkpoint. The new integration test is a test definition only, not a passing test result. Tracking: `doc/DEVELOPMENT-BACKLOG.txt`, GH-01 through GH-04.



### 18.15 MainWindow pipeline integration — 2026-12-02

This section supersedes the earlier Section 18.14 statement that MainWindow had not yet been migrated. The source implementation for GH-02 and GH-03 is now committed on `develop`.

On Windows, MainWindow now creates `CapturePipeline`, moves it to a dedicated `QThread`, and communicates through queued pipeline commands and queued value events. The GUI side retains widget state, user interaction, current presentation-frame ownership, QImage/QPixmap conversion, and preview rendering. It no longer owns or directly invokes WebcamFrameSource, DirectFrameSource, RecordedFrameSource, CaptureWorkerSession, FrameManager, AdaptorForwardingGate, or AdaptorProcessor in the Windows path.

All three source types use the same tagged worker configuration:
- RecordedFile: UTF-8 file path and worker-managed range/seek/EOF.
- WebcamDevice: symbolic-link-first identity; index/backend are only a transient fallback.
- DirectWindow: HWND, PID, process creation FILETIME, and window-class snapshot; the worker adapter revalidates the snapshot before capture.

The pipeline owns source/session operations, FrameManager normalization, Adaptor forwarding and processing, playback scheduling, and retirement. The GUI acknowledges each presented frame before another Read is issued, bounding frame delivery to one outstanding presentation frame and avoiding an unbounded GUI frame queue. Seek requests are coalesced behind active Read/Seek work; superseded pre-seek Read results are discarded. Source switches retire/reap the previous worker before the next worker is opened. No in-process fallback, automatic restart, shared-memory transport, or hard-real-time claim is introduced.

Shutdown is asynchronous. MainWindow does not synchronously wait on the GUI thread. If the worker supervisor cannot confirm process termination, the pipeline retains session/controller state, rejects new source activation, and reports the lockout. Adaptor deactivation remains available so the user can leave the forwarding state inactive, but the application does not pretend the worker was reaped.

A generated-Recorded integration-test definition now exercises callback thread affinity, Open metadata, four ordered standardized frames with presentation acknowledgements, EOF, and confirmed worker shutdown. Additional deterministic switching, concurrency, seek-coalescing, and failure-recovery tests remain tracked under GH-04.

**Validation boundary:** source and CMake structure were statically inspected only. No Configure, Debug/Release Build, CTest, GUI, hardware, package, hosted CI, or cloud validation was run for this checkpoint. The integration test is defined but not executed. Webcam device discovery and Direct window enumeration remain UI-side metadata queries; actual source capture, frame normalization, and Adaptor processing are on the pipeline/worker path. Tracking: `doc/DEVELOPMENT-BACKLOG.txt`, GH-01 through GH-05.


## 18.16 Pipeline scheduling tests and source-session provenance — 2026-12-03

Five Windows CapturePipeline integration targets are now registered:
- The base integration target verifies generated Recorded Open metadata, four ordered frames, explicit presentation acknowledgements, callback affinity, EOF, and confirmed shutdown.
- The lifecycle target verifies A→B switching, source retirement/Stop ordering, latest-target Seek coalescing behind an in-flight Read, invalid-source error and retirement, recovery to a valid source, stale-epoch event rejection, and sourceGeneration/sourceSessionId consistency across the source transition.
- The scheduling target verifies Pause/Resume, a paused interval with no additional frame presentation, repeated queued Read requests without duplicate frame delivery, ordered completion, EOF, and confirmed shutdown.
- CapturePipelineFailureInjectionTests uses a fake CaptureWorkerSession to return SourceLost and an unconfirmed-shutdown outcome; it verifies that the pipeline retains the session, locks source replacement, and does not invoke the session factory a second time. This is a pipeline-level fault-injection test, not a real child-process crash/reap test.
- CapturePipelineNoFrameYetIntegrationTests injects a live session that repeatedly returns NoFrameYet and verifies that pipeline-thread timer polling continues without publishing EndOfStream or SourceLost.

The common SourceDescriptor contract now carries optional worker sourceGeneration and pipeline sourceSessionId, while stable sourceId remains a separate provider identity. CapturePipeline stamps the session ID from its source epoch and worker generation. FrameNormalizer copies the identity into CoordinateTransformV1, NormalizedFrame validation rejects provenance mismatch, and AdaptorProcessor resets its temporal stream when a new worker session opens even if sourceId is unchanged. No source geometry revision is fabricated.

Supervisor-level real-process fault cases are now committed on develop commit `8a915afb9f293eba2c6ba3a122ada088fe04dbd5` but remain unexecuted. `CaptureWorkerFaultChild` can close its idle named-pipe endpoint while staying alive, and can terminate itself abruptly after receiving an outstanding request. `CaptureProcessSupervisorUnitTests` retains an independent process handle, verifies OS process signaling after the supervisor reports confirmed reaping, and checks expected exit codes for the clean-disconnect, supervisor-termination, and abrupt-exit paths. The test-only endpoint-close seam refuses to close an endpoint while I/O is pending. These deterministic cases do not simulate an unhandled access violation or prove that OS termination cannot fail. The separate `CapturePipelineFailureInjectionTests` still uses a fake session to verify pipeline SourceLost/unconfirmed-shutdown lockout; the production default still creates the real CaptureWorkerSession. Live NoFrameYet polling is also a fake-session test, and real Webcam lifecycle validation remains owner-run.

Validation boundary: all additions are source and test definitions only. No CMake Configure, Debug/Release Build, CTest, GUI, physical Webcam, Direct HWND, package, hosted CI, or cloud validation was performed by the assistant. The owner must run consolidated Windows validation before acceptance.


### 18.17 Lifecycle Seek fixture-boundary correction — 2026-12-03

The Project Owner's local Windows Debug run found that the lifecycle integration test's final coalesced Seek target (250 ms) was outside its generated three-frame, 10 FPS fixture. The fixture contains frames at 0, 100, and 200 ms; the production seek logic rounds upward to the next frame, so 250 ms selected a nonexistent fourth frame and the worker correctly reported EOF. Diagnostic output showed the event belonged to source B in ReadingB, with event and expected epoch both 2; this was not a stale event or a production Seek failure.

The test now requests 150 ms as the final coalesced target and checks for a 150 ms SeekCompleted event. Commit: 4286b593b2eccc059c58056ce62bab315c371092. This changes only the test fixture's requested target and assertion; no production code or public contract changed.

Validation: the pre-correction local Debug suite was reported as 40/41, and the focused pre-correction lifecycle test failed with the diagnostic above. The correction has not yet been pulled, rebuilt, or executed on Windows. The five pipeline integration targets and real-process fault-injection tests remain subject to consolidated owner validation; no post-correction pass is claimed.


### 18.18 Owner-reported corrected Windows Debug validation — 2026-12-03

On develop commit `9c303b4ff8255711873dff1ba34bdfb810384608`, the Project Owner reported successful Configure, a successful build of `CapturePipelineLifecycleIntegrationTests`, and a passing focused Lifecycle CTest (`A=1, B=1, recovery=3`). The subsequent unfiltered Debug CTest run passed **41/41, zero failures, in 20 seconds**. This includes all five registered CapturePipeline integration tests and the registered worker-process / process-supervisor tests, including the deterministic live-child pipe-loss and abrupt-exit cases.

This closes the corrected Lifecycle EOF failure for the reported Debug run. The 150 ms Seek fixture correction changes test input/assertion only; no production Seek behavior changed.

**Acceptance boundary:** the post-configure build explicitly reported was the Lifecycle target, not a full all-target Debug Build. Release Build/CTest, standalone GUI workflows, physical Webcam and Direct HWND validation, package acceptance, and hosted CI remain pending. The current process-fault tests do not establish behavior for an unhandled access violation or a failed OS termination/reap operation. Backend-specific cancellation and maximum-blocking qualification remains separate under ENG-R22. See backlog GH-04 / ENG-R26-PI and documents 01 Section 67, 07 Section 22, and 10 Section 26.61.

### 18.19 Owner-reported Release crash checkpoint — 2026-12-03

The Project Owner reports a successful all-target Windows Release Build and Release CTest 39/41. `CapturePipelineFailureInjectionTests` and `AdaptorProcessorUnitTests` terminate with `SEGFAULT`. The Adaptor test's direct exit code is `0xC0000005`; Windows Error 1000 records offset `0x2793`, whose disassembly reads heap allocation metadata during MSVC deallocation. This does not yet identify the corrupting operation or establish that both tests share one cause. Release acceptance remains open pending symbolized Page Heap/debugger diagnosis. See GH-04 and documents 01 Section 68, 07 Section 23, and 10 Section 26.62.

### 18.20 Owner-reported Release retest after diagnostic-symbol rebuild — 2026-12-03

After the 39/41 Release checkpoint in Section 18.19, the Project Owner enabled `ROD_ENABLE_RELEASE_DIAGNOSTIC_SYMBOLS` in the existing Windows build tree and rebuilt the six targeted Release test executables, producing PDBs. Selected integration tests were run in VS Code with symbols loaded. The owner reports the integration CTest group passing 6/6 (8.13 seconds) and the full unfiltered Release CTest suite passing 41/41 with zero failures (19.86 seconds).

The previously failing `CapturePipelineFailureInjectionTests` and `AdaptorProcessorUnitTests` were not reproduced as failures. This is a passing retest, not a root-cause diagnosis: no production fix was made for this diagnostic step, Page Heap was not run, and the original intermittent failures remain unexplained. A full all-target Release rebuild after enabling diagnostic symbols is not claimed. GUI/physical-device/package acceptance and ENG-R22 backend cancellation/maximum-blocking qualification remain open. This is Project Owner-reported local Windows evidence; the assistant did not execute the validation. See documents 01 Section 69, 07 Section 24, 10 Section 26.63, and GH-04 / ENG-R26-PI.


### 18.21 Static process-lifecycle, ENG-R22, and ENG-R28 review — 2026-12-03

The current develop source was inspected for pipeline ownership, process-supervisor teardown, failure-injection coverage, backend cancellation boundaries, and coordinate-transform provenance.

**Process lifecycle:** CapturePipeline serializes operations on its owner thread and uses queued presentation callbacks. It allows one in-flight Read and one outstanding presentation acknowledgement. An unconfirmed worker shutdown retains the session and prevents source replacement. CaptureProcessSupervisor retains process/pipe state when termination or I/O completion is unconfirmed; its destructor intentionally releases the implementation owner rather than destroying potentially live OVERLAPPED storage. WindowsWorkerProcess uses Job Object/process termination followed by a bounded wait; inability to confirm wait or exit status marks the process Unreaped. These observations describe fail-closed behavior, not guaranteed termination or a recovery path for every unreaped state.

**Failure injection:** current real-process tests cover clean disconnect, live-child pipe loss, abrupt child exit, request deadline, and malformed IPC. They do not cover an unhandled access violation or injected failure of OS termination/reap APIs. The process APIs are direct Win32 calls with no current injectable seam. A child-only unhandled-exception mode appears feasible if crash-dialog UI is suppressed and the parent verifies the exit status. A termination/reap failure seam requires explicit lifetime and cleanup design so it cannot destroy handles or OVERLAPPED storage while the child/I/O may still be active, and cannot leave an uncontrolled child. Neither test extension has been implemented.

**ENG-R22:** the asynchronous controller provides process-level startup/request/graceful-shutdown/termination deadlines, but those do not qualify backend-specific cooperative cancellation or maximum blocking for Open/Read/Seek/Close/Flush. Per-source behavior and real-device responsiveness remain open.

**ENG-R28:** current transform provenance carries source ID, frame sequence, worker generation, and pipeline session ID. The actual transform remains normalized-frame pixels to standardized-source-frame pixels. Source-geometry revision and source-client/window/desktop stages remain absent until exact accepted per-frame geometry is available. Do not infer desktop mapping from HWND identity or frame dimensions; move/resize/DPI/monitor and stale-geometry validation remain open.

The next owner-run validation is one pass: Configure only if required; full all-target Debug Build; full all-target Release Build with diagnostic symbols enabled; then standalone Release GUI validation for Recorded, Webcam, Direct valid-HWND capture, source switching, responsiveness, and shutdown. Debug and Release CTest 41/41 remain the current owner-reported evidence and are not to be repeated without a source/build change or a diagnostic reason. This static review did not execute Build, CTest, GUI, hardware, Page Heap, package, or CI. See backlog GH-04 and documents 01 Section 70, 07 Section 25, and 10 Section 26.64.


### 18.22 Owner-reported full Build and standalone GUI acceptance — 2026-12-03

The Project Owner reports successful full all-target Debug and Release Builds (both exit code 0), with `ROD_ENABLE_RELEASE_DIAGNOSTIC_SYMBOLS=ON` in the Release build cache. The existing owner-reported Debug and Release CTest results remain 41/41 PASS (Release integration 6/6); they were not repeated during this cycle.

The standalone Release application launched from the packaged `build-package\Release` directory. The owner confirms that the window rendered normally, remained responsive, and closed normally. Recorded Open/Play/Pause/Seek/EOF/Replay completed correctly. Webcam and Direct source workflows were also fully tested by the owner and reported correct without error.

This closes the consolidated owner-run all-target Build and basic standalone GUI/source workflow gate for the current Windows environment. It does not prove that the previous session is retired before a replacement during source switching, backend-specific Open/Read/Seek/Close/Flush cancellation or maximum-blocking, or clean-machine deployment. The process-fault tests still lack an unhandled worker access-violation case and deterministic OS termination/reap API-failure coverage. ENG-R28 geometry/transform acceptance and the remaining ENG-R18 lifecycle matrix also remain open. These are Project Owner-reported local results; no assistant-run validation or independent review is claimed.

### 18.23 Static lifecycle review and worker access-violation test definition — 2026-12-03

A follow-up read-only review of the current `develop` implementation traced the CapturePipeline replacement path through `CaptureWorkerSession`, `CaptureProcessAsyncController`, and `CaptureProcessSupervisor`.

**Source replacement ordering:** `CapturePipeline::openOnThread` stores the pending replacement and requests retirement of the current session. `CaptureWorkerSession::continueShutdown` does not report successful completion until the async controller reports `CaptureProcessSupervisorState::Stopped`; that state is reached after the supervisor has confirmed process exit. Only then does `CapturePipeline::completeRetirement` reset the old session and start the pending replacement. An unconfirmed termination reports failure, retains the session/controller state, and locks source replacement. The lifecycle integration test covers A→B and distinct session identity/provenance, but does not independently observe the old worker PID becoming signaled before the new worker is launched. The code path is serialized; a PID-level assertion would make that ordering evidence more direct.

**Unhandled worker exception test:** `CaptureWorkerFaultChild` now has a child-only `unhandled-access-violation` mode. It suppresses interactive Windows crash dialogs, waits until the parent sends a request, then raises an unhandled `EXCEPTION_ACCESS_VIOLATION`. `CaptureProcessSupervisorTests` invokes that mode, expects the Windows exception exit code, and reuses the independent process-handle signal check. The change is committed in source, but it has not been built or executed; it remains test-defined evidence only.

**Termination/reap injection:** `WindowsWorkerProcess` still calls `TerminateJobObject`, `TerminateProcess`, `WaitForSingleObject`, and `GetExitCodeProcess` directly. No process-API injection seam was added. A safe test seam must retain the process/Job Object and pipe state, plus any pending event/`OVERLAPPED`/buffer storage, until actual completion is confirmed; it also needs deterministic external cleanup for a child intentionally left alive by a failed-termination test. This remains a separate design item. The static review also noted that `WindowsNamedPipe::closeAfterPeerExit` does not branch on the return value of its final infinite event wait before clearing inline operation storage. The normal contract requires a confirmed peer exit and valid owned event; if a wait failure is to be injected, storage ownership must first be made independently retainable. No speculative lifetime patch was made.

**ENG-R22 backend boundary:** `InputSourceWorker` invokes source `open()`, `read()`, and `close()` synchronously in its request loop. Parent request/termination deadlines can escalate to child-process termination, but do not establish cooperative cancellation or a backend stop-to-return bound. Recorded uses synchronous OpenCV VideoCapture operations; Webcam's Media Foundation path uses asynchronous ReadSample but its Flush/failed-Flush teardown waits for callback quiescence without a source-level deadline, while its OpenCV fallback is synchronous; Direct uses synchronous Windows Graphics Capture/WinRT/D3D operations such as `TryGetNextFrame` and close. No concrete backend currently supplies a qualified per-operation `SourceLifecycleContract`. These backends remain unqualified for ENG-R22; process isolation is containment, not a hard-real-time guarantee.

**ENG-R28 geometry boundary:** `CoordinateTransformV1` defines the supported coordinate spaces and an optional `sourceGeometryRevision`, but the produced transform currently records only the normalized-frame-to-standardized-source-frame affine stage plus source/session/frame provenance. `SourceDescriptor` carries no exact per-frame geometry snapshot. Source-client/window/desktop transform composition, geometry revision changes, and stale-result rejection against move/resize/DPI/monitor changes remain unimplemented; do not infer them from HWND or frame dimensions.

No Build, CTest, GUI, hardware, Page Heap, package, or CI execution was performed for this review. The new access-violation test is not yet validated. See ENG-R22/ENG-R28 and GH-AUTO-01–GH-AUTO-10 in the central backlog.
 
### 18.24 Test-only process API fault injection and recovery tests — 2026-12-03

A narrowly scoped test seam is now implemented in `WindowsWorkerProcess` for `TerminateJobObject`, `TerminateProcess`, `WaitForSingleObject`, and `GetExitCodeProcess`.

- The seam is compiled only when `CAPTUREIPC_ENABLE_TEST_HOOKS` is enabled. Its callbacks and context are attached to an individual `WindowsWorkerProcess` instance; a null hook preserves direct native Win32 behavior.
- The termination-failure scenario launches a real contained child, injects denial from both termination APIs and a wait timeout, and verifies that the process wrapper remains `Unreaped`. It then disables fault injection, calls the real Win32 APIs, and requires confirmed process exit/reap before the test continues.
- The exit-code scenario launches a real short-lived child, injects a `GetExitCodeProcess` failure after the process is signaled, verifies that process handles remain retained in `Unreaped`, then restores the real query and verifies the expected exit code and confirmed reap.
- The tests do not intentionally leave a child alive at test completion. This seam tests process-wrapper failure handling and recovery; it does not simulate a permanently unreapable OS process or claim that all kernel failure modes are reproducible.
- Production builds without test hooks continue to call the native Win32 APIs directly. No public runtime behavior or process lifecycle policy is intentionally changed.
- The separate `WindowsNamedPipe::closeAfterPeerExit` final-event-wait result/lifetime edge remains unresolved. It is not safe to treat the process API seam as coverage for that issue: a failed event wait would require pending-I/O storage to remain independently alive beyond the pipe object's lifetime.

The new process API fault-injection tests and the previously added unhandled Access Violation test are **defined in source but not built or executed**. No Build, CTest, GUI, hardware, Page Heap, package, or CI execution was performed. See central backlog GH-AUTO-05/GH-AUTO-17 and checkpoint CP-09.


### 18.25 Owner-reported Release process-fault test execution — 2026-12-03

On local Windows at develop commit `6741d78dfbe9aae70a1f26b23cd09ca2918514e8`, the Project Owner reports a successful full all-target Release Build and full Release CTest **41/41 PASS** (zero failures, 20.64 seconds). The focused CaptureWorker group passed 4/4.

The run executed the newly added tests through their registered parent targets:

- `CaptureWorkerProcessUnitTests` (CTest #17) passed, including both real-child API fault/recovery cases: termination denial plus wait timeout followed by restored native termination/reap; and exit-code query failure after process signal followed by restored native query/reap.
- `CaptureProcessSupervisorUnitTests` (CTest #19) passed, including the child-only unhandled `EXCEPTION_ACCESS_VIOLATION` scenario and independent process-handle signal verification.

The AV scenario is not a separate CTest registration; it ran as part of the supervisor target in the full suite. These are Project Owner-reported local Windows results, not assistant-executed validation.

**Disposition:** the AV and process-wrapper API fault/recovery tests are no longer merely source-defined; they have been built and executed successfully in this owner-reported Release run. This does not cover every kernel failure mode or a permanently unreapable process. The separate `WindowsNamedPipe::closeAfterPeerExit` final-event-wait/lifetime edge remains unresolved.

The next owner-run acceptance is the standalone Release GUI lifecycle matrix under ENG-R18: Recorded↔Webcam↔Direct source switching, Direct A→B, Stop/Restart, Pause/Resume, Reset, repeated Adaptor activation/deactivation, responsiveness, and shutdown. A sampled process list does not prove PID retirement ordering; a direct old-worker-exit-before-new-worker-start assertion remains a separate test-strengthening item. ENG-R22 backend cancellation/maximum-blocking and ENG-R28 geometry/transform acceptance remain open. See backlog ENG-R18 and ENG-R26-PI.


### 18.26 Owner-reported ENG-R18 GUI lifecycle acceptance closeout — 2026-12-03

The Project Owner reports that the complete standalone Release GUI lifecycle matrix passed on the local Windows environment:

- Recorded → Webcam → Direct → Recorded source switching.
- Direct window A → Direct window B.
- Stop → Restart and Pause → Resume.
- Reset.
- Repeated Adaptor activation/deactivation.
- UI responsiveness and normal application shutdown.

This is manual owner-reported GUI evidence; the assistant did not launch the application, run GUI/hardware checks, or perform an independent QA review. The package corresponds to the previously recorded application source snapshot `6741d78dfbe9aae70a1f26b23cd09ca2918514e8`.

**Disposition:** ENG-R18 is closed for the listed manual GUI acceptance scenarios. The implementation serializes source replacement after confirmed worker retirement, and the A→B lifecycle integration test covers session identity/provenance. A process-list snapshot does not prove PID-level ordering; a deterministic assertion that the old worker process handle is signaled before the replacement worker is created remains a separate test-strengthening item under ENG-R26-PI. It does not block this manual GUI closeout.

The separate `WindowsNamedPipe::closeAfterPeerExit` final-event-wait/pending-I/O lifetime edge remains unresolved. ENG-R22 backend cancellation/maximum-blocking, ENG-R21 performance/memory, ENG-R27 rate policy, ENG-R28 geometry/transform, and clean-machine package acceptance remain separate workstreams. No hosted CI or additional cloud validation is authorized by this closeout.


### 18.27 Deterministic worker PID ordering and pending named-pipe I/O lifetime hardening — 2026-12-03

**Worker PID ordering:** the pipeline Opened event now exposes the actual child PID through CaptureWorkerSession and CaptureProcessAsyncController. The lifecycle integration test opens an independent process handle for worker A and retains it across the A→B switch. The second per-instance SessionFactory invocation checks that A's process handle is signaled before returning the new B session. Because beginPendingOpen invokes startAndOpen only after the factory returns, this establishes the required old-process-signaled-before-new-worker-creation ordering at the test boundary.

**Pending named-pipe I/O:** the active overlapped operation now uses a heap-stable record containing its OVERLAPPED, event, I/O buffer, and pipe-handle reference. closeAfterPeerExit cancels the operation and checks the final infinite event wait. A non-WAIT_OBJECT_0 result leaves the endpoint faulted and all pending storage intact. CaptureProcessSupervisor propagates unconfirmed I/O completion as Unreaped, preventing a false Stopped result even after process exit has been confirmed. If object destruction occurs while completion remains unconfirmed, the pending allocation and associated handles are intentionally quarantined until the parent application exits instead of being freed while the OS may still reference them.

The new Windows test injects a single WAIT_FAILED on the final event wait after peer exit, verifies that pending state remains retained, then restores the native wait and confirms cleanup. The lifecycle integration test adds the direct PID/process-handle ordering assertion.

**Validation boundary:** these are source/test definitions and static implementation evidence only. No Configure, Build, CTest, GUI, hardware, package, Page Heap, hosted CI, or cloud validation was run for this checkpoint. The process-lifetime quarantine is an explicit fail-safe tradeoff for permanently unconfirmed completion; it may retain one operation's storage and handles until application exit.

### 18.28 Owner-reported Windows validation and ENG-R26-PI closeout — 2026-12-03

**Owner-reported Windows validation (2026-12-03; develop source commit b02ee21fbb3c7d57eb1c3d282cf473ca3efcec97):** the full all-target Debug Build and full all-target Release Build both completed successfully. The focused CTest set passed in Debug (3/3) and Release (3/3), for six successful test executions across the two configurations:
- `CapturePipelineLifecycleIntegrationTests`
- `CaptureWorkerProcessUnitTests`
- `CaptureProcessSupervisorUnitTests`

The focused tests exercise the deterministic old-worker-process-handle-signaled-before-new-session-construction assertion, final named-pipe event-wait `WAIT_FAILED` retention/recovery, process API failure/recovery, and the worker access-violation supervisor scenario within their respective targets. This is **manual validation reported by the Project Owner**, not assistant-executed validation, hosted CI, or an independent QA review. The evidence is limited to the named focused CTest targets; it is not a claim that the full CTest suite was rerun for this commit.

The lifecycle integration assertion now has owner-run Debug and Release execution evidence: worker A's process handle is signaled before replacement session B is constructed. The pending-I/O test also has owner-run execution evidence for the injected final-wait failure, retained/faulted state, restored native wait, and successful cleanup. The process API failure/recovery and access-violation cases remain covered by their respective focused test targets in this run.

**Disposition — ENG-R26-PI: COMPLETED (2026-12-03).** The final PID-ordering assertion and pending named-pipe I/O lifetime correction are implemented and have passed the owner-run Windows Debug/Release all-target Builds and focused Debug/Release CTest validation recorded above.

The fail-safe process-lifetime quarantine remains intentional if completion is permanently unconfirmed. This does not imply a guarantee that every OS failure can be recovered. Backend-specific cancellation/maximum-blocking (ENG-R22), performance/memory (ENG-R21), geometry/transform (ENG-R28), and clean-machine package acceptance remain outside this closeout. No hosted CI or hard-real-time guarantee is claimed.

### 18.29 CapturePipeline pending Seek after in-flight EOF correction — 2026-12-04

A static review of the current develop pipeline completion path found a deterministic scheduling defect. When a Seek arrived while a Read was already in flight, pendingSeek_ correctly retained/coalesced the latest target and dispatchPendingSeek() deferred while readPending_ was true. However, the Read completion callback dispatched that pending Seek only when outcome.succeeded was true. The worker adapter represents EndOfStream as endOfStream=true with succeeded=false; consequently, an in-flight Read that reached EOF caused the pipeline to publish EndOfStream and stop playback without executing the already accepted pending Seek.

**Correction:** the completion callback now dispatches a pending Seek when the Read succeeded or completed with EndOfStream, provided the source was not reported lost. SourceLost and other Read errors retain their existing terminal/error handling. This preserves the ability to seek/replay when the final in-flight Read reaches EOF.

**Regression test:** CapturePipelinePendingSeekEofIntegrationTests injects a deterministic session, queues a Seek behind an in-flight Read, completes that Read with the same distinct EOF outcome used by CaptureWorkerSession::fromController, and asserts that the Seek target/range completes before any EndOfStream event. The target is registered in InputSource/CMakeLists.txt. It is source-defined only at this checkpoint; no Build or CTest execution is claimed.

This correction is a pipeline scheduling fix, not backend cancellation evidence. Direct WGC, OpenCV Recorded, and real Media Foundation operations remain unqualified for bounded Open/Read/Seek/Close/Flush. The Project Owner must run the new focused Windows target before its regression evidence is considered validated. See ENG-R22 and G3-02 in the central backlog.

## Repository-wide local working-copy path rule (effective 2026-12-04)

The Project Owner has designated exactly one authorized local working-copy root on the owner's computer:

\`C:\Users\ehsra\Documents\GitHub\Rod-of-Moses\`

All manual project work, source edits, repository-local documentation edits, Git operations, and local project commands that operate on the working copy must target this exact repository root (or paths beneath it). Do not use another clone, copied source tree, alternate checkout, Git worktree, mirror, or external directory as a project working root or editable source of truth. Do not manually edit generated copies or build-tree source snapshots.

This is a repository-wide operating constraint, not a statement that the assistant can inspect or control the owner's computer. The path is the required local location; it does not authorize moving, copying, deleting, or recreating any local files. If the repository is absent from this exact path, stop and ask the Project Owner rather than silently using or creating an alternate location.

Tool-managed build directories, caches, logs, reports, and generated source snapshots outside the repository root are not alternate working copies only when they are produced by the project's documented automation, remain generated artifacts, and are not manually edited or treated as the source of truth. Any command or automation that selects a repository root must verify this exact path before operating.


### 18.30 Owner-reported focused validation of pending Seek after in-flight EOF — 2026-12-04

The Project Owner completed the focused regression procedure on the local Windows environment after syncing develop and refreshing the existing persistent source snapshot from commit `1e538a9653b7e2a13609a582b6e8d26e9d1c51bf`.

- CMake Configure: PASS, 11.01 s, exit code 0.
- Debug target Build: PASS; output shows `CapturePipeline.cpp` and `CapturePipelinePendingSeekEofIntegrationTests.cpp` compiled and the test executable linked.
- Debug focused CTest: 1/1 PASS, 0.09 s.
- Release target Build: PASS; output shows the pipeline and regression-test sources compiled and the Release executable linked.
- Release focused CTest: 1/1 PASS, 0.08 s.

Only the named target was built and run; this is not a full-project CTest result. This is owner-reported local Windows evidence, not assistant-executed validation, hosted CI, GUI/device testing, or independent QA review.

**Disposition:** the pending-Seek-after-in-flight-EOF pipeline correction and its injected-session regression gate are owner-validated in Debug and Release. The test does not launch InputSourceWorker or exercise physical capture/decoder devices. ENG-R22 remains open for real Direct WGC, Recorded OpenCV, and Media Foundation Open/Read/Seek/Close/Flush cancellation, maximum observed blocking, teardown, and resource-lifetime qualification. Worker termination remains containment/escalation rather than proof of cooperative cancellation; no hard-real-time or numeric shutdown guarantee is claimed.


### 18.31 ENG-R28 Option C approval and projective camera geometry foundation — 2026-12-04

The Project Owner approved the general Option C architecture across Direct, Recorded, and Webcam. The owner explicitly noted that an oblique camera can make a planar rectangular target appear as a trapezoid or other quadrilateral in the captured image.

The Adaptor now contains a separate CoordinateTransformV2 primitive for 3×3 homographies. Its validity domain is a convex quadrilateral; rectangle mapping returns all four mapped corners rather than a bounding box. The primitive includes inverse mapping, optional source-geometry revision, and calibration ID/revision provenance. Existing affine V1 remains unchanged. A dedicated CTest target is registered and has passed owner-run focused Debug and Release validation (1/1 in each configuration) on develop commit `128fbd03a4bf7b7cf4ab7e475a0eae6109399479`; see Section 18.32.

This does not yet create a live source-geometry path. RawFrame/StandardFrame do not carry a per-frame geometry snapshot, the worker FrameDescriptor/IPC does not transport geometry, and Direct source client/window/desktop coordinates are not yet measured and composed. Recorded/Webcam calibration, transform-chain composition, DPI/monitor/window movement revisions, and stale-result rejection remain open.

A homography applies to a calibrated planar region only; it is not lens-distortion correction or a general mapping for non-planar scenes. No source-to-desktop mapping may be inferred from HWND identity or frame dimensions alone.

The owner-run focused Configure/Build/CTest evidence is recorded in Section 18.32. No full-suite CTest, all-target Build, GUI, physical camera/window, package, Page Heap, or hosted CI validation is claimed for this checkpoint. The next implementation phase is the per-frame geometry snapshot contract and its preservation through FrameCore and worker IPC, followed by authoritative Direct geometry and calibrated Webcam/Recorded stages.

### 18.32 Owner-reported Debug/Release validation of the ENG-R28 projective primitive — 2026-12-04

The Project Owner validated `ProjectiveCoordinateTransformTests` against the source snapshot configured from develop commit `128fbd03a4bf7b7cf4ab7e475a0eae6109399479`. Configure passed (Schema v2 report `20261204-145718-8e5978974893431d96744b0edce70b3c`, exit code 0).

The first Debug focused CTest failed at `projective transform exposes a valid inverse`. The target Object file was older than the source-snapshot header and MSBuild did not recompile the test source. The owner removed only the Debug target's `*.obj` and `*.tlog` files, rebuilt the target, and confirmed that both `ProjectiveCoordinateTransformTests.cpp` and `mocs_compilation_Debug.cpp` were compiled. Debug CTest then passed 1/1 in 0.10 seconds. The Release Build visibly compiled `ProjectiveCoordinateTransformTests.cpp` and `mocs_compilation_Release.cpp`; Release CTest passed 1/1 in 0.09 seconds.

This is Project-Owner-reported local Windows evidence, not assistant-executed validation, hosted CI, or independent QA review. The stale-object diagnosis is supported by the observed timestamps and successful forced recompilation; no production-code change was made for the initial failure. Only the focused primitive target was tested. No full CTest suite, all-target Build, GUI, physical camera/window geometry, DPI/monitor changes, calibration, package, Page Heap, or CI result is implied.

**Disposition:** the projective mathematical primitive is owner-validated in Debug and Release. ENG-R28 remains OPEN because the primitive is not yet integrated into the live pipeline. Per-frame source geometry, FrameCore and worker IPC transport, authoritative Direct client/window/desktop geometry, Recorded/Webcam calibration, transform-chain composition, geometry revision handling, and stale-result rejection remain unimplemented. Real Windows geometry acceptance remains G3-04.

### 18.33 ENG-R28 owner clarification — Webcam-only image rectification and common Adaptor output — 2026-12-04

The Project Owner clarified that ENG-R28 must ultimately deliver a rectangular image, not only a coordinate transform, and that Adaptor is the source-neutral preparation boundary for the downstream algorithm path.

- **Direct and Recorded:** their incoming images are already rectangular. They bypass the new projective image-rectification operation but continue through ordinary Adaptor profile preparation.
- **Webcam:** when a planar rectangular target is viewed obliquely, the user manually selects its four corners in the captured frame. The first implementation does not attempt automatic corner detection. Adaptor uses the homography to resample/warp the pixels into a rectangular raster.
- **Common downstream contract:** all three source paths produce the same `adaptor::NormalizedFrame` contract for the future AlgorithmManager. The manager must not contain source-specific branches or camera-correction logic. Preserve source/session/frame timing and geometry/calibration revision as metadata. Output width/height may differ; the sizing/aspect-ratio rule remains open.

The existing CoordinateTransformV2 is a point-mapping primitive and does not itself produce a warped image. Manual corner-selection UI, pixel resampling, calibration lifecycle, and live integration are not implemented. AlgorithmManager runtime wiring remains deferred. The broader SourceGeometrySnapshot, FrameCore/IPC propagation, transform composition, and stale-result work also remain open.

Homography is restricted to the selected planar region; it cannot recover occluded or out-of-frame pixels, correct lens distortion, or reconstruct a non-planar scene. This is an owner-approved requirement clarification, not an implementation or validation claim. See backlog G1-06 / G3-04 and documents 02 Section 33, 06 Section 20, and 10 Section 26.79.



### 18.34 Closeout boundary for ENG-R22-adjacent regressions — 2026-12-05

The pending-Seek-after-in-flight-EOF regression is **owner-validated and closed**: the Project Owner reports focused Debug CTest 1/1 and Release CTest 1/1 for `CapturePipelinePendingSeekEofIntegrationTests`. See Section 18.30 for the full execution details. The earlier Section 18.29 statement that validation was still pending is a historical checkpoint and is superseded by Section 18.30.

ENG-R26-PI is also **completed** as recorded in Section 18.28, including owner-reported Debug/Release focused validation of PID-ordering and pending-I/O lifetime regressions. These completed process-isolation and pipeline regression items are not part of the remaining ENG-R22 work list.

ENG-R22 remains open for real Direct, Recorded, and Webcam backend-specific cancellation, maximum observed blocking, teardown, and resource-lifetime qualification. Worker-process containment and injected-session tests do not establish cooperative backend cancellation or a hard-real-time guarantee.

### 18.35 G1-04 reconciliation — historical process-fault test status superseded — 2026-12-05

This note reconciles the historical status in Sections 18.16, 18.23, and 18.24; those sections remain accurate descriptions of what was known at their respective checkpoint dates, but their "not executed" statements are not the current status.

**Later owner-reported execution evidence:**
- Section 18.18 records the full unfiltered Debug CTest suite passing 41/41 on develop commit `9c303b4ff8255711873dff1ba34bdfb810384608`, including the registered CapturePipeline integration and worker-process/supervisor test targets.
- Section 18.20 records the full unfiltered Release CTest suite passing 41/41 on the later owner-reported retest, with the earlier Release failures not reproduced.
- Section 18.25 records owner-reported full Release Build and CTest 41/41 on `6741d78dfbe9aae70a1f26b23cd09ca2918514e8`, including the child-only unhandled access-violation scenario and process API termination/wait/exit-code failure-recovery tests.
- Section 18.28 records the later ENG-R26-PI closeout on `b02ee21fbb3c7d57eb1c3d282cf473ca3efcec97`: owner-reported all-target Debug and Release Builds passed, and the focused Lifecycle, WorkerProcess, and ProcessSupervisor CTest targets passed 3/3 in each configuration. This includes PID-ordering, pending named-pipe I/O lifetime recovery, process API failure/recovery, and worker access-violation coverage.

**Current disposition:** ENG-R26-PI is COMPLETED. Do not reopen or duplicate its process-fault, PID-ordering, or pending-I/O lifetime work under ENG-R22. These results remain Project Owner-reported local Windows evidence, not assistant-executed tests, hosted CI, or independent QA. They do not prove every possible OS/kernel failure mode or a permanently unreapable process.

**ENG-R22 remains separate and open:** Direct/WGC, Recorded/OpenCV, and Webcam/Media Foundation (plus the fallback if supported) still require real-backend cancellation, teardown, resource-lifetime, and maximum-blocking qualification. Process containment and the completed process-fault tests do not establish cooperative cancellation inside those backends. No hard-real-time or numeric shutdown bound is claimed.


### 18.36 ENG-R22 owner-run normal backend GUI/device scenarios — 2026-12-05

**Test baseline:** standalone Release package built from `develop` source commit `d752b628a65ab90187b5c3790cf92d2b0399d5c3`; owner-reported local Configure, Debug/Release Build, and Debug/Release CTest results are in document 07 Section 40. Detailed scenario/evidence matrix is in `doc/work-logs/ENG-R22-work-log.txt`, Section 5.12.

- **Direct/WGC:** selected-window capture, resize (including application-initiated resize), minimize/restore, target close, active-capture Stop/Restart, and source switching reported PASS.
- **Recorded/OpenCV:** real-file frame playback/read, forward/backward Seek, EOF, replay, and Stop during playback reported PASS.
- **Webcam/MF:** the laptop camera and a separately discovered mobile camera both delivered frames. Sustained capture and physical disconnect/reconnect/recovery reported PASS, as did ordinary Stop/Restart and source switching.
- **Backend selection:** current Windows discovery returns Media Foundation camera entries carrying non-empty symbolic links. The selected link is sent to the worker, and `WebcamCapture::open(CameraInfo)` chooses `WindowsCapture` for that non-empty link without silently falling back to OpenCV. The two tested Windows UI devices therefore exercised Media Foundation. The separate OpenCV fallback path was not exercised and remains unqualified; its supported deployment status is not established.

**Evidence class and limits:** Project Owner-reported local GUI/physical-device observations, not assistant-executed validation, independent QA, or hosted CI. These scenarios demonstrate normal acquisition, ordinary lifecycle, and recovery. The GUI did not expose or measure backend Open/Read/Seek/Close/Flush sub-operation timing, a blocked backend call's cancellation, pending ReadSample/Flush acknowledgement ordering, callback quiescence, COM/MF or WGC resource retirement, worker exit/reap, or stop-to-return duration. No defensible maximum blocking value can be derived from these observations.

**Disposition:** normal Batch A GUI/device scenarios pass. This does not change the process-isolation architecture or qualify any backend for bounded lifecycle. Direct/WGC, Recorded/OpenCV, and Webcam/Media Foundation remain Containment-only and not Bounded-qualified. Webcam OpenCV fallback remains a separate unresolved support/qualification question. ENG-R22 remains open under the central backlog.


### 18.37 ENG-R22 / DS-01 first implementation slice — historical checkpoint, superseded by Section 18.38 (2026-12-05)

The Project Owner explicitly approved the shared FrameCore diagnostics contract and matched worker protocol 1.3 implementation.

The first source slice adds the bounded QPC-based FrameCore collector, strict 1.3 handshake and bounded snapshot codec, worker Open/Read/Seek/Close timing, opt-in snapshot request/final ShutdownResult, and parent pipe send/receive plus forced termination/reap/pipe-completion observations. The asynchronous controller can request a snapshot and return worker/parent snapshots.

Diagnostics are disabled by default; set ROD_CAPTURE_DIAGNOSTICS=1 before launching the parent process. The worker serves snapshot requests only between synchronous source commands. If a backend call blocks and the worker is terminated, no final child snapshot is expected; parent observations remain distinct.

This checkpoint is partial. Direct/WGC stage counters are not yet transported; Recorded/OpenCV-specific range/release metrics remain; Media Foundation ReadSample/Flush/OnFlush/pending-read/callback-quiescence/COM release metrics remain; full parent pipeline/GUI milestones, JSON report output, and complete tests remain. The Webcam OpenCV fallback is represented separately as OpenCV when selected but its deployment support/qualification is not decided.

No cancellation/admission behavior changed. No Build, CTest, Actions, GUI, hardware, package, or profiling run has been performed. All active backends remain Containment-only / not Bounded-qualified; ENG-R22 remains open.


## 18.38. DS-01 typed diagnostics and protocol 1.3 implementation (2026-12-05)

The approved implementation adds a bounded FrameCore collector and a protocol 1.3 DiagnosticsSnapshot/ShutdownResult path. The collector keeps a 256-entry lifecycle ring, monotonic cursor, dropped-record count, operation aggregates, and per-stage aggregates. High-frequency Read and MF callback events update atomic aggregates only; they do not create per-frame records.

The worker supplies request/source-generation context to each source and records top-level Open/Read/Seek/Close. Backend providers record Direct/WGC Map/Unmap/CopyResource/frame-pool/session stages; Recorded/OpenCV Open/Read/Seek/range/release; Webcam/MF Source Reader creation, media-type negotiation, ReadSample submission/callback delay, pending-read completion, Flush/OnFlush delay, callback quiescence, device events, and COM release. Webcam/OpenCV fallback is independently identified and instrumented.

The parent records pipe/request/deadline/shutdown/termination/reap/pipe-completion milestones. CapturePipeline records Stop intent, source-retirement request, retirement completion, and GUI event delivery. When `ROD_CAPTURE_DIAGNOSTICS=1` is set before launching the app, worker/parent/pipeline snapshots are written as a privacy-safe atomic local JSON report under AppLocalDataLocation/diagnostics (160 KiB cap). Default behavior remains diagnostics-off.

No source cancellation, admission, timeout, or ownership semantics changed. These diagnostics are observational and do not qualify any backend as bounded. All three active backends remain Containment-only; Webcam OpenCV fallback remains separately unqualified. Implementation and focused test definitions are committed as `35b95ae08339c01e186608e4a608ef7f1a6afe36`; all 34 changed files were read back. Compilation, CTest, hosted Actions, GUI/device runs, and overhead measurements are pending.

# Process Isolation Architecture for Capture Sources

**Status:** Owner-approved engineering direction; Recorded worker, protocol v1.1/schema v2 metadata and Seek, and Qt asynchronous supervisor adapter owner-validated on develop commit 8072df69; Phase 2B MainWindow integration remains pending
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

### Phase 2B — Recorded worker application integration (owner-authorized 2026-12-02)

Integrate the existing CaptureProcessAsyncController into InputSourceApp for Recorded files only. MainWindow remains the QObject/UI owner; all worker process and pipe operations stay on the controller's LifecycleTaskRunner lane. The UI may submit at most one source operation at a time and must never block waiting for a worker completion. Start the colocated InputSourceWorker, Open the selected UTF-8 path, issue one Read at a time, and schedule the next Read only after the previous completion. Reconstruct a bounded owned BGR24 frame from the validated descriptor/payload, then pass it through the existing FrameManager and the existing showFrame/Adaptor forwarding path on the GUI thread. Never pass a view into a response buffer beyond its owning result lifetime.

The integration must preserve the existing Recorded user-visible contract: load/pause/play/stop, half-open selected ranges, seek and timeline preview, source frame numbering, media timestamps, and EOF behavior. The protocol/controller prerequisite is now implemented in source: schema v2 Open carries the half-open range, OpenResult returns validated media metadata, and asynchronous Seek applies a validated target/range. The Recorded worker preserves monotonic IPC sequence while reporting the actual zero-based decoded source frame index. These changes are not yet owner-build/test validated and do not yet integrate the controller into MainWindow or prove playback behavior end-to-end. Keep the existing in-process path available behind an explicit development fallback until owner-run acceptance passes; do not silently fall back after worker failure. A worker/protocol/timeout failure stops the worker-backed session, invalidates its generation, preserves already accepted Adaptor data, and presents a clear error. Close and Shutdown are serialized and asynchronous; controller destruction is permitted only after accepted work has completed and the worker is confirmed stopped/reaped.

Use a bounded one-frame in-flight policy for the first UI integration: no overlapping Reads and no unbounded frame queue. Pause stops scheduling new Reads; an in-flight Read may complete and be discarded or retained as the single latest frame according to a documented deterministic rule. A stale completion from a replaced/closed source generation must not update preview or Adaptor. Do not move AdaptorProcessor or GUI presentation off the GUI thread in this phase; only worker lifecycle and frame acquisition/IPC are moved off it. Add integration tests for Open/Read/Seek/Close/Shutdown, range boundaries, EOF, worker failure/timeout, stale-generation suppression, one-in-flight backpressure, GUI event-loop responsiveness, frame conversion, and Adaptor forwarding compatibility. Webcam, Direct, shared memory, multi-frame queues, and broad GUI redesign are out of scope.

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

MainWindow still constructs and owns DirectFrameSource, RecordedFrameSource, and WebcamFrameSource in-process. The ProcessIsolation module contains the versioned message/frame codec, versioned UTF-8 Recorded-file configuration, Recorded-only Source Factory, Windows Job Object process wrapper, per-user/remote-rejecting named-pipe transport, production InputSourceWorker.exe, synchronous CaptureProcessSupervisor, and the Qt CaptureProcessAsyncController adapter. The Recorded worker implements Open, Read, Close, NoFrame/end-of-stream, and BGR24 Frame transfer. Frame descriptors carry dimensions, packed stride, bounded payload length, source generation, sequence/display frame number, QPC arrival ticks/frequency, and optional Recorded media-timeline nanoseconds. The worker rejects unknown source types, malformed/oversized paths, unsupported frame layouts, dimensions above 8192, and pixel payloads above 256 MiB.

The asynchronous adapter serializes Start/Open/Read/Seek/Close/Shutdown on LifecycleTaskRunner, rejects overlapping operations, delivers completion callbacks on the QObject owner thread, and validates frame descriptor metadata, generation, sequence, and exact payload length before returning pixel bytes. Its Windows integration test uses a generated MJPEG fixture and the real worker executable to cover the asynchronous lifecycle, four frames, EOF, callback thread affinity, overlapping-operation rejection, and event-loop responsiveness. This is an IPC host adapter only: it is not linked into MainWindow, does not own FrameCore/Adaptor processing or queue policy, and does not migrate any current capture source out of process.

**Owner-reported validation:** commit fa743a5ea55df53d688693ae12cb569651fdaed4 passed the four-target ProcessIsolation test set in Debug and Release. Commit d658d90966dfa264c25c0109cf0f7beb5d66e621 passed app/worker builds, deployment package checks, and 4/4 ProcessIsolation tests in both configurations. The Project Owner reported commit 006ffc3d9981fc7d235367f6cc72cd8fe21928fb with Configure PASS; Debug and Release builds PASS; 6/6 CTest tests passing in each configuration; Debug and Release package checks PASS; and no dependency warnings. On the later develop commit 8072df69cdbf1a080f8b5a4c35cec95337e56a52, the Project Owner reported Configure PASS, Debug and Release Build PASS, and full Debug and Release CTest results of 35/35 passed in each configuration. The owner also ran the standalone Release application through rod-dev.ps1 run; the process started successfully from the deployment directory, but visible-window/interactivity confirmation is not recorded. These are owner-reported local results, not hosted CI, clean-machine package, real-camera/Direct, profiling, or performance acceptance.

**Phase 1 and the Phase 2A asynchronous adapter are implemented and owner-validated at the stated commit/evidence boundary.** The current in-process MainWindow source path remains unchanged and is not described as bounded; Phase 2B Recorded application integration is the next approved implementation stage.


## 14. Recorded worker source adapter — first executable backend

The worker's Open payload is a versioned source configuration: little-endian 16-bit schema version 2, little-endian 16-bit source type, 64-bit nanosecond range start/end, then a non-empty UTF-8 file path (maximum 32,768 bytes, no embedded NUL). Schema v2 admits only `RecordedFile`; an end value of zero means the full media duration. OpenResult carries a fixed 40-byte validated metadata record (width, height, total frame count, micro-FPS, media duration in nanoseconds, and source generation). Seek carries a fixed 24-byte target/range record; the target must lie inside the half-open range. SeekResult and Close/Status responses have empty payloads. Read returns either an empty NoFrame at end-of-stream or a Frame payload consisting of the fixed 80-byte FrameDescriptor followed by packed BGR24 pixels. The descriptor's payload length must equal rowStride × height; width/height are capped at 8192 and pixel bytes at 256 MiB. QPC ticks/frequency represent monotonic worker-side frame-transfer/decode observation time; the optional media timestamp remains in the Recorded source's media-timeline domain and is never substituted for QPC time.

The adapter now implements Seek and range updates for Recorded files. Pause/Resume, Webcam, and Direct remain unimplemented. The worker owns and destroys the RecordedFrameSource. This does not yet move MainWindow or any live source out of process. The synchronous CaptureProcessSupervisor remains a low-level single-owner API; application callers should use CaptureProcessAsyncController so pipe/process operations run away from the calling thread. Source open/read/close may still block inside the worker; the parent process boundary provides a termination escalation path but no hard-real-time or exact stop-to-return guarantee.

## 15. Qt asynchronous supervisor adapter — intermediate host API

CaptureProcessAsyncController is a Windows-only Qt Core library layered above CaptureProcessSupervisor. It provides asynchronous Start, Open, Read, Seek, Close, and Shutdown operations without moving supervisor I/O onto the caller thread. One operation may be outstanding; callers chain subsequent commands from the owner-thread completion callback. A rejected call returns false and does not schedule a callback. Successful Read results carry a validated FrameDescriptor and an owned wire-payload vector with a read-only pixel-byte span; end-of-stream is represented by Status::NoFrame. Open returns validated source metadata, and Seek validates and applies a media-time target plus half-open range. Worker Error messages are returned as failed operation results while a still-running worker remains available for orderly Shutdown.

The controller tracks the worker state and source-open state on its QObject thread. It rejects frame responses with invalid descriptor bounds, byte-count mismatch, zero/stale source generation, or non-consecutive source sequence. The adapter's default limits match the current Recorded worker (8192 × 8192 dimensions, 256 MiB frame bytes); timeout defaults are provisional operation deadlines, not measured guarantees. The controller is deliberately not wired into InputSourceApp or MainWindow; no FrameCore/Adaptor ownership, polling, buffering, source selection, or presentation migration is implied. Its integration test is registered with CTest and uses the real worker plus a generated MJPEG file. Build/CTest execution remains owner-controlled.


## 16. Protocol v1.1 / schema v2 and Recorded Seek owner validation — 2026-12-02

On develop commit `8072df69cdbf1a080f8b5a4c35cec95337e56a52`, the Project Owner reported CMake Configure PASS, Debug Build PASS, full Debug CTest 35/35 PASS, Release Build PASS, and full Release CTest 35/35 PASS. The focused Recorded seek-after-EOF failure was corrected by reopening the decoder and retrying a frame-index seek when the backend rejected both millisecond and frame-index seeks after EOF.

The owner also ran `rod-dev.ps1 run -Configuration Release`; the standalone InputSourceApp process started successfully from the Release deployment directory. This is process-launch evidence only. Visible GUI lifetime and interactivity have not yet been confirmed.

**Current boundary:** the async controller, protocol metadata, Seek, and worker integration tests are validated at this checkpoint, but MainWindow still uses in-process Recorded capture. Phase 2B remains the next task: Recorded-only MainWindow integration, one in-flight Read, owned frame reconstruction through FrameManager, GUI-thread-only preview/Adaptor forwarding, preserved range/playback/EOF behavior, asynchronous cleanup, and an explicit development fallback. No Webcam/Direct migration, clean-machine package acceptance, hosted CI, hardware qualification, or performance bound is implied.

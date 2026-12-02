# Process Isolation Architecture for Capture Sources

**Status:** Owner-approved engineering direction; phased implementation pending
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

The supervisor API is serialized and synchronous and must be owned by a dedicated non-GUI execution lane. A later Qt/application asynchronous controller will expose queued operations/results to the GUI. No pipe I/O, process wait, source close, or termination wait may run synchronously in a Qt GUI callback.

A later ENG-R22 integration stage must provide a single-owner capture controller/worker that serializes commands and frame requests, owns parent-side IPC and frame reconstruction, applies bounded live latest-frame replacement and explicit Recorded FIFO/backpressure, carries generation/session identity, rejects stale responses, owns FrameManager/AdaptorProcessor on one non-GUI lane, and posts immutable results/status to the GUI using queued delivery.

This supervisor does not automatically make FrameCore/Adaptor processing asynchronous; that remains a separate acceptance item.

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
Preserve range/seek/media timestamp behavior. Add generated-fixture tests for end-of-stream, seek, read timeout, crash, and termination. Do not silently drop Recorded frames; define bounded FIFO/backpressure.

### Phase 3 — Webcam worker
Move camera activation, Media Foundation/OpenCV capture, callbacks, and teardown wholly into the worker. Select devices by provider-issued symbolic link where available. Test actual device removal/preemption, callback/Flush behavior, hung read/close escalation, process exit, and re-open after confirmed reap.

### Phase 4 — Direct worker
Move WinRT apartment, GraphicsCaptureItem/session/frame pool, D3D11 device/context, and readback resources wholly into the worker. Preserve HWND-specific capture, frame-pool resize, Map/Unmap RAII, and window identity. Test destroyed/reused HWND, resize/minimize/restore, delayed delivery, close during pending frame, crash, and process termination.

### Phase 5 — ENG-R22 integration
Wire CaptureProcessSupervisor through a single-owner asynchronous capture controller. Move source polling and FrameCore/Adaptor processing off the GUI thread without concurrent access to source/processor state. Add bounded queues/mailboxes, generation invalidation, stale-response rejection, GUI-thread-only presentation, and source-switch/stop/restart/close tests. No unbounded in-process fallback.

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

At the current Phase 1 source checkpoint, MainWindow still constructs and owns DirectFrameSource, RecordedFrameSource, and WebcamFrameSource in-process. The ProcessIsolation module now contains the versioned message/frame codec, a versioned UTF-8 Recorded-file source configuration, a Recorded-only Source Factory, the Windows Job Object process wrapper, per-user/remote-rejecting named-pipe transport, production `InputSourceWorker.exe`, and the parent-side `CaptureProcessSupervisor`. The worker implements Open, Read, Close, NoFrame/end-of-stream, and BGR24 Frame transfer for Recorded files. Frame descriptors carry dimensions, packed stride, bounded payload length, source generation, sequence/display frame number, QPC arrival ticks/frequency, and optional Recorded media-timeline nanoseconds. The worker rejects unknown source types, malformed/oversized paths, unsupported frame layouts, dimensions above 8192, and pixel payloads above 256 MiB. A platform-independent factory test covers configuration validation and backend creation; the Windows supervisor test generates a small MJPEG fixture and exercises real worker Open, four Frame responses, NoFrame, Close, and confirmed Shutdown, alongside the existing fault-injection matrix. The supervisor remains synchronous and single-owner; it must run on a dedicated non-GUI thread. The asynchronous Qt/controller integration and live MainWindow migration remain unimplemented, and MainWindow continues to use in-process sources. **Owner-reported validation:** commit `fa743a5ea55df53d688693ae12cb569651fdaed4` passed the four-target ProcessIsolation test set in Debug and Release; commit `d658d90966dfa264c25c0109cf0f7beb5d66e621` passed app/worker builds, deployment package checks, and 4/4 ProcessIsolation tests in both Debug and Release. The Recorded factory/worker integration described here is source-implemented but awaits owner-run validation. No GUI, hardware, real camera/Direct source, clean-machine package, profiling, hosted CI, or cloud validation is claimed.

**The first executable deliverable is Phase 1.** The current in-process source path remains unchanged and is not described as bounded.


## 14. Recorded worker source adapter — first executable backend

The worker's Open payload is a versioned source configuration: little-endian 16-bit schema version, little-endian 16-bit source type, then a non-empty UTF-8 file path (maximum 32,768 bytes, no embedded NUL). Version 1 currently admits only `RecordedFile`. OpenResult and Close/Status responses have empty payloads. Read returns either an empty NoFrame at end-of-stream or a Frame payload consisting of the fixed 80-byte FrameDescriptor followed by packed BGR24 pixels. The descriptor's payload length must equal rowStride × height; width/height are capped at 8192 and pixel bytes at 256 MiB. QPC ticks/frequency represent monotonic worker-side frame-transfer/decode observation time; the optional media timestamp remains in the Recorded source's media-timeline domain and is never substituted for QPC time.

The first adapter intentionally does not implement Seek, Pause, Resume, Webcam, or Direct. The worker owns and destroys the RecordedFrameSource. This does not yet move MainWindow or any live source out of process. The synchronous CaptureProcessSupervisor must remain on a dedicated non-GUI thread until the separate asynchronous controller is implemented. Source open/read/close may still block inside the worker; the parent process boundary provides a termination escalation path but no hard-real-time or exact stop-to-return guarantee.

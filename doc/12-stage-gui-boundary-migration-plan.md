# Stage and GUI Boundary Migration Plan

Status: Investigation baseline and migration plan  
Target branch: `architecture/stage-gui-boundaries`  
Baseline: `76809ab5e896a8a2e54aa17994c6606b1fda2a51` (`v3.1`)  
Scope: Stage ownership and GUI ownership only. The separate S02-to-S03 metadata/contract redesign is explicitly deferred.

## 1. Objective

Establish real implementation boundaries, not merely an absence of non-adjacent Stage dependencies:

- S01 (InputSource) owns source discovery, source selection, capture lifecycle, and acquired-frame production.
- S02 (Adaptor) owns input adaptation, profile validation, spatial/pixel normalization, and temporal delivery.
- S03 (Algorithm Integration) consumes the stable output of S02 and owns algorithm integration.
- The application composition layer owns construction, connection, lifetime, and coordination of Stage services and their GUI windows.
- A Stage must not include, link, instantiate, or call another Stage's implementation. Communication is through an explicit adjacent-stage contract or port.

## 2. Verified baseline findings

### 2.1 Build graph violates S01/S02 isolation

In `stages/s01-inputsource/CMakeLists.txt`:

- S01 adds `../s02-adaptor/a-adaptor` as a subdirectory.
- `CapturePipeline` includes the S02 include directory and links `Adaptor`.
- `InputSourceUi` links both `Adaptor` and `AdaptorUi`.

This makes S02 implementation part of S01's build and link graph.

### 2.2 Runtime ownership is duplicated by platform

On Windows:

- `stages/s01-inputsource/b-sourcecoordinator/src/CapturePipeline.h/.cpp` owns an `adaptor::AdaptorProcessor`.
- The pipeline configures the Adaptor, submits frames, pulls normalized output, and publishes Adaptor status in S01 capture events.
- The source pipeline therefore performs both S01 capture orchestration and S02 processing orchestration.

On non-Windows:

- `gui/s01-inputsource/b-sourcecoordinator/main.cpp` owns an `adaptor::AdaptorProcessor` and an `AdaptorForwardingGate`.
- The same GUI creates `adaptor::AdaptorWindow`, connects its reset button, and manages Adaptor forwarding.
- The GUI directly includes S02 headers.

The two platform paths place Adaptor orchestration in different layers. This must be unified before extracting the boundary.

### 2.3 Root application composition is currently incomplete

The root `CMakeLists.txt` adds S01 and S03, then builds `InputSourceApp` from `app/desktop/main.cpp`.

The desktop entry point creates the InputSource window and opens Algorithm Management from a callback. It does not currently construct or coordinate an Adaptor service/window.

The intended destination for cross-Stage wiring is the application composition layer, not S01's GUI or S01's capture pipeline. The composition layer may use a dedicated application-level coordinator to keep `main.cpp` small.

### 2.4 Existing S01-to-S02 contract is not yet the live runtime path

The repository contains `contracts/s01-to-s02` with `SessionStartedV1`, `FrameAcquiredV1`, and `SessionEndedV1`, plus unit tests.

However, current S01 runtime code still passes `framecore::StandardFrame` and `framecore::SourceDescriptor` directly to `AdaptorProcessor::submitFrame`. The new contract must not be described as integrated or production-accepted until the live producer/consumer path uses it and the integration tests prove lifecycle behavior.

The initial contract payload also omitted source metadata currently required by S02's input adapter and presentation model. The migration branch therefore extends the contract with neutral source kind/connection kind, source/display names, optional source ID/backend ID, identity stability, availability, nominal FPS, and source-position frame number. These are contract-owned values; S01/FrameCore enums must be mapped at the producer boundary rather than imported by S02. The extension is still only a contract implementation and unit-test change until a runtime producer/consumer path is connected. The contract generation must be allocated monotonically by the S01-to-S02 producer/session coordinator; it must not blindly reuse a backend-local worker generation that may restart when a new worker process is created.

## 3. Target ownership model

### S01 — InputSource

Owns:
- Direct, Recorded, and Webcam source selection and source-specific configuration.
- Source discovery, opening, reading, seeking, stopping, and safe retirement.
- Source-selection lock policy while a stream is handed off/active.
- Frame acquisition sequence, source session/generation, and acquisition timestamps.
- Emission of S01-to-S02 contract events.

Does not own:
- `AdaptorProcessor`, Adaptor profile configuration, normalization, temporal delivery, or Adaptor GUI.
- Any S02 implementation headers or libraries.

### S02 — Adaptor

Owns:
- Its processing profile and algorithm input specification.
- Validation, frame normalization, and temporal delivery.
- Consumption of S01-to-S02 contract messages through a defined input port.
- Its own presentation model and Adaptor GUI.

Does not own:
- Capture backends, source discovery, Direct/Recorded/Webcam selection, or S01 lifecycle controls.
- S01 implementation headers or libraries.

### Application composition layer

Owns:
- Creating S01 and S02 services and their windows.
- Connecting S01's output port to S02's input port.
- Coordinating start/stop/retire ordering and propagating lifecycle results without embedding either Stage's processing implementation.
- Connecting each Stage GUI to its own Stage-facing interface.
- Application-wide navigation/window lifetime.

It may depend on the public interfaces of both Stages and the adjacent contract. It must not move Stage business logic into the application layer.

## 4. Migration sequence

### Phase A — Establish seams without changing behavior

1. Define the S01 producer port and S02 consumer port around the existing S01-to-S02 contract.
2. Define the minimum S02 service API needed by the application composition layer: configure, begin session, accept frame, end session, retrieve output/status, reset.
3. Keep the existing capture and adaptor algorithms intact; add adapters around them only where required.
4. Add contract-level and service-level tests before redirecting the GUI/runtime paths.

Exit criteria:
- The contract is used in a real test connecting an S01 producer to an S02 consumer.
- Lifecycle, sequence, generation, stop, replacement, and stale-frame behavior are tested.
- No existing user-facing behavior is intentionally changed.

### Phase B — Remove S02 implementation ownership from S01

1. Move Adaptor processing ownership out of Windows `CapturePipeline`.
2. Remove the non-Windows GUI's direct AdaptorProcessor ownership.
3. Make both platform capture paths publish the same S01 contract events.
4. Connect those events to S02 only in application composition.
5. Remove S02 include/link/subdirectory references from S01's CMake and source files.

Exit criteria:
- S01 builds and tests without S02 implementation targets or headers.
- S01's public output is the same on Windows and non-Windows.
- Direct, Recorded, Webcam, source locking, playback, seek, frame acknowledgement, and source retirement regressions pass.

### Phase C — Restore GUI ownership boundaries

1. Remove `AdaptorWindow` construction and reset-button handling from S01 GUI.
2. Keep S01 GUI limited to S01 controls and S01 status.
3. Make S02 GUI a separately constructible window/widget owned by the application composition layer.
4. Connect each GUI to its own Stage-facing API; do not let one GUI call another Stage's implementation.
5. Move cross-window navigation and shared lifetime management into the application composition layer.

Exit criteria:
- S01 GUI can be built without `AdaptorUi` or Adaptor implementation headers.
- S02 GUI can be created/closed independently.
- Application composition can show both windows and connect their services.
- GUI tests cover ownership, reset, close, and source-lock behavior.

### Phase D — Enforce the architecture

1. Extend the boundary audit to inspect source includes and target ownership more completely.
2. Add explicit allowlists only for public contract headers and application composition.
3. Turn violations in Stage-to-Stage implementation dependencies into CI failures after the migration is complete.
4. Keep report-only mode until the repository is clean; do not make current warnings silently pass.

## 5. Required regression coverage

The migration must preserve and verify:

- Direct capture start/stop and source loss.
- Recorded open, playback, pause, seek, end-of-stream, replacement, and retirement.
- Webcam discovery, refresh, open, disconnect, and reconnect.
- Source-selection lock while Adaptor forwarding is active, and unlock after safe stop/reset.
- Frame sequence and generation validation; no stale frames after source replacement.
- Capture scheduling and presentation acknowledgement/back-pressure.
- Adaptor profile validation, spatial normalization, temporal delivery, reset, and status reporting.
- Windows standalone package build and startup smoke test.
- Debug and Release build plus CTest on supported CI platforms.

Hardware-specific capture behavior remains subject to a final real-device check; CI success alone cannot prove every physical capture backend.

## 6. Explicitly deferred

The separate S02-to-S03 metadata leakage / normalized-frame contract redesign is out of scope for this migration. Do not expand this work into a general S02-to-S03 redesign. Only make changes there if strictly required to compile or test the S01/S02 boundary, and document the reason.

## 7. Safety rules for implementation

- Do not delete existing source modules or tests as a shortcut.
- Do not change `master` or `develop`.
- Keep R26 parked and out of this migration.
- Work in small, reviewable commits with a passing checkpoint before each structural move.
- Do not remove the old runtime path until the replacement path is covered by tests.
- Do not claim a boundary is fixed based only on a green report-only audit; require zero forbidden edges and passing build/runtime regressions.


## 8. Phase B design checkpoint — production runtime seam

Status: Source audit complete; production extraction not started.

The follow-up audit of the current branch confirms that the platform split is not limited to where the processor is stored:

- Windows CapturePipeline both owns AdaptorProcessor and includes Adaptor state in its capture event. It also acknowledges a frame only after the S01 GUI has presented it.
- Non-Windows MainWindow owns AdaptorProcessor, AdaptorForwardingGate, and the embedded AdaptorWindow; it submits frames directly from the GUI's preview path.
- MainWindow currently owns the Adaptor activation/deactivation action, source-selection lock, reset action, and Algorithm Management enablement.
- The root application entry point does not yet construct an S02 service or window.

These paths must converge on one S01 output seam before removing the old ownership. A Windows-only extraction would leave the non-Windows implementation coupled, and vice versa.

### 8.1 Runtime ownership decision

Use three production responsibilities:

1. **S01 producer boundary:** S01 maps its internal acquired-frame/source values to SessionStartedV1, FrameAcquiredV1, and SessionEndedV1. It publishes only these contract values to the outside. S01 retains capture, source lifecycle, and source-selection policy.
2. **S02 consumer service:** S02 exposes a small service facade that accepts the three contract events, validates session/lifecycle ordering, maps contract values to S02's internal input representation, and owns AdaptorProcessor. It exposes S02-owned status/output snapshots without exposing S02 implementation types to S01.
3. **Application-owned runtime bridge:** the application composition layer connects the S01 producer callback to the S02 consumer service, owns their lifetime/order, and routes application-level activation/reset/navigation requests. The bridge must not implement capture or normalization algorithms.

The event transport should initially be an in-process, ordered callback/queue. Its dispatch thread and object lifetime must be explicit. The bridge must not require S01 to include an S02 header or link an S02 target.

### 8.2 S01 source-lock policy

The current lock is a source-selection policy, not an Adaptor algorithm. Keep that policy in S01, but remove Adaptor-specific names and dependencies from it.

The application bridge should request/release a generic S01 downstream-handoff lease. S01 decides whether source selection, stop, and replacement are allowed while that lease is active. The S01 API must not mention AdaptorProcessor, AdaptorWindow, or S02 types. The user-visible activation control and cross-window coordination belong to application composition, not the S01 GUI.

### 8.3 Frame and lifecycle semantics that must not regress

- Preserve the acquired-frame sequence and displayFrameNumber as separate values. AdaptorForwardingGate currently stamps both with a second forwarding counter; that behavior must not be copied into the contract producer. Contract sequence gaps are valid, and display frame number is source-position metadata.
- Allocate the contract generation monotonically at the S01 session boundary. Do not copy a worker/backend-local generation into the contract, because that value may restart when a worker is replaced. Keep backend generation separately for stale-worker rejection inside S01.
- Emit one session-start event before its frames and one matching session-end event on stop, EOF, source loss, failed open, or replacement. Preserve session ID/generation checks and reject late events from retired sessions.
- Keep S01 presentation acknowledgement independent from S02 consumption. On Windows, the current capture pipeline waits for the S01 GUI's presentation acknowledgement. Moving S02 processing must not make S02 completion a prerequisite for that acknowledgement or accidentally stall preview/capture. Any downstream queue/backpressure policy must be explicit and tested separately.
- Do not silently drop source lifecycle events when frames are coalesced or a bounded frame queue is full. If frame delivery is throttled, sequence gaps must remain observable and lifecycle ordering must remain intact.

### 8.4 First implementation increments

1. Add and test the S02 contract-consumer service facade, with tests for start/frame/end ordering, invalid metadata, stale generation, replacement, and reset. Keep AdaptorProcessor private to S02.
2. Add the S01 producer-side contract mapper and tests for metadata mapping, sequence/display-frame preservation, timestamp mapping, and monotonic session generation. Keep FrameCore-to-contract mapping private to S01.
3. Add the application-owned bridge and test it with fake producer/consumer endpoints, including ordered dispatch and teardown.
4. Only after these seams pass, redirect the Windows and non-Windows runtime paths one at a time; retain the old processing path until each platform's regression suite passes.
5. Remove S02 target/header references from S01 CMake/source only after both platform paths use the production bridge.

The existing S01S02RuntimeBridgeIntegrationTests remains a useful mapping probe, but its test-only adapters do not prove that the production runtime uses the contract. Its current linkage to both FrameCore and Adaptor also means it is not a compile-time Stage-isolation test.

### 8.5 Scope guard

This checkpoint changes no S02-to-S03 contract or metadata behavior. It records only the S01-to-S02 production seam and the application/GUI ownership needed to connect it.


## 9. Parallel-module execution models

The architecture distinguishes two different forms of parallelism. They must not be collapsed into one runtime policy.

### 9.1 Exclusive producer selection (current S01 source modules)

Direct, Recorded, and Webcam are independent source modules and may coexist in the same Stage, but the current S01-to-S02 flow is exclusive:

- At a given time, exactly one selected source module may publish acquired-frame events to S02.
- The other source modules remain independent and may be available/idle, but they do not publish frames or session events into the active S01-to-S02 stream.
- S01 owns source selection/arbitration and guarantees that there is at most one active producer session on this boundary.
- A source replacement is an ordered lifecycle transition: end/retire the previous session, then start the next session with a strictly newer generation. Late events from the previous source must be rejected.
- This is not a requirement that every source module be destroyed or serialized internally; it is an exclusive output-publication rule.

The S02 contract consumer being introduced in this phase therefore represents one ordered producer stream and accepts at most one active session at a time.

### 9.2 Concurrent fan-out/fan-in (future multi-module stages)

A future Stage such as S03 may contain multiple independent modules that run simultaneously. Each module may publish its own output to one or more downstream modules, and a downstream module may receive inputs from multiple upstream modules.

That model requires explicit routing and isolation semantics, not the single-active-session rule used by S01-to-S02:

- Each producer has an independent identity and output stream/session sequence.
- Routing is many-to-many: one producer may have multiple subscribers, and one consumer may subscribe to multiple producers.
- A slow or failed consumer must not silently block unrelated producers or consumers; queue capacity, delivery guarantees, ordering scope, and backpressure policy must be explicit per route/stream.
- Ordering and stale-event checks apply per producer stream, not through one global sequence counter.
- Lifecycle and failure of one module must not implicitly stop other independent modules unless an explicit dependency policy says so.

Do not implement this future S03 execution graph as part of the current S01-to-S02 migration. For now, record it as an architectural requirement and avoid hard-coding the application bridge as a globally exclusive or one-to-one transport abstraction. The current S01-to-S02 adapter may enforce one active S01 source stream while the higher-level application routing design remains extensible.

### 9.3 Scope and terminology

"Parallel modules" describes independent module availability/execution, not necessarily simultaneous publication. The current S01 source set uses exclusive publication; future concurrent stages may use simultaneous publication and many-to-many routing. CI and architecture documentation must state which mode applies to each boundary rather than treating all sibling modules as interchangeable instances of one policy.


## 10. Phase A implementation checkpoint — S02 contract consumer

Status: S02 consumer facade is CI-validated. The S01 producer-side mapper/publisher and focused unit tests have now been added; production capture paths and application bridge are still not migrated.

The S02 target now contains an AdaptorContractConsumer component with a public S01ToS02ContractConsumer facade. The facade:

- Accepts only the versioned S01-to-S02 session-start, acquired-frame, and session-end contract values.
- Keeps AdaptorProcessor behind a private implementation boundary.
- Validates one ordered active session per consumer instance, including strictly increasing generations and frame sequences.
- Maps contract-owned source metadata and timestamps to S02's internal FrameCore representation inside S02.
- Preserves frame sequence and display-frame number independently.
- Clears pending S02 input/output when the matching session ends.
- Serializes lifecycle/frame event handling within each consumer instance.

The unit tests cover successful frame normalization, metadata/timestamp mapping, exclusive session replacement, stale/out-of-session rejection, monotonic generation, and two independent consumer instances holding separate sessions concurrently.

This is an S02-side production component, but it is not yet connected to the live S01 producer or application composition layer. Therefore the production runtime still uses its previous direct S01-to-AdaptorProcessor path until the later bridge migration is complete. A passing S02 consumer test proves the facade and mapping behavior only; it does not prove end-to-end production integration or Stage isolation.

The current implementation is intentionally one consumer instance per logical producer stream. The S01 application will use one instance because S01 currently publishes from exactly one selected source. Future concurrent stages can use multiple independent instances and explicit routing, but a many-to-many graph, fan-out/fan-in delivery guarantees, and per-route backpressure remain future work outside this migration.


## 11. Phase A implementation checkpoint — S01 contract publisher

The S01-owned `S01ToS02ContractPublisher` component has been added under `b-sourcecoordinator/contract-publisher`. It maps FrameCore source metadata and StandardFrame values to the neutral S01-to-S02 contract without including or linking S02 implementation code. It allocates a monotonically increasing contract generation per publisher instance, keeps the worker generation separate for stale-worker rejection, preserves processing sequence and display frame number independently, and emits ordered session-start/frame/session-end events. The publisher rejects nested starts, missing sessions, stale worker frames, invalid frames, and non-increasing sequence values while allowing sequence gaps.

Focused tests cover metadata mapping, timestamp mapping, sequence/display-number preservation, stale worker rejection, sequence gaps, and end-before-replacement lifecycle ordering. The publisher is currently built and tested as an S01 component, but it is not yet wired into either production capture path. The existing direct S01-to-S02 runtime coupling remains until the Application bridge and both platform migrations are completed. The event handler contract is intentionally enqueue-and-return; a production application bridge must provide ordered dispatch and explicit lifetime management.

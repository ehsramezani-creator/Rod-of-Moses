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

> **Status notice (2026-12-24):** This temporary plan records the transfer work and its acceptance evidence. The six transfer stages below are historical and complete according to the CI evidence cited in the document. The later v3.1 source state additionally implements the versioned S02→S03 `FrameV1` publisher path and S03 TemplateMatching integration; therefore statements below that describe S02→S03 redesign as deferred are superseded for current source status. This plan is not the active task register and does not replace the current stage records. The notice does not claim that the latest branch HEAD has been freshly built or tested.

# Temporary Transfer Completion Plan

> Temporary working document. This document preserves the scope and completion checklist used for the historical transfer work.

## Completion criteria

The transfer is complete only when all five criteria below are satisfied:

1. **Executable code transfer:** Required executable code has been moved into the Stage-based structure.
2. **Stage boundaries:** Stage boundaries are respected and dependencies between non-adjacent Stages have been removed.
3. **S01-to-S02 communication:** The S01-to-S02 communication contract is connected to the real runtime.
4. **Stage GUI boundaries:** Each Stage has an independent GUI boundary, and cross-window coordination belongs to Application Composition.
5. **Correct operation:** GitHub Actions and the required integration and regression tests confirm correct operation.

Completion does not mean that computer-vision algorithms or future S03 functionality have been completed.

## Work stages

### Stage 1 — Stabilize S01 contract and stream behavior
Confirm the S01 producer contract and its behavior, including the agreed source-stream rules and preservation of the distinction between processing sequence and source display-frame number.

**Status:** Complete. GitHub Actions run [48479395404](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48479395404) succeeded for commit `401b0effabe46d169d2c3a220dcaf3c0a36fb847`. The independent S01-to-S02 contract, test-only runtime-bridge integration, and isolated S01, S02, and S03 builds/tests all passed.

### Stage 2 — Connect Producer and Consumer
Implement the real Application Runtime Bridge between the S01 Producer and S02 Consumer, including event ordering and lifetime management.

**Status:** Complete. The application-owned bridge, FIFO delivery, consumer-rejection retention, close/drain behavior, and producer-handler lifetime protection are implemented. The follow-up correction ensures `isDrained()` remains false while a consumer callback is still executing. GitHub Actions run [48481673178](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48481673178) succeeded for commit `49310147f34d832a689f0294d6605946c4c3ed2c`; `ApplicationRuntimeBridgeUnitTests` and the isolated S01, S02, and S03 test suites all passed.

### Stage 3 — Migrate Windows and Non-Windows runtime paths
Move both runtime paths to the new contract, remove direct S02 ownership/dependencies from S01, and preserve Direct, Recorded, and Webcam operation.

**Status:** Complete. The Windows `CapturePipeline` and non-Windows S01 runtime both publish through `S01ToS02ContractPublisher`. Application Composition creates the S02 consumer, runtime bridge, and S02 panel; S01 receives no S02 GUI object. S01 has no direct S02 build/link dependency. CI run [48485802167](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48485802167) succeeded: actual S01 Publisher → Runtime Bridge → S02 Consumer integration; isolated S01, S02, and S03 builds; Windows application composition build; 7/7 handoff/CapturePipeline tests; and Linux non-Windows application build.

### Stage 4 — Correct GUI boundaries
Make each Stage GUI independent and move coordination between windows into Application Composition, while keeping source-selection locking owned by S01.

**Status:** Complete. S01 MainWindow no longer embeds or depends on the S02 GUI; it exposes only generic handoff-state and reset operations. Application Composition creates and manages independent S01, S02, and S03 windows, connects the S02 reset control to the generic S01 reset API, and owns the application window lifecycle. S01 remains the owner of the exclusive source-selection lock. GitHub Actions run [48487781934](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48487781934) completed successfully: Linux application composition build passed; Windows x64 isolated S01, S02, and S03 builds passed; all 7 Windows CapturePipeline/handoff integration tests passed.

### Stage 5 — Final dependency and transfer audit
Audit executable files, CMake configuration, include/link dependencies, and remaining old or parallel runtime paths.

**Status:** Complete. The target branch was inspected at commit `bac08b410fecfbd28219b1afd38524f121869704`.

Audit findings:
- The root CMake target is the application composition layer. It constructs/links the S01 UI, S02 consumer/UI, S03 UI, and application runtime bridge; cross-window composition is not owned by an individual Stage.
- S01 CMake builds its source modules, publisher, and capture/process-isolation components. It does not add the S02 directory, link S02 implementation/UI targets, or include S02 implementation headers. S01 publishes through the neutral S01-to-S02 contract.
- S02 owns the Adaptor implementation, contract consumer, and Adaptor UI. Its dependencies on FrameCore and the neutral S01-to-S02 contract do not introduce a dependency on S01 implementation.
- S03 consumes the adjacent S02 public normalized-frame interface and FrameCore. This is an S02-to-S03 adjacent-stage dependency; no S03-to-S01 or other non-adjacent implementation dependency was found in the reviewed CMake composition. At the time of this historical audit, the separate S02-to-S03 metadata/contract redesign was deferred; subsequent v3.1 commits added the versioned S02→S03 FrameV1 contract and publisher. Review the current contract and source rather than treating this historical sentence as current status.
- GUI implementation files remain under `gui/s01-inputsource`, `gui/s02-adaptor`, and `gui/s03-algorithmintegration`, with Stage-specific ownership and separate CMake UI targets. They are not a shared or embedded cross-Stage GUI.
- `comfile/common-module-code/frame-core` remains a shared FrameCore foundation consumed by multiple Stages. It is common infrastructure, not an alternative S01/S02/S03 runtime path or a Stage implementation dependency.
- The repository tree contains no separate root-level legacy `InputSource/`, `Adaptor/`, or `Algorithms/` application source trees. The other executable scripts under `gitauto/tools` are automation tooling, not application runtime code.

No source or CMake restructuring was justified by this audit. The existing `.github/scripts/audit-stage-boundaries.py` remains report-only, and its dedicated workflow is configured for `v3.1` push events or manual dispatch. A report from that scanner for this working branch has not yet been produced; executing and evaluating the automated architecture checks is retained for Stage 6 rather than being represented as a passed result here.

### Stage 6 — Acceptance tests and completion declaration
Run the required CI, real integration, input-source regression, and automated architecture-rule checks; prepare the final report and declare transfer completion when all five completion criteria are satisfied.

**Status:** Complete. The required acceptance evidence is:

- Stage Isolation run [48487781934](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48487781934) succeeded on the Stage 4 implementation commit. Windows isolated builds and tests passed for S01 (15/15), S02 (12/12), and S03 (25/25); the independent S01-to-S02 contract test passed (1/1); the runtime-bridge integration suite passed (14/14); and the CapturePipeline/handoff regression suite passed (7/7). The Linux non-Windows application composition build also succeeded.
- Earlier production-component integration run [48485802167](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48485802167) succeeded. Its S01 Publisher → Application Runtime Bridge → S02 Consumer integration test passed, alongside the isolated Stage suites and application builds.
- The Stage Boundary Dependency Audit run [48493677295](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48493677295) succeeded on commit `9608ff1bd86a3ef88bd3e84bbf5f3c39b8c937d5`. It scanned 249 tracked files and 15 CMake files; found 3 adjacent dependency edges, 0 non-adjacent edges, and 0 forbidden S01-to-S02 implementation-coupling edges. The scanner now fails CI if either forbidden category is detected and runs on this working branch.

The acceptance checks establish the Stage-based software transfer, the production publisher/bridge/consumer path, the independent GUI composition build, and the required automated regressions. CI compiles standalone source GUI utilities but does not operate physical capture devices; hardware-specific camera/device behavior is not claimed as proven by CI. This limitation does not leave an outstanding code-transfer or architecture task in the six-stage scope.

## Stop rule

Work is limited to the five completion criteria and the six stages above. Do not add adjacent topics, extra criteria, or additional work stages. Close each stage with its required tests and report before proceeding to the next stage. Stop the transfer review after Stage 6 has passed and the completion criteria are satisfied.

# Temporary Transfer Completion Plan

> Temporary working document. This document is the sole scope and completion checklist for the current transfer work.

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

**Status:** Complete. The Windows `CapturePipeline` and non-Windows S01 runtime both publish through `S01ToS02ContractPublisher`. Application Composition creates the S02 consumer, runtime bridge, and S02 panel; S01 receives the panel only as an opaque widget. S01 has no direct S02 build/link dependency. Independent Stage GUI ownership remains in Stage 4. CI run 48485802167 succeeded: actual S01 Publisher → Runtime Bridge → S02 Consumer integration; isolated S01, S02, and S03 builds; Windows application composition build; 7/7 handoff/CapturePipeline tests; and Linux non-Windows application build.

### Stage 4 — Correct GUI boundaries
Make each Stage GUI independent and move coordination between windows into Application Composition, while keeping source-selection locking owned by S01.

**Status:** In progress. S01 MainWindow no longer embeds or depends on the S02 GUI; it exposes only generic handoff-state and reset operations. Application Composition creates and manages independent S01, S02, and S03 windows, connects the S02 reset control to the generic S01 reset API, and owns the application window lifecycle. S01 remains the owner of the exclusive source-selection lock. CI validation is pending.

### Stage 5 — Final dependency and transfer audit
Audit executable files, CMake configuration, include/link dependencies, and remaining old or parallel runtime paths.

**Status:** Not started.

### Stage 6 — Acceptance tests and completion declaration
Run the required CI, real integration, input-source regression, and automated architecture-rule checks; prepare the final report and declare transfer completion when all five completion criteria are satisfied.

**Status:** Not started.

## Stop rule

Work is limited to the five completion criteria and the six stages above. Do not add adjacent topics, extra criteria, or additional work stages. Close each stage with its required tests and report before proceeding to the next stage. Stop the transfer review after Stage 6 has passed and the completion criteria are satisfied.

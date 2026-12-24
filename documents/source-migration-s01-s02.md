> **Current-status notice (2026-12-24):** This document records the initial copy-only migration and its limitations at that time. Those limitations are historical, not the current branch status. Subsequent v3.1 work adapted the CMake graph, added the S01→S02 contract publisher and root-owned Runtime Bridge, connected the S02 consumer, and separated S01/S02 GUI composition. S02→S03 versioned publishing and S03 TemplateMatching integration were also added. For the current source inventory use [stage architecture](stages.md), [S01](stages/s01-inputsource.md), [S02](stages/s02-adaptor.md), and [S03](stages/s03-algorithmintegration.md). No fresh build or test result is implied by this notice.

# Initial Source Migration: develop to v3.1

## Scope and source snapshot

This record tracks the first copy pass for the Input Source and Adaptor stages.

- Source branch: `develop`
- Source tree commit: `27e289a55af83b2985e6d6f113486fb830013c28`
- Target branch before this migration: `v3.1`
- Target baseline commit: `6e19160468513fe812b317653041dd04813a0c3c`
- Operation: copy existing Git blobs into the new v3.1 organization without modifying source contents.

## Destination mapping

| develop source | v3.1 destination | Status |
|---|---|---|
| `InputSource/DirectCapture/**` | `stages/s01-inputsource/a-direct/**` | Copied verbatim |
| `InputSource/RecordedCapture/**` | `stages/s01-inputsource/a-recorded/**` | Copied verbatim |
| `InputSource/WebcamCapture/**` | `stages/s01-inputsource/a-webcam/**` | Copied verbatim |
| `InputSource/src/**` | `stages/s01-inputsource/b-sourcecoordinator/src/**` | Copied verbatim; module boundary provisional |
| `InputSource/tests/**` | `stages/s01-inputsource/b-sourcecoordinator/tests/**` | Copied verbatim; test registration pending |
| `InputSource/ProcessIsolation/**` | `stages/s01-inputsource/b-sourcecoordinator/process-isolation/**` | Copied verbatim; dependency ownership pending |
| `InputSource/FrameCore/**` | `comfile/common-module-code/frame-core/**` | Copied verbatim; internal split review pending |
| `InputSource/CMakeLists.txt`, `DEPLOYMENT.md`, `cmake/**`, `vcpkg.json` | `stages/s01-inputsource/**` | Copied verbatim; paths not adapted |
| `Adaptor/**` | `stages/s02-adaptor/a-adaptor/**` | Copied verbatim |

## Important boundaries

- s01 acquires frames and owns source-specific lifecycle and capture behavior.
- s02 adapts acquired frames into a source-neutral image contract for s03.
- s03 must not depend on whether a frame originated from Direct, Recorded, or Webcam.
- FrameCore is provisionally placed in Common Module Code because source interfaces and frame transport are shared. Its frame-conversion responsibilities must be reviewed so generic preparation remains owned by s02.
- `b-sourcecoordinator` is the downstream coordination tier because its source factory and application wiring consume the selected `a-` source implementation. Its final internal decomposition remains subject to include/dependency and CMake analysis.
- Common Module Lib is created as an organizational location only; no third-party binaries are copied in this pass.

## Current limitations

This pass preserves source file contents and does not yet adapt:
- include paths and target names;
- CMake source lists, target dependencies, and test registration;
- runtime/deployment paths;
- references between InputSource, FrameCore, Adaptor, and the repository-level build;
- any code that crosses the new module boundaries.

No build, test, application launch, CI run, or hardware validation is claimed. Those checks are intentionally deferred to the integration phase.


## GUI and shared-folder organization update

The shared-code container was moved to `comfile/`:
- `common-module-code/frame-core/**` → `comfile/common-module-code/frame-core/**`
- `common-module-lib/**` → `comfile/common-module-lib/**`

GUI and visual-presentation source files were moved under `gui/`, grouped by owning stage/module. The move is recorded in `documents/gui-organization.md`. Some legacy entry points still combine presentation with capture/orchestration logic; their relocation does not claim that those responsibilities have been separated.

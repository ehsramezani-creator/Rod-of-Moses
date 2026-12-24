# s01-inputsource — Input Source

## 1. Purpose and status

This document records the current source-visible status of **s01-inputsource** on branch `v3.1`.

**Status (static source/CMake review, 2026-12-24):** The Direct, Recorded, and Webcam source modules, the downstream source coordinator, the S01→S02 contract publisher, and the producer-side runtime paths are present. CMake includes the source modules and publisher. This is not a fresh build, test, hardware, or GUI verification.

## 2. Responsibility

Acquire frames from the approved input sources and publish acquired-frame/session events to s02-adaptor. Source-specific acquisition and lifecycle behavior remains inside the corresponding source module. Generic image preparation belongs to s02-adaptor.

The S01→S02 public contract carries session/generation/sequence information, capture and optional media timestamps, image data, and source metadata. S02 must not use that metadata to make the S02→S03 image contract depend on the originating source. The current source metadata fields and their necessity are an explicit contract-design review item; see section 11.

## 3. Position in the stage sequence

- **Stage number:** 01 of 08
- **Preceding stage:** None
- **Following stage:** s02-adaptor

## 4. Internal module inventory

| Module | Responsibility | Current source status | Source path |
|---|---|---|---|
| a-webcam | Webcam acquisition and source lifecycle | Source and CMake target present; fresh build/test not verified | `stages/s01-inputsource/a-webcam/`; presentation utilities under `gui/s01-inputsource/a-webcam/` |
| a-recorded | Recorded-media acquisition and source lifecycle | Source and CMake target present; fresh build/test not verified | `stages/s01-inputsource/a-recorded/`; presentation under `gui/s01-inputsource/a-recorded/` |
| a-direct | Direct/window capture | Source and CMake target present on Windows; fresh build/test not verified | `stages/s01-inputsource/a-direct/`; presentation under `gui/s01-inputsource/a-direct/` |
| b-sourcecoordinator | Source selection, coordination, worker/process lifecycle, and S01→S02 publishing | Source and CMake integration present; fresh build/test not verified | `stages/s01-inputsource/b-sourcecoordinator/`; presentation under `gui/s01-inputsource/b-sourcecoordinator/` |

The `a-` modules are peers; `b-sourcecoordinator` is downstream of the selected source implementation. The `gui/` location is presentation organization and does not change stage ownership.

## 5. Incoming handoff

S01 is the first stage and has no incoming stage handoff. Its external inputs are the configured Direct, Recorded, and Webcam sources.

## 6. Outgoing handoff

The only receiving stage is **s02-adaptor**.

**Current status:** Implemented in source and connected through the root application composition:
- Contract types and validation: `contracts/s01-to-s02/`.
- S01 producer adapter: `stages/s01-inputsource/b-sourcecoordinator/contract-publisher/`.
- Windows capture producer integration: `stages/s01-inputsource/b-sourcecoordinator/src/CapturePipeline.cpp`.
- Root bridge: `app/runtime-bridge/`.
- Root composition and S02 consumer wiring: `app/desktop/main.cpp` and `stages/s02-adaptor/a-adaptor/src/S01ToS02ContractConsumer.cpp`.

The S01 producer enforces active-session and generation rules and publishes cloned image data. The application bridge queues events for the S02 consumer. These statements describe source behavior; they are not claims of a fresh runtime execution.

## 7. Internal dependencies and boundaries

- Source-specific capture and lifecycle remain within S01.
- S01 publishes the adjacent S01→S02 contract; it does not call S02 processing implementation.
- Application composition owns producer/consumer wiring and cross-window composition.
- S01 must not depend on S03 or any non-adjacent stage.
- Cross-stage exchange must use the single permitted adjacent handoff.

## 8. Lifecycle, failure handling, and data semantics

The coordinator and capture pipeline contain source-session lifecycle, source generation, frame sequence, worker retirement, and failure handling. Detailed semantics are defined by the implementation and contract types. A dedicated lifecycle/error-semantics document has not yet been completed.

## 9. Change impact

When this stage changes, first contain the change within S01. Review the S01→S02 contract only if its information or guarantees change; then review downstream stages one adjacent boundary at a time. Do not modify preceding stages.

Follow [Stage Architecture and Information-Flow Rules](../stages.md).

## 10. Implementation and verification record

| Item | Evidence | Status | Date |
|---|---|---|---|
| Direct, Recorded, Webcam modules | Stage source directories and S01 CMake | Source present; build/test not freshly verified | 2026-12-24 |
| S01→S02 contract | `contracts/s01-to-s02/` | Implemented | 2026-12-24 |
| S01 producer | `S01ToS02ContractPublisher` and `CapturePipeline` | Implemented in source | 2026-12-24 |
| Root runtime bridge | `app/runtime-bridge/` and `app/desktop/main.cpp` | Connected in application source | 2026-12-24 |
| Tests | S01 publisher and CapturePipeline test targets in CMake | Registered; not freshly executed in this review | 2026-12-24 |

## 11. Open questions and decisions

1. Review whether all fields in `SourceMetadataV1` (including source name/ID, kind, connection kind, and backend ID) are required at the S01→S02 boundary, and document which are operational metadata versus source-specific details. The S02→S03 contract must remain source-neutral.
2. Complete the lifecycle/error-semantics documentation from the current implementation.
3. Record fresh build/CTest and hardware validation separately when performed.

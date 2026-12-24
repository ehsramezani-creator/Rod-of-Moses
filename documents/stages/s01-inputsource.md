# s01-inputsource — Input Source

## 1. Purpose and status

This document records the current source-visible status of **s01-inputsource** on branch `v3.1`.

**Status (static source/CMake review, 2026-12-24):** The Direct, Recorded, and Webcam source modules, the downstream source coordinator, the S01→S02 contract publisher, and the producer-side runtime paths are present. CMake includes the source modules and publisher. This is not a fresh build, test, hardware, or GUI verification.

## 2. Responsibility

Acquire frames from the approved input sources and publish acquired-frame/session events to s02-adaptor. Source-specific acquisition and lifecycle behavior remains inside the corresponding source module. Generic image preparation belongs to s02-adaptor.

The S01→S02 public contract carries session/generation/sequence information, capture and optional media timestamps, image data, and the bounded source metadata defined in section 11. S02 may use that metadata internally, but must not pass source-specific metadata into the S02→S03 algorithm input contract.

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
- S01→S02 source metadata is consumed and contained within S02. It must not be forwarded as source-specific fields to S03.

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

## 11. S01→S02 source-metadata decision

**Decision for contract V1: retain the complete, bounded `SourceMetadataV1` structure. Do not remove or rename its fields in V1.** This resolves the earlier open question without changing the implemented public contract.

The decision is based on the actual S02 consumer mapping and its tests: the metadata is translated into S02's internal `FrameCore::SourceDescriptor` and input status. The fields have these roles:

| Field | V1 decision | Boundary meaning |
|---|---|---|
| `sourceName` | Retain | Operational/presentation label used by S02 input status and frame context. |
| `displayName` | Retain | Human-readable selected-source label used by S02 input information. |
| `sourceId` | Retain | Opaque source identity/provenance for S02's internal descriptor; not an algorithm input. |
| `sourceKind` | Retain | Source category needed to describe the selected input inside S02. |
| `connectionKind` | Retain | Connection classification retained in S02's internal source descriptor. |
| `available` | Retain | Operational availability state supplied to S02 when submitting a frame. |
| `identityStable` | Retain | Qualifies the stability of the source identity in S02's internal descriptor. |
| `nominalFps` | Retain | Source timing metadata used by S02 input information/temporal handling. |
| `backendId` | Retain as opaque metadata | Backend provenance carried into S02's internal descriptor. S02 must not branch on backend-specific implementation details; no backend ID or backend type is part of the S02→S03 contract. |

These fields are metadata about the active input session, not S01 implementation objects or backend handles. The contract does not expose capture classes, device pointers, HWNDs, process IDs, or backend-specific interfaces. Metadata is session-scoped and is not repeated in each frame event.

**Downstream isolation rule:** S02 may use source metadata for input identity, status, presentation, and source-context bookkeeping. The S02→S03 handoff remains source-neutral: S03 receives the normalized algorithm input and only the generic timing/session information explicitly defined by that separate contract. It must not receive `SourceMetadataV1`, `SourceDescriptor`, `sourceName`, `sourceId`, `sourceKind`, `connectionKind`, or `backendId`.

The historical proposal in `documents/contracts/s01-to-s02-acquired-frame-v1.md` that omitted all source metadata is superseded by this V1 decision and the implemented schema. A future removal or semantic change requires a new contract version and coordinated producer/consumer migration.

## 12. Remaining verification work

1. Complete the lifecycle/error-semantics documentation from the current implementation.
2. Record fresh build/CTest and hardware validation separately when performed.

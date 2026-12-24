# s02-adaptor — Adaptor

## 1. Purpose and status

This document is the stage-specific working record for **s02-adaptor**. It describes intended responsibility and provides a place to record modules, contracts, implementation evidence, and decisions.

**Status (source review, 2026-12-24):** S02 processing is implemented in the current v3.1 source. Source inspection is not equivalent to a fresh build or test run.

## 2. Responsibility

Accept acquired frames from s01-inputsource and prepare them for s03-algorithmintegration. The output image contract must be source-neutral: Direct, Recorded, and Webcam inputs that satisfy the same processing profile must produce the same declared output semantics. s03 must not need to know the original input-source type.

Potential concerns: image dimensions, aspect ratio, color space, pixel format, normalization, processing profiles, coordinate transforms, temporal handling, and validation of processing requirements. Source acquisition and source-specific lifecycle remain owned by s01.

These are scope descriptions and potential concerns, not confirmed implementation features.

## 3. Position in the stage sequence

- **Stage number:** 02 of 08
- **Preceding stage:** s01-inputsource
- **Following stage:** s03-algorithmintegration

## 4. Internal module inventory

Record each module owned by this stage. Keep module responsibilities and internal dependencies within this stage.

| Module | Responsibility | Status | Source path |
|---|---|---|---|
| a-adaptor | Contract consumption, profile/input validation, spatial and pixel normalization, temporal handling, coordinate transforms, and normalized-frame production | Implemented; unit-test targets registered | `stages/s02-adaptor/a-adaptor/` and `gui/s02-adaptor/a-adaptor/` |

The Adaptor processing implementation remains in `stages/`; its QWidget presentation component is stored in the matching `gui/` path. Do not list a proposed module as implemented. Add rows only when there is evidence or an explicitly approved design.

## 5. Incoming handoff

The only permitted incoming stage is **s01-inputsource**. Document the receiving contract here, including data structures, identifiers, units, timestamps, ordering, freshness, validity, errors, ownership, and version compatibility.

**Current contract status:** Implemented. S02 consumes the versioned S01→S02 contract through `S01ToS02ContractConsumer`; the root application connects the producer and consumer through `ApplicationRuntimeBridge`. See `contracts/s01-to-s02/` and `app/runtime-bridge/`.

## 6. Outgoing handoff

The only permitted receiving stage is **s03-algorithmintegration**. Document the published output contract here, including data structures, identifiers, units, timestamps, ordering, freshness, validity, errors, ownership, and version compatibility.

**Current contract status:** Implemented. S02 publishes `rod::contracts::s02s03::FrameV1` through `S02ToS03FramePublisher`; S03 consumes the public versioned contract. See `contracts/s02-to-s03/` and `stages/s02-adaptor/a-adaptor/src/S02ToS03FramePublisher.cpp`.

## 7. Internal dependencies and boundaries

- List dependencies between modules owned by this stage.
- Identify external libraries or services only when confirmed by source or an approved design.
- Do not depend on private state, files, memory, or implementation details of another stage.
- Cross-stage exchange must use the single permitted adjacent handoff; do not introduce shortcuts, reverse flow, shared-state bypasses, or side channels.

## 8. Lifecycle, failure handling, and data semantics

Document lifecycle states, resource ownership, cancellation, recovery, error representation, data validity, timing, freshness, sequence identity, and uncertainty where relevant to this stage.

**Current evidence:** `AdaptorProcessor`, `FrameNormalizer`, `TemporalController`, profile validation, and coordinate-transform implementation are present under `stages/s02-adaptor/a-adaptor/src/`; corresponding unit-test targets are registered in its CMake configuration.

## 9. Change impact

When this stage changes:

1. First contain the change within this stage.
2. Determine whether its outgoing contract changes.
3. If it does, review only the immediately following stage, then continue forward one adjacent stage at a time if required.
4. Do not modify preceding stages merely to accommodate a downstream change.

Follow the canonical rules in [Stage Architecture and Information-Flow Rules](../stages.md).

## 10. Implementation and verification record

| Item | Evidence / reference | Status | Date |
|---|---|---|---|
| Processing module | `stages/s02-adaptor/a-adaptor/` | Source implemented; tests registered | 2026-12-24 |
| Incoming S01→S02 contract | `S01ToS02ContractConsumer` and root `ApplicationRuntimeBridge` | Connected in application source | 2026-12-24 |
| Outgoing S02→S03 contract | `S02ToS03FramePublisher` and `contracts/s02-to-s03/` | Versioned publisher implemented | 2026-12-24 |
| Tests | S02 unit-test targets, including consumer and publisher tests | Registered; not freshly executed in this review | 2026-12-24 |

Record exact source paths, commit identifiers, test names, and results. Do not report a check unless it was actually performed.

## 11. Open questions and decisions

Record unresolved requirements, assumptions requiring confirmation, and approved decisions relevant only to this stage. Link shared or architecture-wide decisions to their canonical documents instead of duplicating them.

# s02-adaptor — Adaptor

## 1. Purpose and status

This document is the stage-specific working record for **s02-adaptor**. It describes intended responsibility and provides a place to record modules, contracts, implementation evidence, and decisions.

**Status:** Organizational documentation only. The presence of this document or its stage directory does not prove that any module, contract, or capability is implemented or verified.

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
| a-adaptor | Generic frame adaptation, normalization, profile validation, temporal handling, and coordinate transformation | Copied from develop; integration not verified | stages/s02-adaptor/a-adaptor/; gui/s02-adaptor/a-adaptor/ |

The Adaptor processing implementation remains in `stages/`; its QWidget presentation component is stored in the matching `gui/` path. Do not list a proposed module as implemented. Add rows only when there is evidence or an explicitly approved design.

## 5. Incoming handoff

The only permitted incoming stage is **s01-inputsource**. Document the receiving contract here, including data structures, identifiers, units, timestamps, ordering, freshness, validity, errors, ownership, and version compatibility.

**Current contract status:** Not defined or verified in this document.

## 6. Outgoing handoff

The only permitted receiving stage is **s03-algorithmintegration**. Document the published output contract here, including data structures, identifiers, units, timestamps, ordering, freshness, validity, errors, ownership, and version compatibility.

**Current contract status:** Not defined or verified in this document.

## 7. Internal dependencies and boundaries

- List dependencies between modules owned by this stage.
- Identify external libraries or services only when confirmed by source or an approved design.
- Do not depend on private state, files, memory, or implementation details of another stage.
- Cross-stage exchange must use the single permitted adjacent handoff; do not introduce shortcuts, reverse flow, shared-state bypasses, or side channels.

## 8. Lifecycle, failure handling, and data semantics

Document lifecycle states, resource ownership, cancellation, recovery, error representation, data validity, timing, freshness, sequence identity, and uncertainty where relevant to this stage.

**Current evidence:** Not documented yet.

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
| Modules | None recorded | Not verified | — |
| Incoming contract | None recorded | Not verified | — |
| Outgoing contract | None recorded | Not verified | — |
| Tests and validation | None recorded | Not verified | — |

Record exact source paths, commit identifiers, test names, and results. Do not report a check unless it was actually performed.

## 11. Open questions and decisions

Record unresolved requirements, assumptions requiring confirmation, and approved decisions relevant only to this stage. Link shared or architecture-wide decisions to their canonical documents instead of duplicating them.

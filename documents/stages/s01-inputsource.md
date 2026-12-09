# s01-inputsource — Input Source

## 1. Purpose and status

This document is the stage-specific working record for **s01-inputsource**. It describes intended responsibility and provides a place to record modules, contracts, implementation evidence, and decisions.

**Status:** Organizational documentation only. The presence of this document or its stage directory does not prove that any module, contract, or capability is implemented or verified.

## 2. Responsibility

Acquire frames from the approved input sources and provide a source-neutral acquired-frame handoff to s02-adaptor. Source-specific acquisition and lifecycle behavior remains inside the corresponding source module. Generic image preparation belongs to s02-adaptor.

Potential concerns: source lifecycle, frame acquisition, sequence identifiers, capture timestamps, source-session identity, connection state, and acquisition errors. The frame payload and handoff semantics must not force s03 to know whether the source was Direct, Recorded, or Webcam.

These are scope descriptions and potential concerns, not confirmed implementation features.

## 3. Position in the stage sequence

- **Stage number:** 01 of 08
- **Preceding stage:** None within this stage sequence; this is the entry stage.
- **Following stage:** s02-adaptor

## 4. Internal module inventory

Record each module owned by this stage. Keep module responsibilities and internal dependencies within this stage.

| Module | Responsibility | Status | Source path |
|---|---|---|---|
| a-webcam | Webcam frame acquisition and source-specific lifecycle | Copied from develop; integration not verified | stages/s01-inputsource/a-webcam/; gui/s01-inputsource/a-webcam/ |
| a-recorded | Recorded-media frame acquisition and source-specific lifecycle | Copied from develop; integration not verified | stages/s01-inputsource/a-recorded/; gui/s01-inputsource/a-recorded/ |
| a-direct | Direct frame acquisition and source-specific lifecycle | Copied from develop; integration not verified | stages/s01-inputsource/a-direct/; gui/s01-inputsource/a-direct/ |
| b-sourcecoordinator | Downstream source coordination and process-isolation support; consumes the selected a-tier source implementation | Copied from develop; internal boundary and integration not verified | stages/s01-inputsource/b-sourcecoordinator/; gui/s01-inputsource/b-sourcecoordinator/ |

The `stages/` paths contain capture/coordinator implementation. Related presentation and application entry points are stored in the matching `gui/` paths; the GUI directory does not transfer module ownership. Do not list a proposed module as implemented. Add rows only when there is evidence or an explicitly approved design.

## 5. Incoming handoff

This is the first stage in the defined sequence; it has no incoming handoff from another stage. Record its approved external input sources and their constraints here when defined.

**Current contract status:** Not defined or verified in this document.

## 6. Outgoing handoff

The only permitted receiving stage is **s02-adaptor**. The outgoing contract must carry the acquired image and the necessary source/session, sequence, timestamp, validity, and error metadata. It must not apply algorithm-specific preparation. The exact data structures, units, ordering, freshness, ownership, and version compatibility remain to be documented from the source implementation.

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

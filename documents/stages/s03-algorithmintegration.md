# s03-algorithmintegration — Algorithm Integration

## 1. Purpose and status

This document is the stage-specific working record for **s03-algorithmintegration**. It describes intended responsibility and provides a place to record modules, contracts, implementation evidence, and decisions.

**Status:** The internal AlgorithmConnector and AlgorithmManagement source sets have been copied from the master source snapshot into this stage. Their source presence and CMake registration are recorded below; compilation, tests, and runtime behavior have not yet been verified.

## 2. Responsibility

Integrate and operate algorithm modules through explicit, stable, and versioned interfaces.

Potential concerns: algorithm input/output specifications, adapters, configuration, lifecycle management, error handling, and version compatibility.

These are scope descriptions and potential concerns, not confirmed implementation features.

## 3. Position in the stage sequence

- **Stage number:** 03 of 08
- **Preceding stage:** s02-adaptor
- **Following stage:** s04-visualperception

## 4. Internal module inventory

Record each module owned by this stage. Keep module responsibilities and internal dependencies within this stage.

| Module | Responsibility | Status | Source path |
|---|---|---|---|
| `a-algorithmconnector` | Algorithm-facing input/result contracts, bounded frame delivery, dispatch, worker lifecycle, and connector tests | Source migrated; build/test not verified | `stages/s03-algorithmintegration/a-algorithmconnector/` |
| `b-algorithmmanagement` | Algorithm registry and manager foundation, module contracts, configuration interfaces, and frame-preparation services/tests | Source migrated; build/test not verified | `stages/s03-algorithmintegration/b-algorithmmanagement/` |

Do not list a proposed module as implemented. Add rows only when there is evidence or an explicitly approved design.

## 5. Incoming handoff

The only permitted incoming stage is **s02-adaptor**. Document the receiving contract here, including data structures, identifiers, units, timestamps, ordering, freshness, validity, errors, ownership, and version compatibility.

**Current contract status:** The migrated AlgorithmConnector compile-time interface consumes Adaptor's `NormalizedFrame` contract and FrameCore source/session contracts. This observed dependency is not yet a complete or runtime-verified stage handoff.

## 6. Outgoing handoff

The only permitted receiving stage is **s04-visualperception**. Document the published output contract here, including data structures, identifiers, units, timestamps, ordering, freshness, validity, errors, ownership, and version compatibility.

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
| AlgorithmConnector and AlgorithmManagement source sets | Migrated from master commit `4f478f48497939e587d78c7c42cd778468f5e626` | Source copied; build/test not verified | 2026-12-10 |
| Incoming contract | None recorded | Not verified | — |
| Outgoing contract | None recorded | Not verified | — |
| CMake integration | Stage CMake targets and s01 application references adapted to v3.1 paths | Static path adaptation only; configure/build not run | 2026-12-10 |
| Tests and validation | 12 module unit-test targets registered in CMake; no execution evidence | Not run | 2026-12-10 |

Record exact source paths, commit identifiers, test names, and results. Do not report a check unless it was actually performed.

## 11. Open questions and decisions

Record unresolved requirements, assumptions requiring confirmation, and approved decisions relevant only to this stage. Link shared or architecture-wide decisions to their canonical documents instead of duplicating them.

# s03-algorithmintegration — Algorithm Integration

## 1. Purpose and status

This document is the stage-specific working record for **s03-algorithmintegration**. It describes intended responsibility and provides a place to record modules, contracts, implementation evidence, and decisions.

**Status (source review, 2026-12-24):** AlgorithmConnector, AlgorithmManagement, and the TemplateMatching module are present and integrated into the root application. The S02→S03 integration-test source and CTest registration that existed on `v3.1` are intentionally absent from `mini`. No fresh build or test run was performed for this branch.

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
| `a-algorithmconnector` | Algorithm-facing input/result contracts, bounded frame delivery, dispatch, and worker lifecycle | Source migrated; build/test not verified | `stages/s03-algorithmintegration/a-algorithmconnector/` |
| `b-algorithmmanagement` | Algorithm registry and manager, module contracts, configuration interfaces, frame-preparation services | Implemented; test targets removed from mini | `stages/s03-algorithmintegration/b-algorithmmanagement/` |
| `c-templatematching` | OpenCV Template Matching module, connector, and typed outputs | Implemented; included by S03 CMake and application composition | `stages/s03-algorithmintegration/c-templatematching/` |

Do not list a proposed module as implemented. Add rows only when there is evidence or an explicitly approved design.

## 5. Incoming handoff

The only permitted incoming stage is **s02-adaptor**. Document the receiving contract here, including data structures, identifiers, units, timestamps, ordering, freshness, validity, errors, ownership, and version compatibility.

**Current contract status:** A versioned S02→S03 contract (`contracts/s02-to-s03/`) is consumed by S03. S02 publishes it through `S02ToS03FramePublisher`; the root application submits the published frame to `AlgorithmManager`. The v3.1 integration test `tests/integration/S02ToS03TemplateMatchingTests.cpp` exercised this path; its source and CTest registration are removed from `mini`.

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
| AlgorithmConnector and AlgorithmManagement | Stage source and production CMake targets | Implemented; test targets removed from mini | 2026-12-24 |
| TemplateMatching | `c-templatematching/`, root application registration | Implemented and application-registered; test source removed from mini | 2026-12-24 |
| Incoming S02→S03 contract | `contracts/s02-to-s03/`, S02 publisher, S03 consumer | Versioned runtime path present; integration-test source removed from mini | 2026-12-24 |
| S03→S04 contract | No S04 consumer/source observed | Not implemented | 2026-12-24 |
| Test assets | v3.1 module and integration-test sources | Removed from mini; no CTest registrations remain | 2026-12-24 |

Record exact source paths, commit identifiers, test names, and results. Do not report a check unless it was actually performed.

## 11. Open questions and decisions

Record unresolved requirements, assumptions requiring confirmation, and approved decisions relevant only to this stage. Link shared or architecture-wide decisions to their canonical documents instead of duplicating them.

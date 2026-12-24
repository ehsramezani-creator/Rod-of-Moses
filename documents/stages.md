# Stage Architecture and Information-Flow Rules

## 1. Purpose

The `stages/` directory defines the ordered stages of the overall project process. Each stage represents one distinct phase of responsibility. This document establishes the mandatory rules for stage composition, information exchange, flow direction, dependency boundaries, and change propagation.

These rules apply to every module and artifact placed within a stage. They are architectural constraints, not merely a suggested organizational convention.

GUI source files are physically grouped under the repository-level `gui/` directory by their owning stage/module. This is a presentation-layer organization only: it does not create another stage, change stage ownership, or permit cross-stage communication. See [GUI Organization](gui-organization.md).

## 2. Stage Structure and Internal Modules

1. Each directory directly under `stages/` represents one stage in the overall process.
2. A stage may contain one module or multiple modules.
3. Modules within a stage perform the responsibilities assigned to that stage.
4. A stage owns its internal implementation, internal data handling, and the modules required to fulfil its responsibility.
5. The internal organization of a stage may be expanded or refactored without creating a new stage, provided that its responsibility and external stage contracts remain valid.
6. A module must belong to the stage whose responsibility it primarily implements. A stage must not take ownership of another stage's internal responsibilities.

The current stage sequence is:

1. `s01-inputsource` — Input Source
2. `s02-adaptor` — Adaptor
3. `s03-algorithmintegration` — Algorithm Integration
4. `s04-visualperception` — Visual Perception
5. `s05-worldstate` — World State
6. `s06-decisionplanning` — Decision and Planning
7. `s07-gamecontrol` — Game Control
8. `s08-learningevaluation` — Learning and Evaluation

## 2.1 Current v3.1 implementation snapshot

Static source and CMake inspection of branch `v3.1` on 2026-12-24 found the following. This is an implementation inventory, not a claim that a fresh build, test run, GUI session, or hardware check was performed.

| Stage | Source status observed | Boundary status observed |
|---|---|---|
| S01 Input Source | Direct, Recorded, Webcam, source coordinator, and publisher source present | S01→S02 contract and root-owned runtime bridge are present |
| S02 Adaptor | Contract consumer, processing, normalization, temporal handling, coordinate transforms, and publisher present | Consumes S01→S02 and publishes versioned S02→S03 |
| S03 Algorithm Integration | AlgorithmConnector, AlgorithmManagement, and TemplateMatching source present; TemplateMatching is registered by the application | Consumes S02→S03; no implemented S03→S04 receiver/contract was identified |
| S04 Visual Perception | No implementation source identified; placeholder only | Not implemented |
| S05 World State | No implementation source identified; placeholder only | Not implemented |
| S06 Decision and Planning | No implementation source identified; placeholder only | Not implemented |
| S07 Game Control | No implementation source identified; placeholder only | Not implemented |
| S08 Learning and Evaluation | No implementation source identified; placeholder only | Not implemented |

CMake test targets are registered for parts of S01-S03. Registration is not evidence that those tests currently pass. Use commit-specific CI evidence or an explicitly executed local test run for verification claims. The current stage-specific records are [S01](stages/s01-inputsource.md), [S02](stages/s02-adaptor.md), and [S03](stages/s03-algorithmintegration.md).

## 3. Strict Adjacent-Stage Communication

Communication between stages is restricted to immediately adjacent stages.

- A stage may receive information only from the immediately preceding stage.
- A stage may send information only to the immediately following stage.
- A stage must not communicate directly with any non-adjacent stage.
- No stage may bypass an intervening stage, even when a direct connection appears technically simpler.
- A stage must not read or write another non-adjacent stage's internal state, files, memory, or implementation details as a substitute for an explicit adjacent-stage handoff.

For example:

- `s01` may send information to `s02`; it must not send information directly to `s03` or any later stage.
- `s02` may receive information from `s01` and send information to `s03`; it must not communicate directly with `s04` or any other non-adjacent stage.
- `s05` may receive information from `s04` and send information to `s06`; it must not communicate directly with `s03` or `s07`.

This restriction applies regardless of the communication mechanism. Direct function calls, shared-state access, databases, files, message queues, event buses, network interfaces, or other mechanisms must not be used to create a non-adjacent stage connection.

A stage may freely coordinate its own modules according to its internal design. The adjacent-stage restriction governs communication across stage boundaries.

## 4. One-Way Information Flow

Information must move strictly forward through the numbered stage sequence:

`s01 → s02 → s03 → s04 → s05 → s06 → s07 → s08`

The following rules are mandatory:

1. Information may move only from a lower-numbered stage to the immediately following higher-numbered stage.
2. Reverse information transfer is prohibited. A higher-numbered stage must not send information to a lower-numbered stage.
3. There must be no shortcut connection between stages separated by one or more intervening stages.
4. A stage must not depend on information obtained directly from a later stage.
5. Each handoff must cross exactly one stage boundary.

Consequently, the stage sequence forms a one-way chain. It does not contain backward paths, loops, lateral links, or bypass routes.

Stage `s01` is the beginning of this stage sequence and has no preceding stage within it. Stage `s08` is the final stage and has no following stage within it.

## 5. Stage Responsibilities

The following descriptions identify the intended responsibility of each stage. They describe architectural scope and do not claim that the corresponding functionality has already been implemented.

### 5.1 `s01-inputsource/` — Input Source

Responsible for acquiring frames from the approved input-source modules: Webcam, Recorded, and Direct. Each source module owns its source-specific acquisition and lifecycle implementation. The stage coordinates those modules and publishes source-neutral acquired-frame information to the next stage.

The outgoing handoff may preserve source/session identity, sequence identifiers, capture timestamps, connection/lifecycle state, validity, and acquisition errors as metadata. It must not perform Adaptor's generic image preparation or make the output contract depend on which source produced the frame.

The source modules `a-webcam`, `a-recorded`, and `a-direct` form the parallel entry tier. The downstream `b-sourcecoordinator` module consumes the selected source implementation and coordinates source operation. Its directory name reflects this serial dependency position; its source and CMake integration are present; build and runtime behavior require separate verification.

Its stage output is handed only to `s02-adaptor`.

### 5.2 `s02-adaptor/` — Adaptor

Responsible for accepting the source-neutral frame handoff from s01 and preparing image data for s03. The prepared image contract must be independent of whether the original frame came from Direct, Recorded, or Webcam.

Potential concerns include dimensions, aspect ratio, color space, pixel format, normalization, profile validation, temporal handling, coordinate transforms, and validation of processing requirements. Source-specific acquisition behavior belongs to s01 and must not leak into s03's input contract.

It receives information only from `s01-inputsource` and hands its prepared, source-neutral output only to `s03-algorithmintegration`.

### 5.3 `s03-algorithmintegration/` — Algorithm Integration

Responsible for integrating and operating algorithm modules through explicit, stable, and versioned interfaces.

Potential concerns include algorithm input/output specifications, adapters, configuration, lifecycle management, error handling, and version compatibility.

It receives information only from `s02-adaptor` and hands its output only to `s04-visualperception`.

### 5.4 `s04-visualperception/` — Visual Perception

Responsible for turning algorithm results and available visual evidence into structured information about what is visually observable.

Potential concerns include detection, classification, localization, tracking, interface elements, characters, objects, and visual events.

It receives information only from `s03-algorithmintegration` and hands its output only to `s05-worldstate`.

### 5.5 `s05-worldstate/` — World State

Responsible for maintaining a coherent, time-aware representation of the environment based on the information received from the preceding stage.

Potential concerns include entities, positions, properties, relationships, short-term history, uncertainty, data freshness, and reconciliation of observations.

It receives information only from `s04-visualperception` and hands its output only to `s06-decisionplanning`.

### 5.6 `s06-decisionplanning/` — Decision and Planning

Responsible for transforming the received world-state information and defined objectives into decisions and action plans.

Potential concerns include goals, priorities, constraints, behavior selection, action sequencing, and plan revision based on information available within this stage.

It receives information only from `s05-worldstate` and hands its output only to `s07-gamecontrol`.

### 5.7 `s07-gamecontrol/` — Game Control

Responsible for translating received action plans into control commands and managing their execution.

Potential concerns include keyboard and mouse input, command mapping, timing, safety constraints, emergency stopping, and recording execution outcomes.

It receives information only from `s06-decisionplanning` and hands its output only to `s08-learningevaluation`.

### 5.8 `s08-learningevaluation/` — Learning and Evaluation

Responsible for evaluating the information and outcomes delivered by the preceding stage and maintaining evaluation-related results within its own responsibility.

Potential concerns include evaluation datasets, metrics, error records, performance analysis, comparative experiments, and learning/evaluation artifacts.

It receives information only from `s07-gamecontrol`. It is the terminal stage in this sequence. Its information must not be sent backward to earlier stages through the stage architecture.

## 6. Change Propagation and Compatibility

Changes must be managed in the direction of the information flow.

1. When a stage is modified, edited, or extended, the change must first be contained within that stage.
2. Determine whether the change alters the information, format, meaning, timing, guarantees, or contract delivered to the next stage.
3. If the change affects the next stage, update that immediately following stage only as needed to maintain compatibility.
4. If that downstream update changes the information it provides to its own successor, continue the compatibility review forward, one adjacent stage at a time.
5. Modify only the original stage and those downstream stages that are demonstrably affected.
6. Do not modify preceding stages merely to accommodate a change made in a later stage.
7. Do not make unrelated changes to downstream stages when their contracts and behavior remain compatible.
8. Preserve the adjacent-only communication rule throughout every change and migration.

A change in an earlier stage may therefore require compatible updates in one or more later stages. Such updates must propagate sequentially across adjacent boundaries; they must never create a direct connection that skips a stage.

A change in a later stage must not cause an upstream change under this architecture. If a desired feature appears to require information to travel backward, it must not be implemented as a reverse stage connection. The design must be reconsidered within the existing forward-flow constraints, or the Project Owner must explicitly revise the architecture rules before implementation.

## 7. Stage Contracts and Handoffs

Every boundary between adjacent stages must have an explicit handoff contract.

A contract should define, as applicable:

- The information supplied by the preceding stage.
- The information expected by the receiving stage.
- Data structures, formats, units, and identifiers.
- Ordering, timing, and freshness guarantees.
- Validity conditions and error representation.
- Versioning and compatibility expectations.
- Ownership and lifecycle of transferred data.

The receiving stage must depend on the published contract, not on the internal implementation of the preceding stage.

A contract belongs to the boundary between two adjacent stages. It must not be used to establish a hidden dependency on a non-adjacent stage.

## 8. Prohibited Architecture Patterns

The following patterns violate this document:

- A direct connection from `s01` to `s03`, bypassing `s02`.
- A direct connection from `s02` to `s05`, bypassing `s03` and `s04`.
- A direct connection from any stage to a non-adjacent stage.
- Sending information from a higher-numbered stage to a lower-numbered stage.
- A feedback loop from `s08` to `s01` or any other earlier stage.
- A shared global data store used by stages to bypass adjacent handoffs.
- A stage accessing another stage's private implementation or internal state.
- Updating upstream stages solely because a downstream stage has changed.

## 9. Documentation and Repository Organization

1. Keep stage-specific modules, contracts, and implementation material inside the directory of the stage that owns them.
2. Keep architecture-wide rules and decisions in `documents/`.
3. Use lowercase English names for new files and directories. Separate words with hyphens (`-`).
4. Use Markdown (`.md`) for human-readable architecture and technical documentation.
5. Encode text files as UTF-8 and prefer LF line endings.
6. Avoid maintaining competing copies of the same authoritative contract. Identify its canonical location and link to it where needed.
7. Distinguish clearly between implemented functionality, verified behavior, approved design, and proposals.
8. A directory or placeholder such as `.gitkeep` does not demonstrate that a stage or module has been implemented.

## 10. Architecture Change Control

The rules in this document are mandatory for work within the current stage architecture.

Any proposal to change the stage order, add or remove a stage, permit non-adjacent communication, introduce reverse information flow, or change the change-propagation direction requires explicit Project Owner approval before implementation.

A proposal must explain the reason for the change, affected stages, boundary contracts, compatibility impact, and migration approach. Until approval is given, the rules in this document remain in force.

## 11. Current Structure Versus Implementation Status

The presence of the eight stage directories establishes the repository's organizational structure only. It does not establish that any stage, module, contract, or end-to-end capability has been implemented, tested, or accepted.

Implementation and verification status must be recorded separately and supported by evidence tied to the relevant files and commit.

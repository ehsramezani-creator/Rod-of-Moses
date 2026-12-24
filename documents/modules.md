# Module Architecture and Relationship Rules

## 1. Purpose

This document defines what a module is, how modules may relate to one another, and how project-wide shared resources are organized.

These rules complement [Stage Architecture and Information-Flow Rules](stages.md). A stage defines a phase of responsibility in the overall project. A module is a unit of responsibility within a stage, unless it is one of the project-wide Common Modules defined in this document.

This document describes the approved organizational model. It does not claim that any module, shared component, dependency, or capability has been implemented or verified.

## 2. Definition and Ownership of a Module

1. A module is an independently identifiable unit that owns one primary responsibility.
2. A module may consist of one source file or multiple files, as required by its responsibility.
3. Files belonging to a module should be organized together under that module's directory.
4. A module must have a clear responsibility and an identifiable boundary.
5. A module must not take ownership of responsibilities assigned to another module.
6. A module located inside a stage belongs to that stage and must serve the responsibility of that stage.
7. A module's internal files and implementation are private to that module unless an explicit interface or contract makes selected functionality available to other modules.
8. The presence of a module directory or placeholder file does not establish that the module is implemented.

### 2.1 Module Index and Dependency Tiers

Module directory names use the form `<letter>-<module-name>`. The leading letter identifies the module's position in the stage's internal serial dependency flow.

| Prefix | Position | Dependency rule |
|---|---|---|
| `a-` | Entry tier | The module has no required input from another stage-local module in this serial flow. Its output may be consumed by a later tier. |
| `b-` | Second tier | The module consumes information or an output produced by one or more `a-` modules. |
| `c-` | Third tier | The module consumes information or an output produced by one or more `b-` modules. |
| `d-` and later | Subsequent tiers | Each tier consumes the relevant output of the immediately preceding serial tier. |

The rules are:

1. Modules with the same letter prefix are designated as parallel peers at the same dependency tier. They must not require one another's outputs, private state, or execution results.
2. Multiple modules may share a tier and operate independently. Parallel describes dependency independence, not simultaneous execution.
3. A later-letter module is serially downstream of the preceding tier when it consumes that tier's output. A downstream module may consume outputs from one or more parallel modules in the preceding tier.
4. A module that consumes an earlier tier and then produces information for a later tier is named according to its own downstream position. For example, a module consuming `a-` outputs and publishing a new output for the next tier is a `b-` module.
5. Assign letters from the actual dependency direction, not from file order, implementation language, or perceived importance. If source inspection shows a dependency between two modules with the same letter, their classification and names must be corrected.
6. The letter identifies the module's tier within one stage; it does not replace the explicit input/output contract or prove that the implementation is complete.

For `s01-inputsource`, `a-direct`, `a-recorded`, and `a-webcam` are the parallel input-source tier. `b-sourcecoordinator` is the downstream coordination tier: the current source factory and application wiring consume the selected source implementation. This does not mean all three sources are processed simultaneously; the selected source depends on the active input configuration.

Common Modules are not assigned an `a-`, `b-`, or later stage-local prefix. They are shared resources outside `stages/`, not nodes in a stage's serial module flow.

## 3. Relationships Between Modules Within Stages

The relationships between modules within a stage are classified into the following three types.

### 3.1 Parallel Relationship

Two or more modules have a **Parallel** relationship when their responsibilities and operation are independent.

The intended characteristics are:

- A module does not require another parallel module's output, internal state, or execution result to perform its own responsibility.
- A change to one module should not require a change to another parallel module, provided their separately defined external contracts remain unchanged.
- Failure, pause, or unavailability of one module should not inherently prevent another parallel module from performing its independent responsibility.
- Parallel modules may operate at the same time or at different times. The term describes independence, not a requirement for simultaneous execution.

If modules exchange required information or depend on one another's internal state, they are not fully independent and must not be classified as Parallel.

### 3.2 Serial Relationship

Two modules have a **Serial** relationship when information produced by one module is used as input by another module.

The intended characteristics are:

- The upstream module produces a defined output.
- The downstream module consumes that output as part or all of its input.
- The information contract between them must be explicit.
- The dependency establishes an order: the required output must be available before the dependent processing can use it.
- Changes to the output's structure, meaning, format, timing, or guarantees require a compatibility review of the directly dependent module.

A serial relationship describes information dependency and does not, by itself, prescribe a particular implementation mechanism.

### 3.3 Common Module Relationship

A **Common Module** provides shared code or third-party libraries that multiple modules can reuse.

Common Modules are project-wide shared resources. Their two directories are grouped under the top-level `comfile/` container, outside `stages/`; neither the container nor its children are stages in the stage sequence.

The `comfile/` container consists of exactly these two sibling parts:

#### 3.3.1 Common Module Code

`comfile/common-module-code/` contains project-authored code that is reusable by multiple modules.

Its purpose is to:

- Keep a single authoritative copy of reusable project code.
- Prevent the same implementation from being copied into multiple modules.
- Provide shared functionality through clearly defined interfaces.
- Allow consuming modules to reuse the shared implementation instead of maintaining separate duplicate versions.

Code should be placed here only when it is genuinely shared. Code that serves only one module belongs to that module.

Common Module Code must remain independent of the private implementation and special requirements of its consumers. It must not depend on a stage-specific module in a way that creates a reverse or circular dependency.

#### 3.3.2 Common Module Lib

`comfile/common-module-lib/` contains ready-made third-party libraries and their required library files used by the project, rather than project-authored shared implementation.

Examples include library files and runtime binaries supplied by external projects such as Qt and OpenCV, including DLL files where required by the supported application environment.

Its purpose is to:

- Keep the project's externally obtained library files in one designated location.
- Avoid maintaining unnecessary duplicate copies of the same library files across modules.
- Provide a consistent shared location from which modules and the application can use the required libraries.

The use of a library from this directory does not transfer ownership of that library to the project. Its origin, version, license, platform/architecture compatibility, and applicable distribution requirements must be respected and documented where relevant.

Do not place project-authored reusable code in Common Module Lib; that belongs in Common Module Code. Do not place third-party library binaries in Common Module Code.

## 4. Common Module Usage and Dependency Rules

1. Any module that needs an approved shared component may use it from the relevant Common Module part.
2. A consuming module must use the shared canonical copy rather than creating and maintaining a duplicate implementation or library copy without a documented technical reason.
3. Common Modules provide resources to consumers; they must not rely on the consumers' private implementation.
4. Common Module Code must not depend on a stage-specific module or on a consumer in a way that creates a circular dependency.
5. A Common Module is not an additional stage and does not receive or forward information as a stage in the `s01` through `s08` sequence.
6. Use of a Common Module does not permit one stage to communicate directly with a non-adjacent stage. The adjacent-stage information-flow rules remain in force.
7. Shared code must have a clear owner, documented interface, and compatibility expectations appropriate to its consumers.
8. A shared library dependency must be identifiable by its source, version, and applicable license. Library loading and deployment requirements must be handled consistently with the project's supported environments.
9. Changes to a Common Module must trigger a review of its direct consumers. Review further consumers only when an affected contract or behavior propagates to them.
10. A Common Module must not become a general dumping ground. Each item must have a clear reuse purpose and belong to either Common Module Code or Common Module Lib.

## 5. Module Interfaces and Internal Boundaries

Modules should interact through explicit interfaces and documented contracts rather than by reaching into one another's private implementation.

Where applicable, a module contract should identify:

- The module's responsibility and ownership.
- Inputs and outputs, including data structures, formats, units, and identifiers.
- Required and optional dependencies.
- Lifecycle and resource ownership.
- Ordering, timing, and freshness expectations.
- Error and failure representation.
- Compatibility and versioning expectations.

The contract should expose only what consumers need. Internal implementation details should remain changeable without forcing unrelated modules to change.

## 6. Change Impact and Compatibility

When a module changes:

1. First contain the change within the module.
2. Determine whether its published interface, output, behavior, or guarantees have changed.
3. If a direct consumer is affected, update or adapt that consumer only as required for compatibility.
4. Continue reviewing downstream consumers only when the changed consumer's own published output or contract is affected.
5. Do not modify independent parallel modules without a demonstrated dependency or compatibility reason.
6. For a change to Common Module Code or Common Module Lib, identify the modules that consume the changed shared item and review their compatibility.
7. Do not use a shared-resource change to create a prohibited cross-stage connection or reverse information flow.

A change to an internal file that does not alter a module's externally used behavior or contract should not automatically require changes to other modules.

## 7. Relationship Classification

Use the following definitions when documenting module relationships:

| Relationship | Meaning | Dependency |
|---|---|---|
| Parallel | Modules perform independent responsibilities. | No required dependency on one another's output or private state. |
| Serial | One module's output is consumed by another module. | Explicit information dependency and processing order. |
| Common Module | Modules reuse project-authored shared code or third-party libraries held outside `stages/`. | Dependency on a shared resource, not a stage-to-stage communication path. |

These classifications describe different architectural concerns. A module may, for example, be serially connected to one module while independently operating in parallel with another. Common Module usage may also coexist with either relationship.

## 8. Repository Organization

The intended high-level organization is:

~~~text
repository/
├── documents/
│   ├── stages.md
│   ├── modules.md
│   ├── stages/
│   └── contracts/
├── contracts/
│   ├── s01-to-s02/
│   └── s02-to-s03/
├── app/
│   ├── desktop/
│   └── runtime-bridge/
├── tests/
│   └── integration/
├── comfile/
│   ├── common-module-code/
│   │   └── frame-core/
│   └── common-module-lib/
├── gui/
│   ├── s01-inputsource/
│   ├── s02-adaptor/
│   └── s03-algorithmintegration/
└── stages/
    ├── s01-inputsource/
    │   ├── a-webcam/
    │   ├── a-recorded/
    │   ├── a-direct/
    │   └── b-sourcecoordinator/ (downstream coordination tier)
    ├── s02-adaptor/
    │   └── a-adaptor/
    ├── s03-algorithmintegration/
    ├── s04-visualperception/
    ├── s05-worldstate/
    ├── s06-decisionplanning/
    ├── s07-gamecontrol/
    └── s08-learningevaluation/
~~~

This is a high-level organizational map, not an exhaustive file listing. `contracts/` contains adjacent-stage public contracts; `app/` contains root application composition and the runtime bridge; `tests/` contains cross-module integration tests. `comfile/common-module-code/frame-core/` contains shared FrameCore code, while `comfile/common-module-lib/` is reserved for third-party libraries. The `gui/` directory holds UI source files grouped by owning stage/module. Current CMake wiring is present, but a fresh build/test result is not claimed here.

## 9. Architecture Change Control

The following changes require explicit Project Owner approval before implementation:

- Changing the definition or permitted relationship types of modules.
- Moving a module's responsibility across stage boundaries.
- Introducing a dependency that violates the stage communication or information-flow rules.
- Changing the two-part Common Module structure or placing it inside the stage sequence.
- Introducing a dependency from Common Module Code to a stage-specific module.
- Changing a published module contract in a way that materially affects other modules.

Proposals must identify the reason, affected modules and stages, dependency direction, contract impact, and migration approach.

## 10. Implementation and Verification Status

This document establishes architectural and organizational rules. Current source and CMake evidence for S01-S03 is summarized in the implementation snapshot below. That evidence does not establish that the latest branch HEAD builds or that all registered tests pass; use commit-specific CI or a freshly executed local check.

Record implementation and verification evidence against the actual files, relevant commit, and checks performed.


## 6. Implementation snapshot — v3.1

The rules above describe the architecture; this snapshot records the source state on the v3.1 revision reviewed on 2026-12-24. The `mini` branch retains production source but intentionally removes test source files and CTest registrations; test-related status in this historical snapshot must not be read as active on `mini`.

| Stage | Source evidence | Repository status |
|---|---|---|
| S01 — InputSource | Direct, Recorded, Webcam, source coordinator, process-isolation components, and S01→S02 publisher | Production source retained; test assets removed from mini |
| S02 — Adaptor | Contract consumer, processing/profile validation, frame normalization, temporal controller, coordinate transforms, S02→S03 publisher | Production source retained; test assets removed from mini |
| S03 — Algorithm Integration | AlgorithmConnector, AlgorithmManagement, TemplateMatching module | Production source retained; test assets removed from mini |
| S04 — Visual Perception | Stage directory contains only `.gitkeep` | No implementation source observed |
| S05 — World State | Stage directory contains only `.gitkeep` | No implementation source observed |
| S06 — Decision Planning | Stage directory contains only `.gitkeep` | No implementation source observed |
| S07 — Game Control | Stage directory contains only `.gitkeep` | No implementation source observed |
| S08 — Learning Evaluation | Stage directory contains only `.gitkeep` | No implementation source observed |

The root application composition connects the S01→S02 producer/consumer path
through `ApplicationRuntimeBridge`. S02 publishes normalized frames through
the versioned `S02ToS03FrameV1` contract, which is consumed by S03. This
snapshot is based on source/CMake inspection; it is not a claim that the current
branch was freshly built or that all registered tests were executed.

This section is an implementation inventory, not a change to the normative
stage or module dependency rules.

# Architecture Principles — Responsibility and Dependency Boundaries

**Document type:** Project-wide architectural rules  
**Applies to:** All modules, source files, classes, interfaces, tests, and build configuration in Rod-of-Moses  
**Status:** Normative project guidance  
**Scope:** All project code, including `Modules/01-InputSource` and future modules

## 1. Purpose

This document defines two foundational rules for the architecture of Rod-of-Moses:

1. Every file and class must have a cohesive, clearly identifiable responsibility.
2. Every module must have a small, explicit, and controlled set of dependency categories.

The purpose is to keep the codebase understandable, replaceable, testable, and maintainable as the project grows. These rules apply to the whole project, not only to the input-source module.

They are architectural rules, not line-count targets. A design must not be fragmented merely to make files smaller or to make a dependency diagram look simpler.

## 2. Principle A — One primary responsibility per file and class

### 2.1 File responsibility

Every source or header file must have one primary responsibility.

A file may contain multiple related functions, methods, types, or declarations when they collectively implement or define that one responsibility.

**One responsibility per file does not mean one function per file.**

For example, a recorded-video source implementation may keep its open, read, metadata, position, and seek operations together when they are cohesive parts of the recorded-source abstraction.

A file should be reconsidered when its contents have unrelated responsibilities or independent reasons to change.

### 2.2 Class responsibility

Every class must have one primary reason to change.

A class should not combine unrelated roles such as:
- User-interface construction and device-specific capture implementation.
- Recorded-media decoding and webcam device discovery.
- Process supervision and application-window presentation.
- Generic frame contracts and a particular input source's private implementation.

A class may expose several operations when those operations serve the same cohesive role.

### 2.3 Refactoring without fragmentation

When a file or class contains multiple responsibilities:

1. Identify the responsibilities and the reasons each one changes.
2. Find the natural ownership boundary for each responsibility.
3. Extract a component only when it has a clear purpose, name, and useful boundary.
4. Keep closely related operations together.
5. Preserve existing behavior and public contracts unless a contract change is explicitly required.
6. Avoid introducing extra indirection, trivial wrapper files, or unnecessary interfaces.

Do not split code solely because:
- A file is long.
- A file contains many functions.
- A class has several methods.
- A particular line-count target would otherwise be exceeded.

File length and function length are useful review signals, but cohesion and change responsibility are the deciding criteria.

### 2.4 Refactoring acceptance criteria

A responsibility-based refactoring is acceptable when it:
- Makes ownership and the reason for change clearer.
- Preserves or deliberately updates the relevant contracts.
- Does not create unnecessary dependencies between components or modules.
- Does not duplicate existing abstractions.
- Does not create a large number of trivial or narrowly artificial files.
- Can be verified with appropriate tests and build checks.

## 3. Principle B — Three permitted dependency categories per module

A module may depend directly on only the following three categories.

### Category 1 — Its own files

Files that belong to the same module and implement its internal behavior.

Examples:
- A source module's private implementation files.
- Internal helpers and private types owned by that module.
- Private headers that are not exposed as another module's API.

A module owns these files and may organize them into internal subdirectories as needed.

### Category 2 — Project-owned shared files and contracts

Files intentionally designed and maintained for use across module boundaries.

Examples may include:
- Shared contracts and interfaces.
- Common data types and value objects.
- Shared utilities with genuinely cross-module responsibilities.
- Common infrastructure that is independent of the private implementation of its consumers.

For the input-source architecture, `B-Common` is an example of a project-owned shared area.

A file is not shared merely because it is placed in a directory named `Common`, `Shared`, or a similar name. Its responsibility and dependency direction must make it genuinely reusable.

Shared code must:
- Have a clearly documented shared purpose.
- Avoid depending on the private implementation of any consuming module.
- Avoid containing logic that belongs exclusively to one input-source module.
- Avoid becoming a dumping ground for unrelated helpers.
- Expose only the declarations and behavior that consumers actually need.

### Category 3 — External libraries and platform-provided facilities

Libraries, runtimes, frameworks, and APIs that are not project-owned source files.

Examples include:
- Qt.
- OpenCV.
- The C++ standard library and standard runtime.
- Approved third-party libraries.
- Operating-system APIs and platform facilities, such as Windows APIs and Media Foundation.

External dependencies must still be controlled. A module must not add a new external dependency without a clear technical reason and an appropriate build/configuration change.

Where a dependency is likely to be replaced, or where exposing it would couple unrelated modules to its implementation, use a project-owned contract or adapter at the appropriate boundary. Do not create wrappers around every external function without a real architectural benefit.

## 4. Dependency boundaries between modules

### 4.1 No direct dependency on another module's private implementation

A module must not include, call, link against, or otherwise rely on another module's private implementation files.

For example, within the input-source architecture:

- `A-Direct` may depend on its own files, approved `B-Common` contracts/utilities, and external dependencies.
- `A-Recorded` may depend on its own files, approved `B-Common` contracts/utilities, and external dependencies.
- `A-Webcam` may depend on its own files, approved `B-Common` contracts/utilities, and external dependencies.
- None of these source modules may directly depend on another source module's private implementation.

A source module must not include another source module's internal header simply because the required function or type is convenient to access.

### 4.2 Shared code must not depend on its consumers

A shared component must not depend on the private implementation of a module that consumes it.

For example, `B-Common` must not include or call private implementation files from `A-Direct`, `A-Recorded`, or `A-Webcam`.

If shared infrastructure needs source-specific behavior, define an appropriate contract and let the source-specific module implement that contract. The shared component should depend on the contract, not on a concrete private implementation.

### 4.3 Application composition root

An application or composition root is a deliberate integration boundary. Its role may include creating module objects, selecting implementations, connecting public interfaces, and coordinating application-level workflows.

It may therefore depend on the **public interfaces** of multiple modules when required to assemble the application.

This is not permission for the application to include or manipulate arbitrary private implementation details. Source-specific capture behavior must remain owned by its source module; shared behavior must remain owned by the shared component that defines it.

Keep composition and orchestration separate from the internal implementation of the modules being composed.

### 4.4 No circular dependencies

Dependencies must have a clear direction and must not form cycles.

Examples of prohibited structures include:
- Module A depends on Module B while Module B depends on Module A.
- Shared code depends on a consumer that itself depends on the shared code.
- Two components repeatedly call into each other's private implementation to complete one operation.

When two components need to cooperate, identify the contract owner and establish a one-directional dependency through that contract.

## 5. Dependency direction and ownership

The intended general direction is:

```text
Application / Composition Root
        |
        | uses public module interfaces to assemble the application
        v
+-------------------+  +-------------------+  +-------------------+
| Module A          |  | Module B          |  | Module C          |
| Own implementation|  | Own implementation|  | Own implementation|
+---------+---------+  +---------+---------+  +---------+---------+
          |                      |                      |
          +----------------------+----------------------+
                                 |
                                 v
                    Project-owned shared contracts
                    and shared infrastructure
                                 |
                                 v
                    External libraries and OS APIs
```

This diagram illustrates dependency boundaries, not a requirement that every module must depend on every shared component or that every external library must be accessed through shared code.

The following rules apply:

1. A module may use only the shared contracts and facilities it actually needs.
2. Shared code must not depend on the private implementation of its consumers.
3. Public interfaces must be intentionally exposed; private headers must remain private.
4. A module must not gain a dependency merely because another module already uses that dependency.
5. The build system must reflect the intended boundary between public and private dependencies.

## 6. External dependency control

External libraries are permitted, but their use must be explicit and justified.

Before adding or expanding an external dependency:

1. Identify the functionality that requires it.
2. Check whether an already-approved project dependency or platform facility provides the required functionality.
3. Identify which module owns the dependency.
4. Prefer private build/link dependencies when consumers do not need the dependency in their public interface.
5. Avoid exposing external-library types in shared public contracts unless that coupling is intentional and justified.
6. Document significant dependencies and any platform or version constraints.
7. Consider how the dependency affects deployment, runtime loading, testing, and replacement.

A module may use Qt, OpenCV, the C++ standard library, or operating-system APIs directly when that is appropriate for its responsibility. The three-category rule does not require every external call to pass through `B-Common`.

## 7. Review checklist

Review every new module, new dependency, and significant refactoring against this checklist.

### Responsibility

- [ ] Does every changed file have one clear primary responsibility?
- [ ] Does every changed class have one primary reason to change?
- [ ] Are the functions in each file cohesive?
- [ ] Has splitting been avoided where it would create trivial files or unnecessary indirection?
- [ ] Is each responsibility owned by the correct module?

### Dependency categories

- [ ] Does each module depend only on its own files, project-owned shared files/contracts, and approved external/platform dependencies?
- [ ] Are all project-owned shared dependencies intentionally designed for cross-module use?
- [ ] Are dependencies on another module's private implementation absent?
- [ ] Does shared code avoid depending on its consumers?
- [ ] Are public interfaces distinguished from private implementation headers?

### Dependency direction

- [ ] Is the dependency direction clear?
- [ ] Are circular dependencies absent?
- [ ] Is application-level composition limited to public module interfaces and orchestration?
- [ ] Are new external dependencies justified and reflected correctly in the build system?

### Verification

- [ ] Have relevant build targets and tests been run?
- [ ] Have include paths, link dependencies, and public/private target settings been reviewed?
- [ ] Has the final dependency change been inspected for unintended transitive coupling?

A checklist item must not be marked as passed without checking the relevant source or build configuration. If a rule cannot be verified, record it as unverified rather than assuming compliance.

## 8. Enforcement and continuous validation

These principles should be enforced through code review and, where practical, automated checks.

Potential automated checks include:
- Scanning project-owned include directives for cross-module private-header access.
- Reviewing CMake target dependencies and public/private link visibility.
- Detecting dependency cycles between defined modules or targets.
- Checking that shared components do not include module-private paths.
- Maintaining an explicit allowlist for intentional platform-specific or exceptional dependencies.

Automation must understand the repository's actual module and public/private-header layout. A text search alone may produce false positives or miss generated, indirect, or build-system dependencies.

Exceptions must be explicit, narrowly scoped, technically justified, and documented. An exception must not silently become a general dependency rule.

## 9. Exceptions and architectural decisions

An exception is acceptable only when the intended architecture cannot reasonably meet a concrete requirement without it.

Every exception must document:
- The affected module, file, target, or dependency.
- The rule that is being relaxed.
- The technical reason.
- Why a contract-based or lower-coupling alternative is unsuitable.
- The scope and expected lifetime of the exception.
- Any follow-up work needed to remove or reassess it.

Do not use an exception to avoid a reasonable module boundary or to make a short-term implementation shortcut permanent.

## 10. Relationship to other project rules

This document defines project-wide responsibility and dependency boundaries.

`Documents/01-Power-of-10.md` defines additional code-level review and editing guidance, including function complexity, scope, memory, control flow, and verification.

Apply both documents together:
- This document governs responsibility ownership and module dependency boundaries.
- The Power of 10 guide governs relevant source-code construction and review practices.

Neither document justifies changing behavior, weakening tests, or breaking a public contract without an explicit technical decision.

## 11. Governing rule

When there is uncertainty about where code belongs or which dependency is permitted, answer these questions before implementing it:

1. Which component owns this responsibility?
2. What is the primary reason this file or class would change?
3. Is the dependency within one of the three permitted categories?
4. Does the dependency point toward an appropriate public contract rather than another module's private implementation?
5. Does the design preserve one-way dependencies without unnecessary fragmentation?

If these questions cannot be answered clearly, the design is not ready to be implemented.

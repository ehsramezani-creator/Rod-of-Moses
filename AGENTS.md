# AGENTS.md — Rod-of-Moses v3

This file provides repository-specific instructions for AI coding agents and automated development tools working in the `v3` branch.

## 1. Project context

Rod-of-Moses is being developed as a modular computer-vision and game-agent system. The `v3` branch is an intentionally separate architecture/design workspace. Its current tree is an early scaffold, not a complete or buildable application.

At the time this file was written, the tracked v3 tree contains:

- `Documents/01-Power-of-10.md`
- `Modules/01-InputSource/A-Direct/` and its implementation/documentation files
- `.github/workflows/v3-direct-validation.yml`

Do not assume that directories or modules described in future plans already exist. Inspect the current branch tree, source files, CMake files, and tests before making implementation claims or changes.

## 2. Instruction priority and scope

Apply instructions in this order:

1. Explicit instructions in the current user request.
2. The nearest applicable `AGENTS.md` in the directory hierarchy.
3. This repository-level `AGENTS.md`.
4. Relevant project documentation and established source conventions.

A more specific instruction does not authorize violating an explicit user request. If two applicable instructions genuinely conflict and the user's intent is not clear, stop and ask one focused question rather than guessing.

These instructions apply to `v3`. Do not assume that historical instructions or layouts from `develop`, `master`, or older branches describe the current v3 architecture.

## 3. Branch and Git safeguards

- Perform v3 work on the `v3` branch unless the user explicitly directs otherwise.
- Do not commit v3 work to `develop` or `master`.
- Treat `develop` as the continuing development branch and `master` as the stable branch. Do not make direct development edits on `master`.
- Do not merge, promote, cherry-pick, or copy v3 work into `develop` or `master` without explicit user authorization.
- Do not delete branches, tags, files, directories, commits, or history unless the user explicitly authorizes that exact destructive action.
- Before editing, verify the current branch, working tree or target branch head, and the exact files that will be changed. Do not assume local and remote states are identical.
- Keep changes limited to the requested scope. Do not bundle unrelated cleanup, renaming, restructuring, or formatting.
- After editing, inspect the complete diff and verify the resulting branch tree and commit.

## 4. Architecture and module boundaries

- Preserve modularity and replaceability. A module should depend on explicit contracts, not on another module's private implementation.
- Keep application composition, module implementation, shared contracts/libraries, tests, and developer tools conceptually separate.
- Keep input providers independent. Direct, Recorded, and Webcam must not depend on one another.
- Code shared across multiple modules belongs in an explicitly shared layer or contract location, not automatically in an individual input provider's private `Common` directory.
- A module-local common directory, when one is explicitly part of the design, is for coordination/integration code belonging to that module; it is not a repository-wide shared layer.
- Keep capture, frame adaptation/normalization, algorithm execution, GUI, worker/process isolation, and application composition as distinct responsibilities.
- Do not move code across these boundaries or invent new architectural layers without checking the current design documents and the user's requested structure.
- Do not infer implementation from a directory name, proposal, diagram, historical document, or placeholder. Confirm it in current source and build configuration.

## 5. Source-code editing procedure

Before changing code:

1. Read the complete target file and all directly relevant headers, callers, callees, contracts, CMake definitions, and tests.
2. Establish the current behavior, ownership model, lifecycle, error paths, and invariants.
3. Identify the responsibility of each affected file and component.
4. Review the change against all ten rules in `Documents/01-Power-of-10.md`.
5. Prefer the smallest coherent change that preserves existing contracts.
6. Identify effects on resource lifetime, memory allocation, frame latency, thread safety, cancellation, and shutdown.
7. Add or update focused tests when behavior changes, where the available project structure permits it.

After changing code:

1. Review the complete diff, not only the edited lines.
2. Check declarations against definitions, include dependencies, CMake source lists, error handling, and resource cleanup.
3. Run all relevant checks that are actually available in the current v3 tree.
4. Report exactly what was and was not built, tested, statically analyzed, or run.
5. Never claim a build, test, static-analysis result, runtime behavior, or rule compliance without evidence from the current revision.

Do not create a new directory or relocate files unless the user requests it or the requested implementation cannot reasonably proceed without it. If a new file is needed and the user has constrained its location, follow that constraint.

## 6. Power of 10 is the required review guide

Read and apply `Documents/01-Power-of-10.md` when inspecting, adding, or modifying source code.

Important project interpretations:

- The original Power of 10 rules were written primarily for C. Apply their engineering intent carefully to C++; do not claim formal compliance or safety certification.
- One file may contain multiple related functions. A file should have one cohesive responsibility; do not create one file per function merely to satisfy a line-count target.
- Keep functions short and understandable, using approximately 60 lines as a review signal rather than a mechanical quota.
- Make loop bounds and intentional long-running loops explicit, including cancellation, progress, and per-iteration work.
- Minimize and justify dynamic allocation in repeated frame-processing paths. Smart pointers clarify ownership but do not eliminate allocation.
- Use assertions only for meaningful internal invariants. Validate external/runtime inputs and handle failures with normal error paths.
- Check meaningful return values and validate data crossing module, OS, or process boundaries.
- Keep preprocessor use simple and platform-specific code localized.
- Make pointer ownership, nullability, lifetime, and callback/dispatch behavior explicit.
- Preserve strong compiler warnings and use real static analysis when available.

Never weaken correctness, ownership safety, or module boundaries to make a superficial rule check pass. Record justified exceptions.

## 7. Current v3 build and validation facts

The current v3 tree is not yet a complete root CMake project. In particular, the current tree does not contain:

- A repository-root `CMakeLists.txt`.
- `Modules/01-InputSource/CMakeLists.txt`.
- A v3 `FrameCore` target definition.

The A-Direct CMake target expects `FrameCore` to exist before it is added. Do not fabricate a placeholder `FrameCore` target or claim that A-Direct builds independently when these prerequisites are absent.

The workflow `.github/workflows/v3-direct-validation.yml` currently performs:

- A Windows/MSVC environment setup.
- A C++20 smoke compilation of `OperationTiming.h`.
- Lightweight lexical source checks related to selected Power of 10 rules.
- A check for prerequisites required for the full A-Direct build.
- A report artifact upload.

The successful workflow run `47684846007` passed the checks that were eligible to run, but reported the full A-Direct build as blocked because the v3 build prerequisites were missing. It did **not** compile or link the complete A-Direct target, run A-Direct unit/integration tests, execute live capture, or perform full static analysis.

When reporting validation, distinguish these levels:

- Source inspection / lexical scan.
- Header or isolated translation-unit smoke compilation.
- Full module configure/build.
- Unit tests.
- Integration and live runtime tests.
- Static analysis.
- Performance, concurrency, and lifecycle stress tests.

A green workflow is not evidence for checks that were skipped or not configured.

## 8. A-Direct reference

For work in `Modules/01-InputSource/A-Direct/`, read its local `A-Direct.md` before editing. It describes the intended responsibilities, file map, component interactions, frame-readback flow, resource ownership, diagnostics, current limitations, and validation status.

Treat that document as an implementation guide that must be checked against the actual source. If source behavior changes, update the relevant documentation in the same requested scope or explicitly report why it was not updated.

Do not assume that the current A-Direct implementation has been fully compiled or runtime-validated.

## 9. Build, test, and tool usage

- First inspect the current repository tree and the relevant `.github/workflows/` files to discover available build and test commands.
- Do not invent commands, test targets, scripts, or dependencies that are not present in the current branch.
- Use the repository's configured Windows/MSVC workflow for checks that require Windows APIs such as WinRT, Windows Graphics Capture, D3D11, or DXGI.
- If the required build prerequisites or environment are absent, report the exact blocker instead of manufacturing a passing substitute.
- Add tests at the appropriate module boundary when the test structure is introduced; do not put unrelated production code into test directories.
- Keep CI permissions minimal and do not expose secrets in logs or artifacts.

## 10. Documentation requirements

- Use UTF-8 Markdown (`.md`) for human- and agent-readable project documentation unless the user specifies another format.
- Keep documentation factual, navigable, and consistent with the current branch.
- Clearly label proposals, implemented behavior, assumptions, known limitations, and unverified behavior.
- Include the relevant file paths and explain component responsibilities and interactions where useful.
- Update documentation when an approved code change makes it inaccurate.
- Do not copy historical project layouts into v3 without verifying that they remain applicable.

## 11. Communication and completion report

When reporting work, be concise and factual. Include:

- The branch and commit affected.
- Files created, modified, or deleted.
- The responsibility or behavior changed.
- Checks actually run and their exact outcomes.
- Checks not run and why.
- Remaining blockers or risks.

Do not say "complete", "verified", "compliant", or "successful" more broadly than the available evidence supports. If a task cannot be completed safely with the available information, explain the specific uncertainty and ask before making an architectural assumption.

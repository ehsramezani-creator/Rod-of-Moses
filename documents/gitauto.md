# Git Automation and GitHub Actions Guide

**Repository:** `ehsramezani-creator/Rod-of-Moses`  
**Branch covered:** `mini`  
**Last reviewed:** 2026-12-25  
**Active workflow:** `.github/workflows/mini-windows-build.yml`

> This guide describes the automation that is actually present on `mini`. The scripts and YAML files under `gitauto/` are reference copies from `develop`, not active mini automation. Historical `develop` measurements are identified as historical and must not be presented as current mini results.

## 1. Scope and branch safety

- All changes described by this guide are scoped to `mini`.
- Other branches, including `develop`, `v3.1`, and `master`, are read-only unless the Project Owner gives a separate, explicit instruction.
- Do not merge, promote, rebase, reset, force-push, rewrite history, or change branch topology as part of routine mini work.
- A documentation request does not authorize workflow dispatch, dependency changes, source changes, or account/security-setting changes.
- Inspect the current branch HEAD and the exact files before editing. Report the resulting commit and read back changed files.

## 2. Automation inventory

### 2.1 Active GitHub Actions workflow

Only this file is the active mini build workflow:

`.github/workflows/mini-windows-build.yml`

GitHub Actions discovers workflow definitions from `.github/workflows/`. Files in `gitauto/workflows-reference/` are not active workflows.

The mini workflow has two jobs:

| Job | Runner | Responsibility |
|---|---|---|
| `repository-validation` | `ubuntu-24.04` | Enforce branch scope; validate tracked files and JSON; parse YAML; ensure test source paths and CTest registration remain absent. |
| `windows-build` | `windows-latest` | Parse tracked PowerShell; fingerprint the build environment; restore/install/save vcpkg caches; configure CMake; build Release; upload logs. |

The Windows job depends on successful repository validation.

### 2.2 Triggers and scope

The workflow supports:

- push to `mini` when one of its configured source/workflow path filters matches;
- pull requests targeting `mini` when the configured path filters match;
- manual `workflow_dispatch`.

Both jobs enforce the mini branch scope. The workflow has `contents: read` permissions and a concurrency group that cancels an older run in the same group when a newer run starts. Inspect the live YAML for the exact path filters and conditions; documentation does not override the workflow.

A documentation-only change may not trigger the workflow because the current path filters focus on the workflow, build/source directories, CMake files, PowerShell files, and JSON. Do not claim a documentation edit has been CI-validated unless a run actually includes that commit.

### 2.3 Validation boundaries

The Ubuntu job validates repository shape and syntax. In particular, it rejects tracked test-source paths and CMake test registration.

The Windows job performs a Release configure/build. It does not run CTest, test fixtures, GUI interaction, hardware capture, or a runtime launch. The test-source files, test-only helpers, CTest registration, and test-execution workflows were intentionally removed from `mini`.

Therefore:

- a successful workflow proves the configured repository checks and Release build completed for that commit;
- it does not prove runtime behavior, GUI behavior, hardware behavior, deployment on a clean machine, or functional correctness formerly covered by tests;
- never describe the mini workflow as a build-and-test workflow.

## 3. Windows build environment

The active workflow uses the GitHub-hosted Windows runner and discovers the installed vcpkg and Visual Studio environment. It records a fingerprint containing:

- runner OS and image version;
- PowerShell version;
- MSVC toolset and compiler file version;
- CMake and Git versions;
- vcpkg version;
- manifest baseline and manifest SHA-256;
- target triplet `x64-windows`.

The CMake generator is:

`Visual Studio 18 2026`

This replaced the previous Visual Studio 2022 generator after Run #13 failed because that Visual Studio instance was not available on the selected runner image.

The manifest is located at:

`stages/s01-inputsource/vcpkg.json`

The active workflow installs the manifest dependencies using the `x64-windows` triplet, then configures the top-level CMake project with the vcpkg toolchain and builds the `Release` configuration using `--parallel 2`.

## 4. vcpkg cache design

### 4.1 Separate cache types

Two cache directories are maintained under the runner temporary directory:

| Cache | Directory | Contents |
|---|---|---|
| Binary package cache | `vcpkg-binary-cache` | Compiled vcpkg package archives |
| Source-download cache | `vcpkg-downloads` | Downloaded source archives and related download data |

They serve different purposes. A source-download cache can avoid downloading source archives but does not replace compatible compiled binary packages.

### 4.2 Cache identity and restore keys

The binary cache epoch is derived from a fingerprint containing runner image, PowerShell, MSVC toolset/compiler, CMake, Git, vcpkg version, manifest baseline, manifest SHA-256, and triplet. Its primary key is unique per workflow run/attempt, with an epoch-scoped restore prefix.

The downloads cache primary key includes the manifest SHA-256 and run/attempt identity. Its restore prefixes include the manifest-scoped prefix and a legacy Windows/triplet prefix.

The cache actions are pinned to the reviewed `actions/cache` v6.1.0 commit. The workflow uses separate restore and save steps.

### 4.3 Partial cache saving

After dependency installation is attempted, the workflow checks whether either cache directory contains files. If the run has not been cancelled, it saves each non-empty cache independently. This allows partial work to be retained even if vcpkg installation fails later in the step.

A cache save is not evidence that the next run will restore that cache. Likewise, a GitHub restore action reporting a restored archive is not proof that vcpkg accepted its binary packages.

### 4.4 How to verify a real binary-cache hit

Inspect the Windows job log in this order:

1. **GitHub restore step:** determine whether the primary key was an exact hit, a restore-prefix match, or a miss. A restore-prefix match is not an exact hit.
2. **vcpkg install output:** find the explicit `Restored N package(s)` message.
3. **ABI/package output:** check whether packages were accepted from binary cache, rejected due to ABI mismatch, or built from source.
4. **Timings:** compare dependency-install duration with a comparable run using the same manifest, triplet, runner/toolchain fingerprint, and dependency state.

The number of files in the cache directory and the success of the cache save step do not establish that compiled packages were reused.

### 4.5 Compatibility and retention

vcpkg ABI compatibility is authoritative. A restored archive can contain no packages compatible with the current toolchain. Runner image, compiler/toolset, vcpkg version, baseline, manifest, triplet, and other ABI inputs can affect reuse.

Treat caches as disposable accelerators, not source of truth. Do not assume a retention period beyond what GitHub reports. Do not broaden binary-cache prefixes or force stale packages to be used. Do not change cache identity, retention, runner image, manifest behavior, or build parallelism without a specific reproducible problem and a controlled comparison.

## 5. Confirmed mini workflow history

### Run #13 — Visual Studio generator failure

- Run ID: `51664635965`
- Job ID: `159702082442`
- Branch: `mini`
- Result: failed during CMake configure.
- Repository validation, PowerShell parsing, environment fingerprinting, and vcpkg manifest installation succeeded.
- Qt and OpenCV were installed. The dependency install took approximately 66 minutes.
- Binary and download cache data were saved.
- vcpkg reported `Restored 0 package(s)`; this run did not demonstrate binary package reuse.
- CMake failed because the workflow requested `Visual Studio 17 2022`, which was not present on the runner image.

### Generator correction

Commit:

`35fb4473fccb0dc297779eb5a51115f69e6ff52d`

Only `.github/workflows/mini-windows-build.yml` was changed in that commit: the CMake generator was changed to `Visual Studio 18 2026`. The branch and file were read back from GitHub after the change.

### Run #14 — successful Release build

- Run ID: `51690550268`
- Branch: `mini`
- Commit: `35fb4473fccb0dc297779eb5a51115f69e6ff52d`
- Event: push
- Overall conclusion: `success`
- Repository-validation job: success
- Windows build job: success
- CMake configure and Release build steps: success
- Build-log artifact ID: `17810722514`
- Artifact name: `Rod-of-Moses-mini-build-logs`
- Artifact size: 5,577 bytes
- Artifact expiry reported by GitHub: 2027-01-08

This run confirms that the generator correction resolved the observed CMake generator failure and that the configured Release build completed. It does **not** establish runtime or GUI correctness.

**Cache limitation:** the recorded Run #14 success establishes successful workflow cache steps, but the available evidence in this guide does not establish a positive vcpkg binary-package restore count for that run. Do not claim that binary-cache reuse has been proven. On a future naturally occurring run, inspect `Restored N package(s)`; a separate run solely to test cache restore is not required.

## 6. Reference automation copied from develop

The following files are present under `gitauto/`:

- `gitauto/tools/rod-dev.ps1`
- `gitauto/tools/rod-build.ps1`
- `gitauto/tools/automation-report.ps1`
- `gitauto/tools/automation-settings.ps1`
- `gitauto/tools/automation.settings.json`
- `gitauto/workflows-reference/*.yml`

These are reference copies, not verified mini entry points. The PowerShell tools retain legacy assumptions such as `InputSource/CMakeLists.txt`, `InputSource/vcpkg.json`, and legacy source directories. The current mini project uses the `stages/s01-inputsource/` layout. The copied workflows also refer to the former `tools/` paths and the former automation fixture suite.

Do not invoke these scripts as supported mini automation and do not activate the reference YAML files by assumption. Any future port must deliberately adapt path resolution, root guards, settings, report behavior, branch guards, and validation; then it must be separately reviewed and explicitly validated.

The historical three-workflow design on `develop` separated automation fixtures, dependency preparation, and application CI. That architecture is background/reference only; mini currently has the single active workflow described above.

## 7. Security and change control

Preserve the current workflow's narrow permissions and pinned action revisions. Do not add write permissions unless a concrete requirement and explicit authorization exist. Keep checkout credentials disabled, avoid printing secrets, and retain branch-scope guards.

Before editing automation:

1. read the current `mini` branch HEAD and the exact target files;
2. identify whether a file is active configuration or reference material;
3. state the intended paths and acceptance criteria;
4. change one concern at a time;
5. inspect the complete diff and validate syntax where possible;
6. read the changed files back from GitHub and confirm the resulting `mini` HEAD.

Do not dispatch expensive workflows merely because documentation or source edits were authorized. A request to update documentation does not authorize a workflow change or run.

## 8. Reporting standards

Every CI report should identify, where available:

- repository, branch, commit SHA, workflow, run ID and job ID;
- event type and final conclusion;
- runner image and relevant toolchain versions;
- vcpkg baseline, manifest hash and triplet;
- cache primary/matched key and whether it was exact/prefix/miss;
- vcpkg's package-level `Restored N package(s)` result;
- dependency, configure, build and artifact timings;
- artifact name, ID and expiry;
- checks not run, especially CTest, GUI, hardware, runtime and clean-machine deployment checks.

Use precise language: a workflow success is not a test result when no tests ran; a successful cache restore action is not necessarily a vcpkg binary-cache hit; a successful Release build is not proof of runtime correctness.


## 9. Cross-branch archive and reconciliation

Relevant automation documentation and workflow snapshots from every other branch present in the repository at the time of review have been preserved under `gitauto/archive/`. These are exact historical copies, not active mini configuration. In particular, do not treat the archived three-workflow develop/v3.1 model or the archived develop copy of `mini-windows-build.yml` as current mini behavior.

See [`gitauto/RECONCILIATION.md`](../gitauto/RECONCILIATION.md) for the source commit inventory, identified contradictions, current source-of-truth order, and the Run #13/Run #14 evidence reconciliation. The live mini workflow and manifest remain authoritative for current behavior.

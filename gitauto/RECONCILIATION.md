# Automation and GitHub Actions — Cross-Branch Reconciliation

**Target branch:** `mini`  
**Review date:** 2026-12-25  
**Purpose:** Preserve source-branch automation documentation and identify which statements remain valid for the current mini branch.

## 1. Evidence and source snapshots

The GitHub branch list was enumerated first. It contained six branches: `develop`, `diagnostics/vcpkg-abi-powershell`, `master`, `mini`, `v3.1-backup` and `v3.1`. The five branches other than the authorized target `mini` were inspected using their branch heads and recursive Git trees:

| Source branch | Inspected commit |
|---|---|
| `develop` | `2e69d212025a4d101ce75a044b9f3eff60c1e2b3` |
| `diagnostics/vcpkg-abi-powershell` | `db17802dcdf533e856ad6a745fa512750f455200` |
| `master` | `4f478f48497939e587d78c7c42cd778468f5e626` |
| `v3.1-backup` | `9a292cfc8023740b39d50bf3895a312e6ce30c95` |
| `v3.1` | `7a9d035e409de9cde9a2fa57d96ee5fdaac3d019` |

A total of **52 source files** were copied byte-for-byte by reusing their existing Git blob objects. Their destination paths are under `gitauto/archive/<branch>/`. The archive contains documents and workflow YAML snapshots; it does not activate archived workflows. The exact source commit, path, and blob SHA are recorded in the archive commit/tree history.

The archive is a historical evidence set, not a merged automation implementation. It intentionally does not copy PowerShell implementation code or test fixtures into the mini runtime/build tree.

## 2. Source inventory

### develop — 12 files

- `doc/07-build-test-and-deployment-guide.txt`
- `doc/08-development-and-git-workflow.txt`
- `doc/09-development-automation-and-ai-tools.txt`
- `doc/10-technical-decisions-and-open-issues.txt`
- `doc/11-cmake-configure-performance-investigation.txt`
- `doc/19-vcpkg-environment.md`
- `doc/DEVELOPMENT-BACKLOG.txt`
- `doc/work-logs/ENG-R22-work-log.txt`
- `.github/workflows/automation-ci.yml`
- `.github/workflows/windows-ci.yml`
- `.github/workflows/windows-dependencies.yml`
- `.github/workflows/mini-windows-build.yml`

### master — 8 files

- Documents 07, 08, 09, 10 and 11 listed above.
- `.github/workflows/automation-ci.yml`
- `.github/workflows/windows-ci.yml`
- `.github/workflows/windows-dependencies.yml`

### v3.1 — 11 files

- `documents/gitauto.md`
- `doc/19-vcpkg-environment.md`
- `doc/42-v3.1-windows-local-validation-2026-12-10.txt`
- `gitauto/README.md`
- All seven v3.1 workflow definitions: build-test, cpp-static-analysis, repository-audit, smoke, stage-boundary-audit, stage-isolation and vcpkg-cache-check.

### diagnostics/vcpkg-abi-powershell — 11 files

- The same three v3.1 automation/vcpkg guide files and seven v3.1 workflow snapshots listed above.
- `.github/workflows/vcpkg-abi-powershell-diagnostic.yml`, a branch-specific diagnostic workflow that compares runner-default PowerShell with pinned PowerShell 7.6.10, restores a historical vcpkg cache read-only, refuses to proceed without a matched cache key, and runs vcpkg with `--only-binarycaching` so source builds are prohibited. It is not part of mini's active build pipeline.

### v3.1-backup — 10 files

- `documents/gitauto.md`, `doc/19-vcpkg-environment.md` and `gitauto/README.md`.
- All seven v3.1 workflow definitions. This branch is archived separately because several workflow blobs differ from the current `v3.1` branch even though the three copied documentation blobs are identical.

## 3. Findings and discrepancies

### 3.1 The three-workflow design is historical for mini

The develop/master automation documents describe three distinct workflows:

1. automation fixture tests;
2. vcpkg dependency/cache preparation;
3. application Build and CTest.

The v3.1 guide also documents that design and the earlier CI freeze decision based on Run #699. Those descriptions are useful historical architecture records, but they are **not the active mini workflow design**.

The mini branch has one primary workflow, `.github/workflows/mini-windows-build.yml`, with two jobs:

- Ubuntu repository validation, including tracked-file/JSON/YAML checks and enforcement that test sources and CTest registrations remain absent;
- Windows environment/dependency preparation, vcpkg cache handling, CMake configure, Release build and build-log upload.

It does not run PowerShell automation fixtures, CTest, GUI tests, hardware checks or a runtime launch. Do not describe it as a build-and-test workflow.

### 3.2 The develop copy of mini-windows-build.yml is stale

The archived develop copy has blob SHA `90a5fc8c8dc24182223f1540a0212596aa2ca0d9` and requests:

`Visual Studio 17 2022`

The active mini workflow has blob SHA `7b4541df8d8e0fda05a4896cdc65ad8d82f579af` and requests:

`Visual Studio 18 2026`

The change was made on mini in commit `35fb4473fccb0dc297779eb5a51115f69e6ff52d` after Run #13 failed because the requested Visual Studio 2022 instance was not available on the selected runner image. The develop copy must not be copied over the active mini workflow.

### 3.3 v3.1 workflow files are not mini build workflows

The v3.1 branch contains seven workflow definitions. The mini tree retains four non-test v3.1 audit/static-analysis/cache-check workflows under `.github/workflows/`. Their guards primarily target `v3.1`; the stage-boundary audit also permits two named architecture branches. Their presence in the mini tree does not make them mini validation workflows.

The v3.1 build-test, smoke and stage-isolation workflows were removed from mini as part of the test-infrastructure cleanup. Their archived copies are for historical comparison only and are stored below `gitauto/archive/v3.1/.github/workflows/`, not under the active `.github/workflows/` directory.

Before any future manual dispatch of a retained v3.1 workflow, inspect its branch guard. Do not weaken the guard to make it run on mini.

### 3.4 develop and master documents are not identical

The develop and master versions of documents 07–10 have different blob SHAs and therefore different content. Document 11 has the same blob SHA in both branches. The `automation-ci.yml` and `windows-dependencies.yml` workflow files are byte-identical across those branches; `windows-ci.yml` differs.

Both branch documentation sets contain branch-governance statements that authorize ordinary development on develop and treat master as stable/read-only. Those statements describe the source branches' historical policy, not the current mini task permission. The current project instruction for this work restricts all changes to mini; develop, v3.1 and master remain read-only.

The source docs' latest automation closeout records are dated 2026-12-05/06 and describe AUTO-R20 workflow separation as implemented on develop, with AUTO-R07 acceptance still open at that historical checkpoint. Do not carry those open/closed task statuses forward as current mini status.

### 3.5 The old CI freeze decision does not prohibit the mini generator correction

The develop/v3.1 documents record a freeze of the develop three-workflow CI design after Run #699. That decision concerned the then-current develop pipeline and its measured performance. It does not override the later, mini-specific failure in Run #13 or the narrowly scoped generator correction on mini.

No cache strategy, runner family, manifest baseline, triplet or build parallelism change is implied by the generator correction.

### 3.6 vcpkg baseline is still the manifest's current value

The mini manifest at `stages/s01-inputsource/vcpkg.json` still declares builtin baseline:

`a4f7741c53c97354fc43222fea17955c657dd549`

The archived develop and v3.1 vcpkg environment notes are consistent with that baseline. This is a factual inventory, not a recommendation to update it. Do not change the baseline without a separate dependency review and explicit authorization.

### 3.7 Cache evidence must be interpreted conservatively

Run #13 (`51664635965`) successfully installed the dependencies and saved binary/download cache data, but vcpkg reported `Restored 0 package(s)`. It therefore did not prove compiled binary-package reuse.

Run #14 (`51690550268`) completed repository validation, dependency installation, cache save steps, CMake configure and Release build successfully on commit `35fb4473fccb0dc297779eb5a51115f69e6ff52d`. Its success proves the configured workflow and Release build completed. The evidence currently recorded for this review does not establish a positive vcpkg binary-package restore count for Run #14.

A future naturally occurring run should be inspected for the vcpkg message `Restored N package(s)`, plus package-level ABI decisions. A separate run solely to test cache restore is not required.


### 3.8 Additional branch-history findings

The full branch enumeration found two additional source branches beyond develop, master and v3.1:

- `diagnostics/vcpkg-abi-powershell`: its three copied guide/document blobs and seven v3.1 workflow blobs are identical to the corresponding v3.1 files. It adds the unique `vcpkg-abi-powershell-diagnostic.yml` workflow described in the inventory above. That diagnostic is branch-specific and read-only with respect to the restored cache; it is not an active mini workflow.
- `v3.1-backup`: its copied `documents/gitauto.md`, `doc/19-vcpkg-environment.md` and `gitauto/README.md` blobs are identical to v3.1. Its workflow history is not identical: build-test, cpp-static-analysis, stage-boundary-audit and stage-isolation have different blob SHAs from current v3.1; repository-audit, smoke and vcpkg-cache-check are identical. These differences are why the backup snapshots were preserved separately rather than deduplicated or replaced with current v3.1 copies.

## 4. Current source-of-truth order for mini

For current mini behavior, use this precedence:

1. The live files on branch `mini`, especially `.github/workflows/mini-windows-build.yml`, `stages/s01-inputsource/vcpkg.json`, and the current CMake files.
2. Verified GitHub Actions runs tied to an exact mini commit; currently Run #14 is the successful Release-build evidence.
3. The current mini documents: `documents/gitauto.md`, `gitauto/README.md`, `agents.md` and this reconciliation.
4. The archived develop/master/v3.1 documents and workflow snapshots, used only for provenance, comparison and design history.

If an archived document conflicts with the live mini workflow or a newer verified mini run, the live mini evidence wins. Preserve the historical snapshot; correct the mini-facing guide rather than rewriting the archive.

## 5. Final disposition

- **Copied:** 31 automation/Actions documents and workflow definitions from develop, master and v3.1 into `gitauto/archive/`.
- **Compared:** branch policies, workflow topology, workflow filenames/guards, generator selection, vcpkg baseline and recorded validation evidence.
- **Corrected in mini-facing documentation:** the active one-workflow mini design, distinction between reference/archived workflows and active workflows, VS2026 generator, Run #13/Run #14 evidence and cache-validation caveat.
- **Not changed:** application source, CMake, vcpkg manifest/baseline, active workflow YAML, cache keys, runner settings, test infrastructure or other branches.
- **Not performed:** no new GitHub Actions dispatch, build, CTest or runtime validation was initiated by this documentation/archive task.

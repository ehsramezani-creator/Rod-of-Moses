# Git Automation and GitHub Actions Guide

**Document:** `documents/gitauto.md`  
**Purpose:** Operational and architectural guide for repository automation, GitHub Actions, local development automation, CI performance, safe AI-assisted work, and the supporting files and records.  
**Prepared:** 2026-12-10  
**Repository reviewed:** `ehsramezani-creator/Rod-of-Moses`  
**Destination:** `v3.1` (documentation only)

> This is a practical guide, not a chronology. Historical run IDs and measurements are included only where they establish a reusable design decision or acceptance baseline. The guide describes the automation system found on `develop`; it does not imply that those tools or workflows have already been ported into `v3.1`.

---

## 1. Purpose and scope

The automation system exists to make development repeatable, observable, safe, and economical in time. It covers two related but distinct domains:

1. **Repository / Git automation:** inspect repository state, branches and commits; prepare focused changes; create and review Pull Requests; preserve traceability; and require approval for consequential operations.
2. **Build and validation automation:** configure, build, test, generate reports, prepare dependencies, and package the Windows application locally or on GitHub-hosted runners.

The automation layer is development infrastructure. It must remain outside the runtime application and must not become a dependency of application modules such as InputSource, Adaptor, or Algorithms.

This guide records:
- the current design of the local PowerShell automation tools;
- the responsibilities and boundaries of the GitHub Actions workflows;
- the dependency-cache and CMake/vcpkg performance solution;
- measured results and the correct interpretation of those measurements;
- operational commands and diagnostic procedures;
- security, branch, approval, and AI-agent controls;
- the relevant scripts, workflows, tests, reports, and governing documents;
- the remaining acceptance gates and the boundary between implemented capabilities and future plans.

## 2. Governing principles

### 2.1 Separation of concerns

- Keep repository automation, local build orchestration, cloud CI, and application runtime code separate.
- Keep fast automation-fixture checks independent from the full application build.
- Keep dependency-cache preparation separate from application Build/Test.
- Do not make application modules depend on PowerShell scripts, GitHub Actions, cache state, or agent tooling.
- Treat GitHub Actions as a reproducible validation environment, not as the only place where development can be performed.
- Keep hardware-dependent GUI checks distinct from tests that can run reliably on a hosted runner.

### 2.2 Branch and change control

The current repository policy recorded on `develop` is:

- `develop` is the permanent development and ordinary documentation branch.
- `master` is the permanent stable branch. Do not make ordinary development edits or direct commits there. Promotion from `develop` requires explicit owner approval.
- Temporary task branches are created from `develop` when isolation is useful. Integrate or durably record all needed results before removing a completed temporary branch. Preserve branches containing unfinished or unintegrated work.
- Do not synchronize branches automatically. Inspect their commit and file differences first.
- Reset, clean, force-push, permanent branch deletion, worktree deletion, and stash mutation are destructive or history-changing operations and require explicit authorization.
- A workflow dispatch, cache preparation, release, merge, or account/security-setting change must not be inferred from permission to edit documentation or source code.

**Destination-branch note:** this document is being added to `v3.1` under a specific documentation instruction. That does not change the normal branch policy on `develop`, authorize routine development on `v3.1`, or imply that the automation stack has been ported there.

### 2.3 Evidence discipline

Always distinguish:
- static inspection of workflow/script definitions;
- local fixture-test results;
- local application Build/CTest results;
- GitHub-hosted workflow results;
- artifact upload and archive-content inspection;
- actual application launch on a clean Windows machine.

A successful result in one category does not prove another. Record the branch, commit SHA, workflow/run ID, job, toolchain, runner image, cache classification, stage timings, test totals, and artifact identifiers where applicable.

Never report a test as run merely because a workflow contains that test. Never infer a failure cause from a failed run when its relevant logs are unavailable.

## 3. Automation architecture

### 3.1 Local development automation

The principal local entry point is:

- `tools/rod-dev.ps1` — Local Development Manager (LDM). It offers `status`, `configure`, `build`, `test`, `run`, `report`, and `validate` actions. It coordinates local configure/build/test/run work and report generation.
- `tools/rod-build.ps1` — a lower-level Configure/Build/Test entry point with explicit source, build, report, configuration, parallelism, vcpkg, and execution-mode parameters.
- `tools/automation-report.ps1` — shared report and validation functions used by the entry points.
- `tools/automation-settings.ps1` and `tools/automation.settings.json` — a settings reader and versioned settings file. Their presence does not prove that every runner consumes them; check the current implementation before relying on a setting.

The scripts expose execution modes `Local`, `GitHubActions`, and `TestFixture`. The shared helper validates the repository root differently for each mode:
- Local mode is restricted to the approved local repository path.
- GitHubActions mode requires the GitHub runner environment and exact `GITHUB_WORKSPACE` root.
- TestFixture mode is restricted to a disposable repository below the system temporary directory and requires the exact fixture marker.

These guards are deliberate safety boundaries. Do not weaken them to make a test pass.

The LDM places build/report state outside the source checkout under the user's local application-data area. This avoids polluting the Git working tree with generated build output and makes local build state easier to inspect and preserve. Confirm the current script's resolved path before operating; do not assume an old path from a historical version.

### 3.2 Reporting

The shared report helper produces structured run information, including run identity, timestamps, repository identity, action/configuration, stage status and duration, exit codes, failure details, and test summaries. The current report format is Schema v2.

JUnit handling must preserve distinctions among:
- total tests;
- passed tests;
- failures;
- errors;
- disabled tests;
- skipped tests;
- unavailable or unknown values.

CTest's JUnit output may omit an `errors` attribute and may use `disabled`. A missing value must not be silently converted into a known zero. Unknown values remain null/unknown. Keep support for generic JUnit as well as CTest-shaped XML.

### 3.3 Test fixtures

The consolidated local fixture entry point is:

`pwsh -NoProfile -File tools/tests/automation-all.tests.ps1`

It runs:
- `automation-report.tests.ps1` — report schema, JUnit aggregation, validation and failure-shape fixtures;
- `automation-runner.e2e.tests.ps1` — isolated end-to-end runner fixtures, including mocked native tools, exit-code handling, path guards, reporting and process behavior.

The consolidated runner reports each fixture suite and its assertion count. The current workflow runs this consolidated entry point rather than duplicating test commands in YAML.

The repository's recorded local fixture evidence was 46 assertions across the two suites (11 report assertions and 35 runner E2E assertions). Treat this as recorded validation evidence, not as a claim that the tests were rerun while this guide was written.

## 4. GitHub Actions design

The current `develop` design separates three workflows by responsibility.

### 4.1 Windows Automation Tests

File: `.github/workflows/automation-ci.yml`

Purpose:
- run the PowerShell automation fixture suite;
- provide a comparatively fast check of automation scripts;
- avoid paying for the full C++ application build when only the automation layer needs validation.

Current characteristics observed:
- manual `workflow_dispatch`;
- job restricted to `develop`;
- `windows-latest` hosted runner;
- 20-minute job timeout;
- read-only `contents: read` permission;
- checkout uses a pinned action commit and `persist-credentials: false`;
- invokes `tools/tests/automation-all.tests.ps1`.

This workflow is independent of the application Build/Test workflow. Its presence and static correctness do not constitute a successful post-separation run. The dedicated workflow still requires its own recorded acceptance run.

### 4.2 Windows Dependency Cache Preparation

File: `.github/workflows/windows-dependencies.yml`

Purpose:
- prepare vcpkg binary and download caches when dependencies change, the cache is absent, or a deliberate cache epoch change is needed;
- keep the expensive dependency preparation step out of ordinary application validation.

Current characteristics observed:
- manual `workflow_dispatch`;
- job restricted to `develop`;
- `windows-latest`, 180-minute timeout;
- read-only repository permission;
- pinned checkout and cache action revisions;
- uses the committed vcpkg baseline from the project manifest;
- uses the explicit `x64-windows` triplet;
- stores vcpkg binary and download cache directories under the runner temporary directory;
- runs vcpkg manifest installation and saves the prepared cache only after success.

This is a preparation workflow, not an application Build/Test workflow. Run it only when justified by dependency/cache state and under the project's approval rules. Do not schedule repeated cache preparation just to keep entries alive.

### 4.3 Windows Build and Test

File: `.github/workflows/windows-ci.yml`

Purpose:
- perform full Windows application validation;
- restore reusable vcpkg binary/download cache data;
- configure the CMake project;
- build and test Debug and Release;
- validate structured reports and collect artifacts, including the Release package.

Current design characteristics observed:
- manual `workflow_dispatch`;
- read-only `contents: read` permission;
- pinned checkout/cache action revisions and `persist-credentials: false`;
- reports runner identity and toolchain details;
- restores vcpkg cache using a manifest-derived key and restore prefixes;
- synchronizes vcpkg to the manifest's pinned baseline;
- keeps Configure, Debug Build/CTest, Release Build/CTest, reporting and artifact collection in the application job;
- separates this heavier workflow from automation-fixture validation and dependency-cache preparation.

The exact branch guard and action versions are properties of the current YAML revision and can change. Inspect the live file before dispatching or changing it.

### 4.4 Security posture

The inspected workflows use a deliberately narrow baseline:
- explicit read-only repository permissions;
- pinned action commit SHAs rather than floating action tags;
- checkout with persisted credentials disabled;
- manual dispatch for expensive workflows;
- concurrency groups to prevent overlapping runs from wasting runner time or contending over the same work;
- explicit timeouts.

Preserve these controls. Any new workflow should justify every permission, pin third-party actions to reviewed immutable SHAs, avoid exposing secrets in logs, and avoid giving build/test jobs write access when read-only access is sufficient.

## 5. CI performance: the problem and the solution

### 5.1 The original bottleneck

A major historical CI problem was the extremely long Configure/dependency phase. The initial Windows run recorded a Configure-stage duration of **92 minutes 48 seconds**. The principal issue was not that CMake source configuration intrinsically needed that long; the vcpkg dependency path was rebuilding or otherwise failing to reuse prepared dependency artifacts.

This distinction matters: an expensive dependency install hidden inside the CMake/vcpkg manifest integration can make a step labelled “CMake Configure” appear to be a CMake performance problem.

### 5.2 The effective solution

The solution was to make dependency reuse deliberate and observable:

1. Pin the vcpkg baseline in the project manifest.
2. Keep the target triplet explicit (`x64-windows`).
3. Use a deterministic cache namespace derived from the Windows runner family, triplet, manifest hash, and an intentional cache epoch.
4. Store vcpkg binary artifacts and download data in dedicated cache directories.
5. Separate cache preparation from application Build/Test.
6. Restore the prepared cache in the application workflow before manifest installation/configuration.
7. Let vcpkg ABI compatibility determine whether a binary package can be reused; do not force incompatible cache entries.
8. Report the primary cache key, matched key, and exact-hit state so an exact hit, prefix restore, and complete miss are not confused.
9. Keep the full application validation sequence together in one job so its build tree and toolchain context remain consistent.

The cache is an accelerator, not a source of truth. vcpkg's ABI checks and the pinned dependency manifest remain authoritative. A GitHub cache restore does not guarantee every package is an ABI hit; inspect vcpkg's package-level output when diagnosing performance.

### 5.3 Measured improvement

The documented progression includes:
- initial Configure: **92:48**;
- after cache restoration was working: **69.67 seconds**;
- subsequent successful run: **59.71 seconds**;
- instrumented successful run: **48.66 seconds**.

The reduction from 92 minutes 48 seconds to 48.66 seconds is approximately **114 times faster** for the measured Configure aggregate. This is the key historical performance achievement.

Do not confuse this Configure aggregate with total workflow duration. In the instrumented run, the full workflow took approximately **4 minutes 47 seconds**. Configure, Debug/Release builds, tests, runner setup, cache operations, report generation and artifact upload all contribute to total elapsed time.

The later successful application runs #716 (develop) and #717 (master) each reported **86/86** tests passing (43 Debug and 43 Release). These provide subsequent correctness evidence; they do not mean every separate workflow or clean-machine acceptance gate is closed.

### 5.4 What the 48.66-second measurement contains

The instrumented LDM Configure stage wraps more than the CMake executable:
- source snapshot preparation and tracked-file hashing/invalidation;
- the external CMake process;
- CMake generation;
- vcpkg manifest work initiated through CMake's toolchain integration.

For Run #699, the diagnostic breakdown recorded:
- source snapshot preparation: approximately 0.513 seconds for 182 tracked files;
- CMake process wall time: approximately 47.819 seconds;
- CMake-reported configure: approximately 46.1 seconds;
- CMake generation: approximately 1.6 seconds;
- 24 vcpkg binary packages restored in approximately 16 seconds;
- manifest install summary approximately 6.3 seconds.

These are measurements from that specific hosted run and runner image, not guaranteed service levels. Do not label the full 48.66 seconds as pure CMake execution time.

### 5.5 Cache interpretation and safe use

The workflow must distinguish three cache states:
- **EXACT_HIT:** the primary key exactly matched an existing cache;
- **PREFIX_RESTORE:** a restore key matched a compatible candidate cache, but not the primary key;
- **MISS:** no matching cache was restored.

A false `cache-hit` output alone does not distinguish prefix restore from complete miss. Inspect the matched key and action log.

Preserve these rules:
- Keep the manifest baseline and target triplet deterministic.
- Let vcpkg ABI calculations reject incompatible packages.
- Treat caches as disposable; they can be evicted or expire.
- Do not assume a 90-day retention setting is active unless it has been checked in repository settings.
- Do not cache/transfer a complete CMake/MSBuild build directory between hosted runners; generated state can depend on runner paths, toolchain and environment.
- Do not disable vcpkg manifest installation unless a complete, verified installed dependency tree exists at the exact location CMake expects.
- Do not disable compiler tracking, force stale binaries, use moving `--head` baselines for routine CI, or broaden cache keys to reuse incompatible packages.
- Do not change runner image, cache keys, retention, parallelism, or manifest behavior merely to save a few seconds.

## 6. CI freeze decision and regression policy

The instrumented Run #699 led to the explicit decision:

**FREEZE THE CURRENT CI DESIGN AND RETURN TO PRODUCT DEVELOPMENT.**

The accepted working baseline includes:
- current separation of the three workflows;
- current vcpkg binary/download cache design;
- current runner choice;
- current build parallelism;
- current manifest-install behavior;
- current performance diagnostics and reporting.

Do not reopen optimization just to shave seconds. Reopen a focused investigation only when there is concrete evidence such as:
- cache restore failure or unexpected cache miss;
- material unexplained timing regression;
- Configure, Build, or CTest failure;
- report or artifact failure;
- Release packaging defect;
- runner/toolchain change that invalidates the comparison.

When investigating:
1. Preserve the workflow URL/run ID, commit SHA, job log and failing step.
2. Capture runner image/OS/version and toolchain versions.
3. Record manifest hash, vcpkg baseline, triplet, primary and matched cache keys.
4. Inspect vcpkg package-level cache hits, ABI misses and source builds.
5. Separate source-snapshot, dependency, CMake configure/generate, Build, CTest, report, and artifact timings where observable.
6. Compare like-for-like runs; annotate runner-image, manifest, toolchain, and cache-state changes.
7. Change one factor at a time and retain full correctness evidence.

Do not turn proposed alert thresholds into active CI failure conditions without an explicit decision and multiple comparable measurements. The earlier recommendation to collect 3–5 comparable instrumented successes is a measurement proposal, not an enforced threshold.

## 7. Operating procedures

### 7.1 Local development

Run commands from the approved local repository checkout and inspect the script help/current parameters before use.

Typical LDM actions:

```powershell
pwsh -NoProfile -File .\tools\rod-dev.ps1 status
pwsh -NoProfile -File .\tools\rod-dev.ps1 validate
pwsh -NoProfile -File .\tools\rod-dev.ps1 configure
pwsh -NoProfile -File .\tools\rod-dev.ps1 build -Configuration Debug
pwsh -NoProfile -File .\tools\rod-dev.ps1 test -Configuration Debug
pwsh -NoProfile -File .\tools\rod-dev.ps1 report
```

These examples describe the action interface; confirm exact parameter combinations and current script behavior before executing. The default configuration and optional parameters are defined by the script. Prefer the consolidated `validate` action when the intent is a complete supported local validation sequence.

The lower-level runner supports explicit actions:

```powershell
pwsh -NoProfile -File .\tools\rod-build.ps1 -Action Configure
pwsh -NoProfile -File .\tools\rod-build.ps1 -Action Build -Configuration Debug
pwsh -NoProfile -File .\tools\rod-build.ps1 -Action Test -Configuration Debug
```

Do not run two processes concurrently against a shared build tree unless the implementation explicitly supports it. The LDM's serialization and path guards are part of its safety design.

### 7.2 GitHub Actions

Before dispatch:
1. Confirm the repository and branch.
2. Inspect the current workflow YAML on that branch.
3. Confirm that the selected workflow is the correct one for the requested purpose.
4. Check whether a matching run is already active or whether a recent valid result already exists.
5. Confirm that the action is authorized, especially for dependency preparation, release/package work, or other expensive operations.
6. Record the exact commit SHA to be tested.

Choose the workflow by purpose:
- automation PowerShell fixtures only → **Windows Automation Tests**;
- dependency cache preparation → **Windows Dependency Cache Preparation**, only when needed;
- full Windows application validation → **Windows Build and Test**.

After a run, record its URL, run/job IDs, branch and commit, conclusion, each stage result/time, Debug/Release test totals, cache classification, and artifact names/expiry. Downloading or uploading an artifact is not equivalent to launching the application on a clean machine.

### 7.3 Artifacts

The full application workflow can publish:
- a standalone Windows Release package;
- automation report artifacts;
- diagnostic data where configured.

Inspect the archive contents and runtime dependencies separately from the workflow conclusion. A successful upload proves only that GitHub accepted the artifact. A clean-machine launch is a separate acceptance test.

**Artifact-size rule:** upload only files that are useful for later inspection or acceptance, such as compact JSON reports, JUnit XML, concise logs, and explicitly requested release packages. Do not upload an entire dependency installation, build tree, cache directory, or runner temporary directory just because it contains the report. Select the exact report file (or a deliberately curated small directory) as the upload path. Before finalizing a workflow change, inspect the upload log for the number of files and bytes uploaded, then inspect the artifact metadata for its final size and retention. Keep large diagnostic payloads opt-in and time-limited.

## 7.4 Dependency-cache performance check: v3.1 experimental evidence

A dedicated workflow was added on v3.1 to verify that the dependency cache can be restored and consumed without allowing an expensive cold source build:

.github/workflows/v3.1-vcpkg-cache-check.yml

This is a focused cache verification workflow, not a full application Build/CTest workflow and not proof that the develop automation stack has been ported to v3.1.

Recorded runs:

| Run | Cache result | Install result | Artifact result | Interpretation |
|---|---|---|---|---|
| [#1](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48431780753) | MISS | Aborted before install | Diagnostic report uploaded | Safe fail-fast behavior; no cold source build was attempted |
| [#2](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48431920546) | PREFIX_RESTORE | Binary-only install succeeded | Approximately 792 MB; upload took about 79 seconds | Cache worked, but the artifact path accidentally included the installed dependency tree and other files |
| [#3](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48432729951) | PREFIX_RESTORE | Binary-only install succeeded | 647 bytes; upload completed in about one second | Corrected report-only artifact path; desired behavior |

Run #3 details:
- Branch: v3.1; tested commit: 348ff59694f3249cc6382ca77691a90915fff1f8.
- Cache classification: PREFIX_RESTORE, matched against the prepared dependency cache key.
- Cache archive restored: 1,582,537,183 bytes (about 1.51 GiB).
- vcpkg reported 24 packages restored from binary cache; the resulting installation contained 57 package records.
- Binary-cache-only manifest install duration measured by the workflow: 42.83 seconds. vcpkg's own completion summary reported 11 seconds for the installation operation; these measurements use different timing boundaries and must not be conflated.
- The workflow explicitly used --only-binarycaching; source builds were not allowed. The log confirmed successful completion without building packages from source.
- The uploaded artifact was exactly cache-performance-report.json, with a final size of 647 bytes. The artifact metadata confirmed the same size.

### Reusable rules for future workflows

1. **Keep cache and artifact purposes separate.** A large vcpkg cache is acceptable when it demonstrably avoids repeated dependency downloads/builds. A report artifact should not contain that cache or the installed dependency tree.
2. **Upload by exact file path.** Prefer a path such as .../cache-performance-report.json, not the parent directory containing installed/, downloads, logs, temporary files, or build outputs.
3. **Do not shrink a useful dependency cache merely because it is large.** The 1.51 GiB cache restore in Run #3 is the performance mechanism; the 647-byte artifact is only the evidence/report. They are different data flows.
4. **Fail fast on a cache miss for cache-only verification.** If the purpose is to verify reuse, classify EXACT_HIT, PREFIX_RESTORE, and MISS separately. On MISS, stop before manifest installation rather than silently turning the check into a costly cold build.
5. **For a binary-reuse test, prohibit source builds.** Use vcpkg's binary-cache-only mode (currently --only-binarycaching) and fail if required compatible binaries are unavailable. This makes the test measure cache reuse rather than an uncontrolled rebuild.
6. **Report enough evidence to diagnose the result.** At minimum record branch/commit, manifest hash, baseline, triplet, cache classification, matched key, binary-only flag, source-build policy, install duration, installed package count, runner image, and outcome.
7. **Verify the artifact after changing its upload path.** Check both the workflow log (number of files and uploaded bytes) and GitHub artifact metadata (final size, name, expiry). A successful workflow alone does not prove that the correct files were uploaded.
8. **Avoid repeatedly uploading bulky logs.** Keep detailed logs in the workflow run where possible. If a log must be retained as an artifact for diagnosis, upload only that specific file and use an appropriate short retention period.
9. **Do not claim an exact cache hit from a prefix restore.** Run #2 and Run #3 prove successful prefix restoration, not an EXACT_HIT. Preserve the distinction in reports and future performance comparisons.
10. **Compare like with like.** Record cache archive size/restore time, package restoration/install time, total job duration, and artifact upload time as separate metrics. Do not attribute cache download time to vcpkg installation or artifact upload.

This experiment establishes a useful workflow pattern: restore a known cache, classify the result, stop safely on a miss, enforce binary-only installation, emit a compact machine-readable report, and upload only that report. Reuse this pattern for future dependency-cache checks where the goal is to verify reuse without paying for a cold build.

## 8. Security and AI-assisted development

AI tools are assistants, not authorities over project architecture or repository policy.

A safe task flow is:
1. Define one bounded objective and allowed branch/path scope.
2. Read the governing role, architecture, contract, and test documents before editing.
3. Inspect the actual branch/HEAD and working-tree state; do not assume local and remote copies match.
4. Establish a checkpoint/known baseline before risky implementation work.
5. Make the smallest coherent change.
6. Run focused tests first, then the required broader validation.
7. Produce a report with changed files, commands, results, limitations, and evidence.
8. Request independent review where practical.
9. Keep human approval for architecture changes, destructive Git actions, merges, releases, secrets, account/security settings, and cloud operations that require authorization.

Additional controls:
- Never put API keys, access tokens, passwords, private environment files, or other secrets in prompts, commits, artifacts, or logs.
- Grant agents only the minimum file, tool, and repository permissions required.
- Do not allow an agent to merge or release merely because it can create a patch.
- Do not delete or weaken tests to obtain a passing result.
- Treat external model/provider retention, training, processing location and privacy terms as inputs to tool selection.
- Keep Developer and Reviewer responsibilities distinct where practical.
- Treat model/provider choice as replaceable tooling; tests, approved contracts and repository documents govern correctness.

### 8.1 Future agent orchestration is not yet an implemented workflow

The project roadmap discusses AI-assisted development and possible Developer/Reviewer agents. These are future plans unless a specific implementation is verified in the target branch. The current PowerShell LDM and GitHub Actions workflows do not, by themselves, establish an autonomous coding agent, a ChatGPT-to-local-executor connection, automatic Pull Request creation, or automatic merge capability.

A future `gitauto` layer should orchestrate bounded tasks around the existing validated build/test infrastructure rather than rewrite the CI system. It should:
- inspect repository and branch state before acting;
- create task-scoped workspaces/branches under policy;
- provide agents with narrowly scoped context and permissions;
- invoke existing validation entry points;
- collect structured reports and artifacts;
- distinguish cloud-capable checks from hardware/GUI checks;
- return diffs and evidence for human review;
- stop before protected operations unless explicit approval is supplied.

Do not implement these capabilities by assuming they already exist.

## 9. Current acceptance boundaries

The following distinctions must remain explicit when planning work:

### Implemented and evidenced in the reviewed system
- Local PowerShell entry points for development/build/test/report workflows.
- Shared Schema v2 report helper and fixture coverage.
- Consolidated automation fixture runner.
- Separate GitHub Actions workflows for automation fixtures, dependency-cache preparation, and application Build/Test.
- Pinned workflow actions, limited permissions, disabled persisted checkout credentials, and concurrency controls.
- vcpkg binary/download cache restore and preparation design.
- Hosted Windows application runs with Debug and Release test success, including runs #716 and #717 at 86/86 each.
- A large reduction in the measured Configure aggregate from 92:48 to 48.66 seconds.
- A documented freeze decision for the accepted CI/cache design.

### Still separate acceptance work
- The dedicated Windows Automation Tests workflow needs its own successful post-separation hosted run to close its acceptance gate.
- The Release package needs an actual launch test on a clean Windows machine. Archive inspection alone is insufficient.

These acceptance items are not a reason to reopen routine cache optimization or block ordinary product development unless the project owner makes them a prerequisite for a particular release.

### Not established by the reviewed evidence
- A fully autonomous AI coding agent connected to GitHub.
- Automatic approval, merge, or release.
- A direct ChatGPT-to-OpenCode execution connection.
- A clean-machine Release launch result.
- A port of the `develop` automation scripts/workflows into `v3.1`.

## 10. Repository file and document map

### Local automation implementation
| Path | Responsibility |
|---|---|
| `tools/rod-dev.ps1` | Local Development Manager; status/configure/build/test/run/report/validate |
| `tools/rod-build.ps1` | Lower-level Configure/Build/Test runner |
| `tools/automation-report.ps1` | Shared run-report, JUnit and execution-root functions |
| `tools/automation-settings.ps1` | Shared settings reader |
| `tools/automation.settings.json` | Versioned build/vcpkg/report settings |
| `tools/tests/automation-all.tests.ps1` | Consolidated fixture-test entry point |
| `tools/tests/automation-report.tests.ps1` | Report/JUnit fixture tests |
| `tools/tests/automation-runner.e2e.tests.ps1` | Runner end-to-end fixture tests |

### GitHub Actions
| Path | Responsibility |
|---|---|
| `.github/workflows/automation-ci.yml` | Fast PowerShell automation fixture checks |
| `.github/workflows/windows-dependencies.yml` | vcpkg dependency cache preparation |
| `.github/workflows/windows-ci.yml` | Full Windows application Build/Test and artifact/report collection |
| `.github/dependabot.yml` | Scheduled dependency update PR configuration for Actions and vcpkg |

### Governing and supporting documents on `develop`
| Document | Use |
|---|---|
| `doc/09-development-automation-and-ai-tools.txt` | Automation architecture, policy, AI-tool boundaries and technical interpretation |
| `doc/11-cmake-configure-performance-investigation.txt` | Detailed Configure performance investigation, cache solution, timing evidence and CI freeze decision |
| `doc/DEVELOPMENT-BACKLOG.txt` | Central task status, priorities, acceptance criteria and approval gates |
| `AGENTS.md` | Repository-wide agent instructions and operating constraints |
| `ROLES-CATALOG.txt` | Project roles and responsibilities |
| `doc/13-ai-agent-roadmap-EN.txt` | Future AI-agent roadmap; planning, not proof of implementation |
| `doc/12-development-history-archive.txt` | Historical provenance and dated development record |

Use the live versions on the relevant branch. Some topic documents contain dated sections; the latest branch policy and central backlog take precedence over older historical statements. Do not copy old branch assumptions or old validation counts into current operating instructions without checking their date and source.

## 11. Maintenance checklist

For routine maintenance, inspect rather than modify by default:

- [ ] Confirm current branch policy and repository permissions.
- [ ] Review open Dependabot PRs and verify their target branch.
- [ ] Review pinned action SHAs and upstream security advisories.
- [ ] Confirm workflow permissions remain minimal.
- [ ] Confirm checkout credentials remain non-persistent unless a documented write operation requires otherwise.
- [ ] Check whether cache keys still include the relevant manifest identity, platform/triplet and deliberate cache epoch.
- [ ] Inspect cache hit/matched-key information and vcpkg ABI/package output when a real regression occurs.
- [ ] Keep the application build tree on the runner that created it; do not transfer it as a generic cache.
- [ ] Confirm report schema and fixture coverage after report changes.
- [ ] Keep local, hosted, artifact-inspection and clean-machine evidence separately labelled.
- [ ] Update the central backlog and the owning technical document when acceptance status changes.
- [ ] Do not dispatch expensive workflows or change repository/account settings without the required approval.

## 12. References

Repository sources:
- Automation and AI tools: https://github.com/ehsramezani-creator/Rod-of-Moses/blob/develop/doc/09-development-automation-and-ai-tools.txt
- CMake Configure performance investigation: https://github.com/ehsramezani-creator/Rod-of-Moses/blob/develop/doc/11-cmake-configure-performance-investigation.txt
- Development backlog: https://github.com/ehsramezani-creator/Rod-of-Moses/blob/develop/doc/DEVELOPMENT-BACKLOG.txt
- Automation workflow: https://github.com/ehsramezani-creator/Rod-of-Moses/blob/develop/.github/workflows/automation-ci.yml
- Dependency preparation workflow: https://github.com/ehsramezani-creator/Rod-of-Moses/blob/develop/.github/workflows/windows-dependencies.yml
- Windows application CI: https://github.com/ehsramezani-creator/Rod-of-Moses/blob/develop/.github/workflows/windows-ci.yml

Official technical references:
- GitHub Actions workflow syntax: https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax
- GitHub Actions secure use: https://docs.github.com/en/actions/reference/security/secure-use
- GitHub Actions dependency caching: https://docs.github.com/en/actions/concepts/workflows-and-actions/dependency-caching
- vcpkg CMake integration: https://learn.microsoft.com/en-us/vcpkg/users/buildsystems/cmake-integration
- vcpkg binary caching: https://learn.microsoft.com/en-us/vcpkg/reference/binarycaching
- vcpkg binary-cache troubleshooting: https://learn.microsoft.com/en-us/vcpkg/users/binarycaching-troubleshooting
- CMake command-line profiling: https://cmake.org/cmake/help/latest/manual/cmake.1.html
- GitHub-hosted runner images: https://github.com/actions/runner-images

---

## 13. Change policy for this guide

This document should be updated when the automation architecture, workflow responsibilities, operational commands, security controls, performance baseline, or acceptance status materially changes.

When updating it:
- preserve the distinction between current behavior, historical evidence, proposals, and unresolved acceptance;
- link to the implementation and authoritative technical decision rather than duplicating large source files;
- keep the central backlog as the sole active task-status register;
- do not convert a one-time run measurement into a guaranteed duration;
- do not reopen the frozen CI/cache design without concrete evidence and an explicit, bounded investigation;
- verify all paths and branch-specific claims against the branch being documented.

**End of guide.**

## 7.5 Full repository audit: v3.1 baseline

A lightweight GitHub Actions audit was added at:

- Workflow: `.github/workflows/v3.1-repository-audit.yml`
- Workflow run: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48434808226
- Workflow file: https://github.com/ehsramezani-creator/Rod-of-Moses/blob/v3.1/.github/workflows/v3.1-repository-audit.yml

The successful run audited commit `3872f9aff4662b26a30088ee47410b9739f7fca9` and inventoried all 220 Git-tracked files.

### Baseline inventory

| Category | Files |
|---|---:|
| C++ source and headers | 162 |
| Build definitions (`CMakeLists.txt` / CMake files) | 12 |
| Automation scripts | 7 |
| Configuration files | 10 |
| Documentation | 21 |
| Empty placeholders (`.gitkeep`) | 8 |
| **Total** | **220** |

The audit computed SHA-256 for every tracked file and checked JSON syntax for both JSON files. The resulting status counts were:

- 210 non-empty files inventoried and hashed.
- 2 JSON files parsed successfully.
- 8 empty placeholder files; these are intentional `.gitkeep` entries, not missing-file failures.
- 0 inventory or JSON validation errors.

The same run parsed all 7 tracked PowerShell files using the PowerShell language parser and all 7 tracked YAML files using Ruby's YAML parser. Both checks passed.

The workflow publishes `repository-audit.json` and `repository-audit.csv` as the `Rod-of-Moses-v3.1-Repository-Audit` artifact (14-day retention).

### Scope and limitations

This is the first repository-wide inventory and basic syntax-validation baseline. It does **not** establish that C++ code compiles, that CMake projects configure, that modules link, or that runtime tests pass. Specifically:

- C++ syntax has not yet been checked.
- CMake configure/build has not yet been run as part of this audit.
- PowerShell files were parsed, not executed.
- YAML syntax was parsed; GitHub Actions semantic behavior was not fully validated.
- Runtime and cross-stage integration tests were not run.

### Rules for extending the audit

1. Keep the audit restricted to branch `v3.1`; do not change `master` or `develop`.
2. Preserve the fast inventory job. It should remain independent of dependency installation and application builds.
3. Add language- and module-specific checks as separate jobs so failures identify the responsible validation layer.
4. Do not mark a file or module as fully validated merely because it was inventoried, hashed, or parsed.
5. Record every validation layer separately in the report: inventory, syntax, configure, build, unit tests, integration tests, and runtime.
6. Treat empty `.gitkeep` files as placeholders, not as errors.
7. Keep expensive dependency and build checks separate from the fast audit; reuse the established vcpkg cache guidance in section 7.4.



## 7.6 Windows Debug/Release and isolated-stage validation (2026-12-10)

### Full Windows build and test

- Workflow: `.github/workflows/v3.1-build-test.yml`
- Run: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48436612145
- Validation commit: `df8c802486e8281065b10db753f551692c60d7c1`
- x64 Windows, Debug and Release configurations.
- CMake configure, all configured targets, and CTest succeeded in both configurations.
- CTest: 43/43 passed in Debug and 43/43 passed in Release (86 successful test executions; zero failures).
- Measured durations: vcpkg binary-cache-only install 41.62 s; CMake configure 22.62 s; Debug build 136.73 s; Debug CTest 4.73 s; Release build 156.81 s; Release CTest 2.99 s.
- 57 installed package records; binary-cache-only policy was enforced and no source builds were allowed. The restored cache was a prefix match, not an exact cache hit.
- Artifact: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48436612145/artifacts/16350148789

### Isolated stage build/test

- Workflow: `.github/workflows/v3.1-stage-isolation.yml`
- Successful run: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48437606904
- Workflow commit: `64e53c78d03734487646fbd12d6ebf2ac59871f8`
- S01 source modules (Recorded, Webcam, Direct, and process isolation): 13/13 CTest passed; configure 14.58 s; build 59.64 s.
- S02 Adaptor with FrameCore prerequisite: 10/10 CTest passed; configure 5.93 s; build 23.06 s.
- S03 Algorithm Integration with S02 and FrameCore prerequisites: 23/23 CTest passed; configure 5.84 s; build 49.43 s.
- All three isolated builds used the binary-cache-only dependency policy.
- Artifact: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48437606904/artifacts/16350506900
- S04 through S08 currently contain only placeholders and have no implementation targets to build or test.

### Extended compile coverage and harness correction

- The isolated workflow was extended to compile standalone GUI utility sources that are excluded by their modules' parent-project CMake conditions, plus one unreferenced legacy Webcam probe. These executables are built only; they are not launched and no camera is accessed.
- The first extended attempt (run https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48438408949, commit `b64bf7b836924f376c31b45392eaf53c7d536e6e`) exposed two harness configuration issues: a temporary target did not inherit C++20, and the standalone DirectCapture GUI target needed the MSVC-specified `_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS` compatibility definition.
- The workflow-only correction is commit `cb1fb0d046d3baee0ab88f50f2b4be8ecb018f21`: the S01 harness explicitly sets C++20 and the DirectCapture compile-only target receives the documented MSVC compatibility definition.
- Final revalidation run: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48438978522 — succeeded. The additional standalone targets for DirectCapture, RecordedPlayer, Webcam, and WebcamFrameIntegration built successfully; the unreferenced legacy Webcam probe also compiled successfully. These programs were not launched and no camera was accessed.
- The repository contains 83 tracked C++ translation units. The main Debug/Release build plus isolated compile-only targets now provide compile coverage for all 83/83 translation units. This is compile coverage, not runtime coverage of every standalone utility.
- Isolated final CTest results remained successful: S01 13/13, S02 10/10, S03 23/23.
- Final report artifact: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48438978522/artifacts/16352715183
- No project source files were changed to address the harness findings.

### Architecture review finding (not changed)

- The S01 root CMake file directly adds `stages/s03-algorithmintegration` and links the S03 `AlgorithmManagementUi` target.
- The S01 GUI entry point also includes and instantiates `AlgorithmManagementWindow`. This is a direct build/UI control dependency from S01 to non-adjacent S03, while the stage architecture rules in `documents/stages.md` restrict stage-to-stage exchange to adjacent stages.
- The inspected code showed UI composition/control rather than a direct algorithm-data handoff; the S03 window is still a placeholder. This distinction does not erase the direct dependency. It remains an architecture review item; no code or CMake boundary was changed during validation.

### Repository audit

- Audit run after adding the isolated workflow: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48438978398 (the subsequent documentation-only commit was also audited in run https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48439447564)
- 222 tracked files inventoried; 162 categorized as source files, 8 empty placeholders; zero inventory/validation errors. All tracked YAML and PowerShell files passed syntax parsing.
- This inventory/syntax result is not a claim that every file has runtime coverage. All 83 tracked C++ translation units now have compile coverage, but standalone GUI utilities were built only and not executed; S04-S08 have no implementation targets.


## 7.7 Static stage-boundary dependency audit (2026-12-10)

- Workflow: `.github/workflows/v3.1-stage-boundary-audit.yml`
- Scanner: `.github/scripts/audit-stage-boundaries.py`
- Final run: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48440253054
- Scanner correction commit: `1a07154d04d876bf87b37ba38fb2109215727391`; it resolves `CMAKE_CURRENT_SOURCE_DIR` and `CMAKE_CURRENT_LIST_DIR` when evaluating `add_subdirectory` paths.
- The report scanned 224 tracked files and 12 CMake files, finding 19 cross-stage dependency edges. Six edges are non-adjacent S01-to-S03 dependencies.
- The six reported edges are:
  1. S01 `add_subdirectory` directly includes S03.
  2. S01 `InputSourceApp` links S03 `AlgorithmManagementUi`.
  3. S01 `R26NonCooperativeLifecycleIntegrationTests` links S03 `AlgorithmConnector`.
  4. S01 GUI entry point includes S03 `AlgorithmManagementWindow.h`.
  5. S01 R26 integration test includes S03 `AlgorithmDispatcher.h`.
  6. The R26 support connector includes S03 `IAlgorithmConnector.h`.
- Adjacent dependencies such as S01-to-S02 (`CapturePipeline`/Adaptor) and S03-to-S02 (Adaptor contracts) are not classified as violations.
- The workflow is intentionally report-only: it succeeds and uploads JSON even when non-adjacent dependencies are found. It does not change code or block product builds.
- These findings match the strict rule in `documents/stages.md` that a stage must not communicate directly with a non-adjacent stage. The GUI composition root and R26 integration test are candidates for relocation to an application-level shell or project-level integration-test area, respectively. No implementation change was made; owner review is required before changing stage boundaries.
- Artifact: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48440253054/artifacts/16352691004


## 7.8 C++ static analysis and stage-boundary review (2026-12-10)

### Cppcheck baseline

- Workflow: `.github/workflows/v3.1-cpp-static-analysis.yml`
- Runner: Ubuntu 24.04; Cppcheck 2.13.0.
- Scanner: `.github/scripts/run-cppcheck-audit.py`
- Final run: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48442534164
- Artifact: https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48442534164/artifacts/16351857577
- The final invocation explicitly forces C++ language mode, C++20, and a Win64 platform model. It analyzed 162 tracked C/C++ source/header files and supplied 18 repository include directories.
- Final report: 5 findings — 4 performance suggestions and 1 cross-translation-unit ODR diagnostic. The first analyzer attempt treated header files as C and produced invalid syntax diagnostics; that configuration was corrected with `--language=c++`. Do not use the first attempt's 61 syntax diagnostics as project defects.
- The ODR diagnostic reports a global `WindowEntry` definition in both `gui/s01-inputsource/a-direct/main.cpp` and `gui/s01-inputsource/b-sourcecoordinator/main.cpp`. These files are compiled into separate executable targets (`DirectCaptureStandaloneCompileOnly` and `InputSourceApp`), not linked into one binary. This is a Cppcheck whole-repository/target-awareness false positive, not evidence of an ODR violation in the current build.
- Performance findings:
  1. `CaptureProcessAsyncController::open(SourceConfiguration, Completion)`: the configuration contains strings and is serialized synchronously without being captured by the asynchronous task. Passing by const reference is a plausible copy-reduction improvement; no code change was made.
  2. `CapturePipeline::processFrame(Frame)`: the caller passes `std::move(*outcome.frame)`; pass-by-value intentionally receives ownership. Do not change based on this diagnostic alone.
  3. `AlgorithmDispatcher(AlgorithmDispatcherLimits)`: the limits are a small scalar configuration value; pass-by-value provides a local snapshot and is reasonable.
  4. `FramePreparationService(FramePreparationLimits)`: likewise a small scalar configuration value; pass-by-value is reasonable.
- Cppcheck is report-only. Missing third-party/system includes are suppressed, so some dependent code paths may be partially analyzed. This is not a compiler/linker run, and findings require human review.

### Six non-adjacent S01-to-S03 edges: root-cause review

The mandatory rules in `documents/stages.md` §3–4 prohibit S01 from communicating directly with S03. `documents/gui-organization.md` also says the GUI must not create dependencies between non-adjacent stages.

The six scanner edges reduce to three root causes:

1. **S01 is currently acting as the whole-project CMake entry point.**
   - `stages/s01-inputsource/CMakeLists.txt` adds S02 (adjacent, permitted) and also adds `../s03-algorithmintegration` (non-adjacent, not permitted).
   - It links `InputSourceApp` to S03's `AlgorithmManagementUi`.
   - The repository root currently has no `CMakeLists.txt`; the build is rooted inside S01. This build-aggregation responsibility is the structural reason S01 knows how to build S03.

2. **The S01 GUI file is also the application composition root.**
   - `gui/s01-inputsource/b-sourcecoordinator/main.cpp` includes `AlgorithmManagement/AlgorithmManagementWindow.h`, stores an `AlgorithmManagementWindow*`, creates the S03 window, and opens it from the S01 main window.
   - The S03 window is presently only a placeholder shell; no algorithm data exchange is performed in the inspected implementation. Nevertheless, the compile-time include, target link, and direct object construction are real non-adjacent dependencies and conflict with the GUI organization rule.
   - The composition of independently owned stage windows belongs at an application-level shell outside S01/S03, not inside S01.

3. **R26 is a cross-stage integration test placed inside S01.**
   - `R26NonCooperativeLifecycleIntegrationTests.cpp` instantiates S03 `AlgorithmDispatcher`, while its fixture `R26NonCooperativeConnector.h` implements S03 `IAlgorithmConnector`.
   - The test also creates an S02 `adaptor::NormalizedFrame` and exercises S01 `LifecycleTaskRunner` while the S03 worker is blocked. It intentionally tests a three-stage lifecycle interaction; it is not an S01 unit test.
   - The test and its support fixture should be owned by a repository-level integration-test area, outside all individual stages. Its CMake target should be created by the application/repository test aggregator.

### Recommended migration sequence (not implemented)

1. Introduce a repository-level CMake entry point/application build aggregator. It should configure S01 and its adjacent S02 dependency, then S03 after its S02 contracts are available. S01 may retain its S01-to-S02 dependency; it must no longer add or link S03.
2. Move application composition out of `gui/s01-inputsource/b-sourcecoordinator/main.cpp` into an application-level desktop shell. Keep stage-owned GUI and service interfaces in their owning stage; the application shell may compose those public interfaces and windows. This requires separating app composition from the large existing S01 window implementation rather than merely changing an include path.
3. Move the R26 integration test and its connector fixture into a top-level integration-test directory, then register it from the repository-level CMake test aggregator. Preserve its existing lifecycle assertions and test coverage.
4. Re-run Debug and Release builds/tests, the three isolated-stage builds/tests, the 83-translation-unit compile-coverage checks, the repository audit, and the stage-boundary audit. The non-adjacent dependency count should become zero without weakening the adjacent-stage rule.

No product source, CMake stage boundary, test location, or architecture rule was changed during this review. The only changes in this section are analysis tooling and documentation. Any migration must preserve the existing public contracts and be performed in small, verifiable steps.


## 7.9 R26 experimental integration test — historical v3.1 record (2026-12-10)

This section preserves the historical v3.1 decision to park the R26 non-cooperative lifecycle test. Its source and fixture were subsequently removed from the `mini` branch; none of the paths below is an active file in `mini`.

- At the time of the v3.1 record, the test source was preserved at `tests/experimental/r26/R26NonCooperativeLifecycleIntegrationTests.cpp`; it is absent from `mini`.
- At the time of the v3.1 record, its connector fixture was preserved at `tests/experimental/r26/support/R26NonCooperativeConnector.h`; it is absent from `mini`.
- The files were moved out of S01 because the test intentionally combines S01 lifecycle behavior, S02 normalized-frame types, and S03 algorithm-dispatcher/connector contracts. It is a cross-stage integration test, not an S01-owned test.
- The R26 executable and CTest registration have been removed from `stages/s01-inputsource/CMakeLists.txt`. The parked source and fixture are not compiled or executed by the standard build.
- No R26 test logic or fixture implementation was changed in the historical parking operation. The files were later removed from `mini`; this guide does not claim they remain available on that branch.
- This is a temporary suspension, not a deletion, pass, or failure of R26 validation.

### Conditions for restoring R26

Restore and run R26 only after:
1. The v3.1 stage build boundaries and application composition are stable.
2. A repository-level integration-test CMake owner exists outside individual stages.
3. The test target explicitly declares its S01, S02, and S03 public-contract dependencies without introducing a stage-to-stage shortcut.
4. Debug and Release CI can run the test as a separately identified integration-test layer.

Until those conditions are met, keep the parked files unchanged and do not include R26 in routine stage validation.

## 7.10 S01/S02/S03 application composition boundary (2026-12-10)

The first application-composition refactor is implemented on v3.1. This section supersedes the proposed application-boundary steps in section 7.8; the R26 suspension and restoration conditions in section 7.9 remain in force.

- The repository-root `CMakeLists.txt` is the application composition layer. It configures S01 (which may consume adjacent S02), then S03, and creates the `InputSourceApp` executable.
- S01 now exports the `InputSourceUi` target. Its main-window implementation no longer includes, constructs, or stores an S03 `AlgorithmManagementWindow`.
- S01 exposes `input_source_ui::createMainWindow(std::function<void()>)`. The callback is an application-level UI request; the root desktop entry point supplies the implementation and owns the S03 window. The existing Adaptor-active gate remains in S01, so the callback is only invoked when forwarding is active.
- S02 now owns the `AdaptorUi` target and compiles its own `AdaptorWindow.cpp`. Consumers link `AdaptorUi`; they must not compile S02 GUI implementation files inside another Stage.
- S03 continues to own `AlgorithmManagementUi`. The root application links the public S01 and S03 UI targets without making S01 depend on S03.
- Windows deployment remains enabled through the root `InputSourceApp` target. The deployment script remains under `stages/s01-inputsource/cmake/DeployWindows.cmake`; its invocation and package destination are now configured at the root.
- The Stage boundary audit for commit `e0803784d4e61329bc666115f670520369c557a0` scanned 13 CMake files and reported 14 cross-stage dependency edges, with zero non-adjacent edges. The audit is report-only; full Debug/Release and isolated-stage build/test results must be recorded separately.

R26 was historically parked under `tests/experimental/r26` on v3.1; those files are not present on `mini` and are not part of this refactor.

## 7.11 Stage contract audit — v3.1 (2026-12-10)

Static source review was first recorded against `869e744b2c2a7791d51027929286bcc237733e32` and revalidated against current `v3.1` commit `5a9337669189208ce4847a54293a822543803ad8`. See `documents/stage-contract-audit-v3.1.md` for current evidence.

The central findings remain open: S01 directly configures, invokes, resets, and presents S02 Adaptor functionality; S01 CMake adds/links S02 targets; Windows and non-Windows have separate Adaptor forwarding paths. The S02→S03 normalized-frame input still carries S01 `SourceDescriptor` metadata and lacks an explicit top-level schema version and complete pixel-buffer mutation/lifetime guarantees. S03→S04 still has no established receiver contract/consumer.

A standalone S01→S02 contract and tests have since been added. They pass independently, but the live application does not yet use them. The expanded scanner now distinguishes adjacent from non-adjacent edges and reports S01→S02 implementation coupling separately. Run `48470963871` on `bc184f27c0a8546cf45154cadebff7a17ed840cf` found 14 edges (14 adjacent, 0 non-adjacent) and 11 S01→S02 implementation-coupling edges. The workflow is green because it is report-only; the architecture assessment is a warning, not an acceptance.

Continue only on `v3.1`; keep R26 parked. Do not mark the stage boundaries accepted until the source-level dependencies are removed and the runtime handoff is verified.

## 7.12 Proposed S01→S02 acquired-frame contract V1 (2026-12-10)

Created `documents/contracts/s01-to-s02-acquired-frame-v1.md` as the contract design. A standalone C++ implementation and test target now also exist under `contracts/s01-to-s02/`:

- `AcquiredFrameV1.h/.cpp` defines the versioned session/frame/end events and stateful validator.
- `AcquiredFrameContractTests.cpp` covers lifecycle, invalid/stale frames, sequence gaps, deep-copy behavior, and capture/media clock separation.
- The isolated contract test passed in Stage Isolation run `48467703871` on commit `ba8c7b4d12ae1521de6a17770e593b030b6ee517`.

This is a tested standalone contract artifact, **not yet the live runtime contract**. S01's current `CapturePipeline` still calls Adaptor implementation directly, so the migration and full acceptance criteria in the contract document remain outstanding.

## 7.13 Windows Runtime Validation — initial CI implementation (2026-12-10)

The existing `v3.1 Windows Build and Test` workflow previously configured CMake with `INPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT=OFF`; its successful Debug/Release builds therefore did not validate the standalone Windows package.

Commit `5a9337669189208ce4847a54293a822543803ad8` enables the existing CMake deployment step and adds a Release package smoke check:

1. Verify the app executable, worker executable, Qt runtime DLLs, `qt.conf`, and Windows platform plugin are present.
2. Launch the packaged application with a restricted `PATH` containing only the package and Windows system directories, so the runner's vcpkg installation cannot hide missing runtime DLLs.
3. Require the GUI process to remain alive for 15 seconds; early exit is a failure.
4. Create a portable ZIP and SHA-256 file and upload them with the CTest/runtime logs.

This first check is a startup smoke test, not full UI interaction, hardware validation, or proof of behavior on every user PC. Its result remains pending until workflow run `48470780807` completes. The package must not be described as validated before that result is inspected.

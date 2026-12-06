# Rod-of-Moses — Repository Instructions and Engineering Entry Point

**Single mandatory starting point:** read this file at the beginning of every project task. It contains the durable repository operating rules, role assignment method, current execution boundaries, and links to canonical project records. No separate root handoff or temporary instruction file is required.

## 1. Authority and source precedence

1. The Project Owner's latest explicit instruction controls task intent, scope, approvals, and acceptance.
2. This `AGENTS.md` is the single repository-wide instruction and navigation source.
3. `doc/DEVELOPMENT-BACKLOG.txt` is the sole active register for unfinished, paused, acceptance, and approval-gated tasks.
4. The canonical topic documents under `doc/` own technical specifications, decisions, dated status, and evidence as mapped below.
5. `ROLES-CATALOG.txt` defines role responsibilities and expertise, not permissions.
6. Git source and exact target-branch evidence outrank summaries. Preserve historical evidence with its date and scope; do not silently promote it to current fact.

When records conflict, prefer the latest explicit Project Owner instruction, then current source and current backlog, then latest commit-specific validation, then later dated history, then older snapshots and proposals. Stop for the Project Owner if a conflict affects scope, permissions, product intent, architecture, or acceptance.

## 2. Durable operating rules

These rules consolidate the former root `temp.txt` safeguards into this file. They apply to all project work.

1. **Bounded scope:** task-scoped application source, modules, automation, and documentation may be changed on `develop` under the current owner authorization. Make only changes needed for the active task and its acceptance criteria. This standing authorization does not approve unrelated work, dependencies, settings, product choices, or material architecture/public-contract changes.
2. **Read the entry point:** before each project response/work cycle, re-read this `AGENTS.md` from `develop`. After each response, re-read it from Git as the continuity checkpoint; update it only when durable repository-wide rules, navigation, or current operating boundaries change.
3. **Git-first inspection:** use the exact target-branch Git version as the source of truth. When a local working copy is involved, compare its file hash with the Git blob before relying on local content; inspect local differences only when necessary.
4. **Single local working-copy root:** the only authorized local project working-copy path is exactly `C:\Users\ehsra\Documents\GitHub\Rod-of-Moses`. This rule is mandatory; see Section 2.1 below for scope, prohibited alternatives, and generated-artifact limits.
5. **Work directly in Git:** perform authorized repository edits through direct Git/GitHub operations. Do not hand repository tasks to another execution environment or rely on uncommitted local changes.
6. **Autonomous bounded execution and commits:** when the task does not require user-computer validation or an owner decision, complete all eligible dependent Git steps without unnecessary pauses. Every completed change must be committed and read back from Git. Ask the Project Owner only when a required decision, permission, or user-side validation is reached.
7. **Branch policy:** `develop` is the only permanent development/write branch. `master` is the permanent stable branch and must not receive direct development edits or commits; update it only by an explicitly owner-approved transfer of a reviewed stable state from `develop`. Temporary branches may be created from `develop` for isolated side development or temporary tests. They are non-permanent and must be deleted after their work is complete, its useful result is integrated or recorded on `develop`, and no needed work remains only on the temporary branch. Do not delete an unfinished temporary branch or any permanent branch. Read access to other branches is permitted. Historical branch names in dated records do not create current branch roles. Never promote, merge, rebase, reset, force-push, rewrite history, or change permanent branch topology without the required explicit owner authorization.

Additional safety constraints:
- Do not run builds, tests, PowerShell fixtures, GUI/application launches, hardware checks, package validation, or GitHub Actions/CI unless the Project Owner explicitly requests the relevant validation.
- The bounded hosted Windows validation authorization was consumed by run `46732123231`; no additional Actions/cloud run is authorized without a new explicit owner request. Keep additional cloud spend at **$0**; do not enable paid fallback, increase quotas, or change account/security settings.
- Never access, request, expose, or commit secrets, credentials, tokens, private keys, or `.env` contents.
- Preserve unrelated files, branches, worktrees, stashes, backups, build trees, package outputs, and snapshots. A deletion is permitted only when it is explicitly within the Project Owner's current task scope.
- Keep automation optional: direct CMake/MSBuild/CTest workflows must remain usable independently of LDM, agents, or cloud services.
- Never claim a test, build, GUI, hardware, package, CI, or independent review result that was not actually performed by the named party against the exact commit.


### 2.1 Mandatory local working-copy path

The Project Owner has designated exactly one authorized local working-copy root on the owner's computer:

\`C:\Users\ehsra\Documents\GitHub\Rod-of-Moses\`

All manual project work, source edits, repository-local documentation edits, Git operations, and local project commands that operate on the working copy must target this exact repository root or paths beneath it. No alternate clone, copied source tree, checkout, Git worktree, mirror, or external directory may be used as a project working root, editable source tree, or source of truth.

If the repository is absent from this exact path, stop and ask the Project Owner. Do not silently use, create, move, copy, delete, or recreate another working copy.

Tool-managed build directories, caches, logs, reports, and generated source snapshots outside the repository root are not alternate working copies only when they are produced by documented project automation, remain generated artifacts, and are never manually edited or treated as source of truth. Commands and automation that select a repository root must verify the exact authorized path before operating.

This rule governs the Project Owner's local computer. It does not imply that the assistant has inspected or can control that filesystem.
## 3. Required task workflow

### Before editing
1. Read this file from `develop`; confirm the live `develop` HEAD and inspect the exact target paths.
2. Read `ROLES-CATALOG.txt` and only the role sections needed for the task.
3. Read the relevant canonical topic documents and the current central backlog. Do not read unrelated technical material merely to create activity.
4. Define the bounded objective, in-scope/out-of-scope paths, dependencies, acceptance criteria, approval gates, and validation boundary.
5. Distinguish current source facts, design decisions, historical evidence, user-reported validation, executed tests, and proposals.

### During editing
6. Make the smallest coherent change set. Combine dependent documentation/Git changes when this reduces intermediate inconsistent states.
7. For coordinated multi-file Git changes, prefer the Git data workflow: create blobs, create one tree based on the observed parent tree, create one commit, then update only `develop` with an expected-HEAD check. This keeps related changes atomic and traceable.
8. Never write the same path concurrently. If a blob SHA or branch HEAD changes, re-fetch and reconcile; do not overwrite concurrent work.
9. Stop when a product decision, material architecture choice, source contract, permission, or acceptance criterion is unresolved.

### At completion
10. Review the complete diff, affected links, indexes, status labels, source backlinks, and language counterparts.
11. Update the owning canonical document and central backlog together when task status or source backlinks change. Update this file only for repository-wide instructions, operating boundaries, or navigation changes.
12. Commit every authorized completed change on `develop`; read changed files back from Git and verify the resulting branch HEAD and commit.
13. Report changed paths, commit SHA, exact verification performed, checks not run, evidence class, and unresolved risks.
14. Do not treat a commit, static inspection, test definition, or role assignment as owner acceptance.

### After implementation: GitHub Actions handoff
15. At the end of each bounded development task, determine whether an enabled GitHub Actions workflow actually validates the changed scope. If so, prepare and provide its direct workflow page/dispatch link, with the intended branch (normally `develop`) and any required inputs. If no suitable workflow exists or the change is not meaningfully covered by CI, state that explicitly instead of presenting an unrelated workflow.
16. The Project Owner starts manually dispatched workflows from the supplied link. Preparing a link is not permission to dispatch, rerun, cancel, or otherwise operate a workflow. Never claim that a run has started until GitHub reports it.
17. After the owner starts the workflow, use the supplied run URL (or identify the exact run from GitHub) to inspect its status, job steps, logs, reports, and artifacts as relevant. Report the exact commit, branch, conclusion, test counts, cache/artifact facts, and failures; distinguish CI evidence from owner-run local, GUI, hardware, and clean-machine validation. Record results in the owning canonical document and update the backlog only when task status or acceptance changes.
18. Do not start a new run while an applicable run is already active unless the owner explicitly requests another run and its purpose is clear. Respect workflow scope, manual dispatch requirements, approval gates, and the repository's cloud-spend/security limits.

## 4. Role assignment and this agent's operating role

Start with `ROLES-CATALOG.txt`, select the smallest role set that covers the task, and read the corresponding role sections.

For coordinated repository/documentation work, this agent operates as:
- **Primary — Technical Lead:** coordinates the task, selects compatible roles, sequences integration, checks technical consistency, and escalates owner/architecture decisions.
- **Execution — Developer Agent:** performs only the bounded, owner-authorized Git changes and supplies a reviewable diff and commit evidence.
- **Supporting — Technical Writer:** keeps instructions, links, indexes, and canonical documents accurate and synchronized.
- **Supporting — Technical Project Manager:** tracks dependencies, blockers, status, and evidence without expanding scope.
- **Conditional — Software Architect:** reviews module boundaries, dependencies, lifecycle, and public contracts when the task touches architecture.
- **Separate QA / Independent Reviewer:** QA owns test strategy/evidence; an Independent Engineering Reviewer performs read-only review. This agent must never describe its own self-review as an independent review.

Role assignment does not grant file, branch, tool, test, cloud, account, or approval permissions. The Project Owner remains the final authority.

## 5. Canonical document map

Read the documents relevant to the task. `doc/README-EN.txt` is the detailed branch-specific inventory.

| Path | Authority |
|---|---|
| `doc/01-project-status-and-development-history.txt` | Dated project status, completed work, validation history, and remaining work summary |
| `doc/DEVELOPMENT-BACKLOG.txt` | Sole active register for unfinished tasks, acceptance, blockers, approvals, and return-to-source lifecycle |
| `doc/02-current-application-architecture.txt` | Current modules, contracts, frame flow, lifecycle, and implementation boundaries |
| `doc/03-computer-vision-algorithm-catalog.txt` | CV taxonomy and algorithm input/output specification |
| `doc/04-game-agent-target-architecture.txt` | Conceptual Game Agent target; not proof of implementation |
| `doc/05-screen-region-model.txt` | Conceptual screen-region model and calibration requirements |
| `doc/06-algorithm-management-architecture.txt` | AlgorithmManagement foundation and runtime-integration boundaries |
| `doc/07-build-test-and-deployment-guide.txt` | Build, test, deployment procedures, and dated evidence |
| `doc/08-development-and-git-workflow.txt` | Branch responsibilities, Git workflow, documentation synchronization, and safeguards |
| `doc/09-development-automation-and-ai-tools.txt` | Automation architecture, tool boundaries, AI policy, and automation evidence |
| `doc/10-technical-decisions-and-open-issues.txt` | Accepted decisions, review findings, open items, and evidence boundaries |
| `doc/11-prioritized-remediation-and-verification-plan-EN.txt` | Dependency-ordered remediation plan; not implementation authorization |
| `doc/12-development-history-archive.txt` | Detailed dated chronology and archived snapshots |
| `doc/13-ai-agent-roadmap-EN.txt` | Planning-only future Developer/Reviewer roadmap |
| `doc/14-documentation-review-consolidated.txt` | Supplemental synthesis, subordinate to owning documents |
| `doc/15-historical-repository-tree-map.txt` | Historical tree snapshot; not a current repository inventory |
| `doc/16-visual-algorithm-development-environment-EN.md` | Proposed visual algorithm development environment; planning reference only |
| `doc/17-process-isolation-architecture-EN.md` | Owner-approved phased capture-worker/process-isolation architecture |
| `doc/project-analysis/` | External project research, comparison, templates, and registry |

## 6. Current engineering invariants

- The documented application baseline is modular C++20 / CMake / Qt 6, currently Windows desktop.
- Active capture sources are Direct, Recorded, and Webcam; TightVNC is obsolete.
- Preserve the documented boundary: capture sources → FrameCore → Adaptor → AlgorithmConnector/dispatcher → algorithm connector/result presentation.
- Keep `StandardFrame` and `SourceDescriptor` distinct. Keep Adaptor algorithm-agnostic; GUI code presents state and controls rather than owning capture or image processing.
- Do not claim AlgorithmManagement is the single active runtime path without current source evidence.
- Template Matching is an experimental image-matching method, not semantic WoW perception or a general autonomous agent.
- Game Agent, World State Model, fusion, planning, and action control are target architecture unless verified in current source.
- Never equate normalized-frame coordinates with screen, desktop, or game-world coordinates. Preserve timestamp, sequence, generation, session identity, freshness, uncertainty, and coordinate-space semantics.
- Do not claim hard real-time or bounded backend cancellation guarantees on a general-purpose desktop OS without evidence.

## 7. Current implementation and validation snapshot

This is a navigation snapshot, not a second task register. The central backlog and latest dated source documents remain authoritative.

- The 2026-12-03 Phase 2C source update records all three Windows capture types routed through the dedicated worker-backed CapturePipeline. MainWindow is a queued presentation/metadata client; capture reads, frame standardization, FrameCore/Adaptor processing, and playback scheduling run on the pipeline thread. See the latest sections of documents 01, 02, 10, 17, and the GH-01–GH-07 checklist in the backlog.
- GH-01–GH-03 and GH-05–GH-07 are recorded implemented in source/documentation. GH-04 process-fault validation is owner-reported PASS on develop source commit `6741d78dfbe9aae70a1f26b23cd09ca2918514e8`: full all-target Release Build PASS, focused CaptureWorker tests 4/4 PASS, and full Release CTest 41/41 PASS, including the child-only unhandled Access Violation and process API failure/recovery cases in their parent test targets. The owner also reports full all-target Debug/Release Builds and Debug/Release CTest 41/41 PASS. The earlier Release failures were not reproduced, but their root cause remains unknown. The standalone Release GUI ENG-R18 matrix is now owner-reported PASS: Recorded↔Webcam↔Direct switching, Direct A→B, Stop/Restart, Pause/Resume, Reset, repeated Adaptor activation/deactivation, responsiveness, and normal shutdown; ENG-R18 is closed. These are owner-reported local results, not assistant-executed validation. The lifecycle integration test exposes the actual worker PID and independently retains A's process handle; its injected SessionFactory asserts that A's handle is signaled before B's worker session is constructed. WindowsNamedPipe keeps pending OVERLAPPED, event, pipe handle, and I/O buffer in stable heap-owned storage, checks the final event wait, and fails closed/retains storage when completion is unconfirmed. The Project Owner reports successful all-target Debug and Release Builds and focused CTest 3/3 in each configuration for these final regression tests on source commit `b02ee21fbb3c7d57eb1c3d282cf473ca3efcec97`; ENG-R26-PI is now Completed. This is owner-reported local validation, not assistant-run validation or hosted CI. A permanently unconfirmed I/O wait intentionally quarantines the allocation and handles for process lifetime rather than risking use-after-free. Clean-machine package acceptance remains open. See backlog ENG-R26-PI and docs 01 Section 77, 02 Section 31, 07 Section 30, 10 Section 26.71, and 17 Section 18.28.
- 2026-12-03 Release retest and consolidated owner acceptance: the Release CTest 41/41 and integration 6/6 results remain owner-reported evidence; the two earlier 39/41 failures were not reproduced, but their root cause remains unknown, no production fix is established, and Page Heap was not run. The subsequent full all-target Debug and Release Builds both exited 0, with `ROD_ENABLE_RELEASE_DIAGNOSTIC_SYMBOLS=ON` for Release. The standalone Release package launched successfully; the owner reports normal rendering/responsiveness/close and successful Recorded, Webcam, and Direct GUI workflows. These do not qualify backend cancellation, source-switch retirement ordering, clean-machine deployment, or the remaining process-fault cases. See documents 01 Section 71, 07 Section 26, 10 Section 26.65, and 17 Section 18.22.
- ENG-R22 remains open for backend Open/Read/Seek/Close/Flush cancellation and maximum-blocking qualification plus owner-run backend/device evidence. The ENG-R18 GUI lifecycle matrix is closed; process isolation and successful GUI workflows do not themselves prove bounded backend lifecycle.
- ENG-R28 source-session provenance is implemented and the owner-approved requirement is explicit: only Webcam receives the new manual four-corner planar perspective rectification; Direct and Recorded bypass that operation; all three sources must emit the same source-neutral `adaptor::NormalizedFrame` contract with provenance metadata. The existing CoordinateTransformV2 maps points only; pixel warping, manual calibration UI, output-size policy, source-geometry revisions, client/window/desktop transform stages, composition, stale-result rejection, and real-device validation remain open.
- AUTO-R07 / AUTO-R20: `develop` HEAD is `0fc66e7799068cf20ce24fed51df18dce25b4437`. The three manual Windows workflows are now separated: `automation-ci.yml` (PowerShell fixtures), `windows-dependencies.yml` (vcpkg manifest/cache preparation), and `windows-ci.yml` (application Configure, Debug/Release Build/CTest, reports, and Release package). Current application run #696 (`47437809847`) targets this exact HEAD and was `in_progress` when checked on 2026-12-05. Job `145407366242`: steps 1–7 completed successfully, including cache restore/report and vcpkg baseline synchronization; step 8 (application Configure/Debug/Release Build and CTest) is in progress; report collection and both artifact uploads are pending. The cache restore step completed, but exact-hit versus prefix-hit/miss is not established without inspecting its output/log. Run #695 (`47415772710`) on `8efef236` remains a historical failure: Configure and Debug Build passed, then Debug CTest failed 42/43 at `DirectCaptureWindowsIntegrationTests` during rapid resize; the timer-driven fixture correction is included in `689c694`. Run #696 covers that later current HEAD. It does not execute the separate Automation Tests or Dependency Cache Preparation workflows. Do not dispatch another workflow while #696 is active; any later dispatch requires explicit owner authorization. Hosted report/artifact and clean-machine package acceptance remain open.
- All active task statuses, optional work, and approval gates are maintained only in `doc/DEVELOPMENT-BACKLOG.txt`. Do not copy its checklist into this file.

## 8. Security and historical audit carry-forward

A read-only repository security audit was recorded on 2026-11-24. The following findings are retained as **historical static cautions**, not as claims that the same defect is present or has been fixed at the current commit. Re-check the exact current source/configuration before acting on them.

- **Branch governance:** the current GitHub branch response for `develop` reports `protected=false` and `protection.enabled=false`. Do not assume server-enforced reviews, required CI checks, or force-push protection. Detailed ruleset/security-setting visibility was not established.
- **Untrusted image resource limits:** the audit found `TemplateImageLoader` using full-file `QFile::readAll()` with no application-level file-byte, decoded width/height, or total-pixel limit before `cv::imdecode`. If this remains true, unusually large or decompression-heavy images can consume excessive memory/CPU. Verify current source before accepting arbitrary image inputs.
- **Local source-snapshot exposure:** the audit found recursive source-snapshot copying that might include ignored/untracked local files because the copy path did not enforce `.gitignore` or a strict tracked-file allowlist. Never place secrets in source directories; verify current snapshot behavior before use.
- **Workflow credential and supply-chain posture:** the audit noted checkout credential persistence was not explicitly disabled and Actions were referenced by mutable version tags rather than immutable SHAs. Re-check the current workflow; any change requires the applicable owner authorization.
- **Report/log disclosure:** automation reports and logs may contain absolute paths, repository metadata, command output, and failure details. Treat uploaded logs as potentially sensitive; review artifact retention and access before sharing.
- **Secret scanning and alerts:** the historical pattern scan covered only 14 high-risk files and was not a full repository/history scan. Live Dependabot, secret-scanning, code-scanning, push-protection, and related alert/settings state was not established. Absence of a finding in that limited scan is not evidence that the repository/history is clean.

These cautions do not authorize security-setting changes, workflow changes, dependency changes, CI runs, or additional cloud spend. Keep additional cloud spend at $0 and follow the validation/approval gates above. The dated audit also contained historical Actions-run and billing statistics; they are not current quota, billing, or service-state evidence and are intentionally not repeated here.

## 9. Evidence and stop conditions

Use the evidence labels in `ROLES-CATALOG.txt` (section `6. EVIDENCE AND STATUS DISCIPLINE`): current source verified, test defined, automated test executed, manual validation reported, CI verified, design accepted, proposed/roadmap, static finding, and unknown/not established.

Stop and ask the Project Owner when scope, permissions, product intent, architecture approval, source baseline, acceptance, or required validation is unclear. Never infer approval from silence, a commit, a passing test, or a roadmap entry.

---

End of repository instructions.

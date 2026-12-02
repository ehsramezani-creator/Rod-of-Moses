# Rod-of-Moses — Repository Entry Point and Agent Instructions

**This is the single mandatory starting document for every new project session.** Read it first. It provides the repository-wide operating boundary and routes work to canonical project documents. Do not use root `rmf.txt` as a second handoff or instruction source.

## 1. Authority and precedence

1. The Project Owner's latest explicit instruction controls task intent, scope, approvals, and acceptance.
2. This `AGENTS.md` is the single repository entry point and central navigation document.
3. Root `temp.txt` contains six permanent operating rules and a dated, concise automation handoff. Read it after this file; preserve all six rules verbatim and never weaken or contradict them. `doc/DEVELOPMENT-BACKLOG.txt` remains the sole canonical development-task register.
4. The canonical topic documents under `doc/` govern their respective technical subjects (see the map below).
5. `roles/README.txt` and the selected role files define expertise and responsibilities, not repository permissions.
6. Root `rmf.txt` is retained only as a compatibility pointer to this file. It is not a handoff, status register, index, or instruction source.

If instructions conflict, follow the higher-authority source and stop for the Project Owner when the conflict affects scope, permissions, product intent, or acceptance.

## 2. Current repository operating boundary

- **Current write scope:** `develop` is the sole authorized write branch. The Project Owner has authorized task-scoped changes to application source code, modules, automation, and documentation on `develop`; keep every change within the active task and its acceptance criteria. `hardstone` and `master` remain read-only. GitHub's branch listing no longer includes `auto` as of 2026-11-28. Do not recreate it; leave any residual local ref untouched unless the Project Owner directs otherwise.
- **Source changes:** task-scoped application source/module changes are authorized on `develop` by the Project Owner's current direction. Keep changes within the active backlog item and its acceptance criteria. Material architecture/public-contract decisions, dependencies, settings, and unrelated work remain approval-gated; this authorization does not grant validation permission.
- **Automation:** automation implementation and its integration are carried on `develop`. Owner direction on 2026-12-01 authorizes correcting the LDM source snapshot, adding automation fixture coverage to the Windows workflow, and one bounded `windows-latest` GitHub Actions validation cycle on the now-public repository, including corrective reruns needed to resolve defects discovered within that same cycle. Use only standard public GitHub-hosted runners; larger runners, paid fallback, quota/spend changes, account/security-setting changes, and further CI runs remain separately gated. Keep additional cloud spend at $0. This does not authorize GUI/hardware or clean-machine package acceptance. AI-tool adoption, installation, model download, account connection, and pilot remain deferred unless the Project Owner makes a new explicit decision.
- **Cost:** additional cloud spend must remain $0. Do not enable paid usage, increase quotas/spending limits, or trigger paid fallback.
- **Validation:** do not run builds, tests, GUI/hardware checks, package validation, or CI unless the Project Owner explicitly requests it.
- **Security:** never access, request, expose, or commit secrets, credentials, tokens, private keys, or `.env` contents.
- **Preservation:** preserve unrelated files, branches, worktrees, stashes, backups, build trees, package outputs, and snapshots. Do not perform destructive Git/filesystem operations without the applicable explicit authorization.
- Root `rmf.txt` and `temp.txt` are important tracked files and must never be deleted.

## 3. Required workflow

### Before work

1. Read this `AGENTS.md` first, then read root `temp.txt` from `develop` and preserve its six permanent rules.
2. Confirm the exact branch and HEAD; inspect target paths and relevant repository state. Do not rely on an old commit or another branch's inventory.
3. Read `roles/README.txt` and only the role instructions relevant to the task.
4. Read the canonical topic documents relevant to the task. The detailed index is `doc/README-EN.txt`.
5. Define the bounded objective, files in/out of scope, assumptions, approvals, acceptance criteria, and validation boundary. Stop if required approval is missing.

### During work

6. Make the smallest coherent change that satisfies the authorized task. Do not broaden scope or silently convert a proposal into an accepted decision.
7. Distinguish current source facts, static findings, historical evidence, user-reported validation, executed tests, and proposals.
8. Do not run prohibited validation or use tools/permissions beyond the task authorization.
9. If source evidence, ownership, lifecycle, security, or requirements are ambiguous, stop and report the uncertainty.

### At completion

10. Review the exact diff and affected links, indexes, status labels, and language counterparts.
11. Update the owning canonical document and `doc/DEVELOPMENT-BACKLOG.txt` together when task status or source backlinks change. Update this `AGENTS.md` when repository-wide rules, the project entry point, current operating state, or navigation map changes. Keep `rmf.txt` as the minimal pointer only. Preserve the six permanent `temp.txt` rules; its automation handoff is supplementary and does not replace the canonical backlog.
12. Commit every completed change authorized by the current owner direction. Do not leave an authorized completed change uncommitted.
13. Read changed files back from Git and verify the resulting branch HEAD. Do not claim tests/builds/reviews that were not actually performed.
14. After each response, re-read root `temp.txt` from Git as required by its permanent Rule 2.

## 4. Role selection and separation

Start with [`roles/README.txt`](roles/README.txt). Select the smallest role set that covers the task and read each selected role file before assigning it.

- **Technical Lead:** coordinates execution and role selection.
- **Software Architect:** analyzes module boundaries, dependency direction, contracts, lifecycle, and system coherence.
- **Technical Writer:** maintains accurate, navigable, synchronized documentation.
- **Technical Project Manager:** tracks sequence, delivery, blockers, and evidence-based status.
- **Developer Agent:** implements only an explicitly authorized bounded task; it has no default Git-integration authority.
- **Independent Engineering Reviewer:** performs a separate read-only review and reports findings; it does not edit, merge, or approve on the Project Owner's behalf.
- **QA Engineer:** owns test strategy and verification evidence; QA responsibility does not authorize test execution.
- **Automation Engineer:** may inspect/document the paused automation workstream but may not resume it without explicit authorization.

The repository currently has 26 role instruction files. The role catalog and selection matrix are maintained in `roles/README.txt`. One agent may cover compatible roles, but self-review must not be represented as independent review. Role assignment never grants file, branch, tool, test, cloud, or account permissions.

## 5. Canonical document map

Read only the documents relevant to the assigned task. [`doc/README-EN.txt`](doc/README-EN.txt) is the detailed inventory for the current `develop` documentation tree.

| Path | Authority |
|---|---|
| `doc/01-project-status-and-development-history.txt` | Dated project status, completed work, validation history, and remaining work |
| `doc/DEVELOPMENT-BACKLOG.txt` | Sole active register for unfinished development tasks, source backlinks, approval gates, and return-to-source lifecycle |
| `doc/02-current-application-architecture.txt` | Current application modules, contracts, frame flow, and implementation boundaries |
| `doc/03-computer-vision-algorithm-catalog.txt` | CV taxonomy and algorithm input/output specification |
| `doc/04-game-agent-target-architecture.txt` | Target Game Agent architecture; not proof of implementation |
| `doc/05-screen-region-model.txt` | Screen-region concepts and calibration requirements |
| `doc/06-algorithm-management-architecture.txt` | AlgorithmManagement foundation and runtime-integration boundaries |
| `doc/07-build-test-and-deployment-guide.txt` | Build, test, deployment procedures, and dated evidence |
| `doc/08-development-and-git-workflow.txt` | Branch responsibilities, Git workflow, documentation synchronization, and safeguards |
| `doc/09-development-automation-and-ai-tools.txt` | Automation architecture, tool boundaries, current implementation, and validation status |
| `doc/10-technical-decisions-and-open-issues.txt` | Accepted decisions, review findings, open items, and evidence boundaries |
| `doc/11-prioritized-remediation-and-verification-plan-EN.txt` | Dependency-ordered remediation plan; not implementation authorization |
| `doc/12-development-history-archive.txt` | Detailed dated chronology and archived branch-specific snapshots |
| `doc/13-ai-agent-roadmap-EN.txt` | Planning-only Developer/Reviewer roadmap |
| `doc/14-documentation-review-consolidated.txt` | Non-canonical synthesis, subordinate to owning documents |
| `doc/15-historical-repository-tree-map.txt` | Historical tree map; not a current repository inventory |
| `doc/16-visual-algorithm-development-environment-EN.md` | Proposed visual algorithm development environment; planning reference only |
| `doc/17-process-isolation-architecture-EN.md` | Owner-approved capture worker process-isolation architecture and phased acceptance |
| `doc/project-analysis/` | External project research, comparisons, templates, and registry |

## 6. Engineering invariants

- Verify the exact target branch and source before making implementation claims.
- The documented application baseline is modular C++20 / CMake / Qt 6, currently Windows desktop.
- Capture sources are Direct, Recorded, and Webcam; TightVNC is obsolete terminology.
- Preserve the documented boundary: capture sources → FrameCore → Adaptor → AlgorithmConnector/dispatcher → algorithm connector/result presentation.
- Keep `StandardFrame` and `SourceDescriptor` distinct. Keep Adaptor algorithm-agnostic; GUI code presents state and controls rather than owning capture or image processing.
- Do not claim AlgorithmManagement is the single active runtime path without current source evidence.
- Template Matching is not semantic WoW perception or a general autonomous agent.
- Game Agent, World State Model, fusion, planning, and action control are target architecture unless verified in current source.
- Never equate normalized-frame coordinates with screen, desktop, or game-world coordinates. Preserve timestamp, sequence, generation, freshness, uncertainty, and coordinate-space semantics.

## 7. Evidence and stop conditions

Use the evidence labels and rules in `roles/README.txt`: current source verified, test defined, automated test executed, manual validation reported, CI verified, design accepted, proposed/roadmap, static finding, and unknown/not established.

Stop and ask the Project Owner when scope, permissions, product intent, architecture approval, source baseline, or required evidence is unclear. A passing test, role assignment, commit, roadmap entry, or silence is not owner approval.

---

End of repository entry point.

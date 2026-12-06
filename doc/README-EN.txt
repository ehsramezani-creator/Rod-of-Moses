# Rod-of-Moses — Topic Documentation Set

**Status:** Canonical documentation index — cross-document reconciliation updated 2026-11-23  
**Created:** 2026-11-18  
**Branch:** develop  
**Documentation baseline before this audit:** fdbc06c8b4c94f0bd9797b28dc2be221617543ac  
**Historical application source baseline:** hardstone c71a3a0ea2c08f0c136bf80ed1b437a38753ab30

## Current branch policy — 2026-12-06

The repository has two permanent branches and may use task-scoped temporary branches. This policy supersedes earlier dated branch-topology descriptions in this document:

- **'develop' — permanent development branch:** all ongoing project development, integration, and ordinary documentation edits are made here.
- **'master' — permanent stable branch:** it preserves the stable project state. Do not develop, edit files, or make direct commits on 'master'. A stable, reviewed state may be transferred from 'develop' to 'master' only through an explicitly owner-approved promotion.
- **Temporary branches — non-permanent task branches:** when an isolated side-development task or temporary test is useful, create a temporary branch from 'develop'. It is not a third permanent branch. After the task is complete, integrate or record its useful result on 'develop', verify that no needed work remains only on the temporary branch, and then delete that temporary branch. Preserve any temporary branch with unfinished or unintegrated work.

Historical references to 'hardstone', 'auto', 'feature/*', 'promotion/*', or other former branches describe earlier repository states and must remain identifiable as history; they are not current permanent branch roles. References to branches in external repositories are outside this policy.
**Pre-renaming develop baseline:** `a9a175c1d5c60ba754e963e6d36e91812a01e0a6`  
**Scope:** Ten canonical topic documents (01–10), supporting remediation/AI-agent/process-isolation/diagnostics designs (11, 13, 16–18), and historical/supplemental records (12, 14–15), plus the external project-analysis workspace under doc/.

## Purpose

This folder contains ten canonical topic documents and supporting remediation/AI-agent roadmaps, historical records, and research resources. It is the canonical reading and maintenance structure on develop. Eleven original source-document bodies were retired from the develop tree after their durable content was migrated; those paths are historical provenance identifiers, not files containing migration pointers. `doc/15-historical-repository-tree-map.txt` retains a historical directory map and `doc/12-development-history-archive.txt` retains the detailed chronology. The canonical source disposition is in Section 9; current technical decisions and review dispositions are in document 10.

## Reconciliation checkpoint — 2026-11-18

- All ten topic documents are present in this folder and indexed below.
- Documents 01 and 10 were reconciled with the authoritative 2026-11-04 completion checkpoint and later project-status history.
- Document 02 reflects the completed FrameManager/FrameNormalizer responsibility boundary: native input geometry is preserved by FrameManager; profile-driven spatial normalization belongs to FrameNormalizer.
- Document 06 now distinguishes the implemented AlgorithmManagement foundation from its incomplete integration into MainWindow; document 02 records the actual runtime path.
- Document 03 records the runtime-connected experimental Template Matching connector without presenting it as semantic WoW perception.
- Documents 01, 02, 06, 07, and 10 were reconciled against hardstone commit c71a3a0. The source audit identified new open items R-18 through R-21 in document 10.
- The current project-analysis workspace is under `doc/project-analysis/`; the registry references Persian report paths that are not currently present on develop.
- No separate content-source matrix, findout.txt, or dated lifecycle-review report is present in the current develop tree. Source disposition and review status are maintained in this README and document 10.
- These are documentation-only changes on develop. Application code and hardstone were not modified.

The source references `newdoc/doc/<filename>` found in earlier classification material mean the corresponding `doc/<filename>`. They are not additional files or independent sources.

## Remediation integration reconciliation — 2026-11-23

The application/source/tools tree was integrated into develop by merge commit `5315cc1de7c6127b967cb99c762037ca461bb0a3`; develop HEAD at the remediation-integration checkpoint was `69f8a99b3d1ed2bc469bff814a0ce86a691b77da`. The 2026-11-18 documentation-only branch observation is historical and no longer describes the current develop tree. Documents 01–03, 06–11, the historical architecture map, and this README were reconciled with the remediation implementation evidence and current open/partial dispositions. The current implementation/test evidence is carried from the feature branch; no tests were rerun during this documentation update.

R-20, R-23, R-24, R-25, R-29, and R-30 are recorded as implemented/closed at the stated evidence boundary; R-26 is implemented with the non-cooperative shutdown limitation; R-18, R-21, and R-27 remain partially open for acceptance; R-19, R-22, and R-28 remain open. See document 10 Section 20 and document 11 Section 15.

## Document index

1. [Project status and development history](01-project-status-and-development-history.txt)
2. [Current application architecture](02-current-application-architecture.txt)
3. [Computer-vision algorithm catalog](03-computer-vision-algorithm-catalog.txt)
4. [Game Agent target architecture](04-game-agent-target-architecture.txt)
5. [Screen-region model](05-screen-region-model.txt)
6. [Algorithm management architecture](06-algorithm-management-architecture.txt)
7. [Build, test, and deployment guide](07-build-test-and-deployment-guide.txt)
8. [Development and Git workflow](08-development-and-git-workflow.txt)
9. [Development automation and AI tools](09-development-automation-and-ai-tools.txt)
10. [Technical decisions and open issues](10-technical-decisions-and-open-issues.txt)

## Supporting plans and roadmaps

- [Central development backlog](DEVELOPMENT-BACKLOG.txt) — sole active register for unfinished development work, source-document backlinks, approval gates, and completion/return lifecycle.
- [Prioritized remediation and verification plan](11-prioritized-remediation-and-verification-plan-EN.txt) — supporting plan for findings R-18 through R-30; planning artifact, not independent implementation authorization.\n- [Visual Algorithm Development Environment (VADE)](16-visual-algorithm-development-environment-EN.md) — proposed visual algorithm graph/editor architecture; planning reference only.\n- [Process Isolation Architecture](17-process-isolation-architecture-EN.md) — owner-approved phased design for supervised capture-source worker processes; implementation and validation status are tracked in the central backlog.
- [Worker Diagnostics Design](18-worker-diagnostics-design-EN.md) — proposed common parent/worker diagnostics contract for ENG-R22 DS-01; design prepared, source/protocol implementation requires explicit owner approval.
- [AI-assisted development agent roadmap](13-ai-agent-roadmap-EN.txt) — planning-only operating model for possible future AI-assisted development.

- [Consolidated documentation review](14-documentation-review-consolidated.txt) — supplemental synthesis, subordinate to canonical documents.
- [Historical repository tree map](15-historical-repository-tree-map.txt) — historical snapshot tied to its cited commit.

## Reading rules

- A topic document may cite several source files. Overlap is intentional; duplicated full explanations should have one canonical home.
- Project-specific statements must be supported by the source documents, commit history, or explicit user confirmation. External references are engineering guidance, not evidence that a feature exists in this repository.
- Preserve dates, commit identifiers, test configuration, and the difference between automated tests and user-reported manual checks.
- Use these status labels consistently: **Current / documented**, **Accepted**, **Agreed / pending**, **Proposed**, **Completed / evidenced**, **Historical**, **Superseded**, and **Needs reconciliation**.
- A design diagram or roadmap is not proof of implementation.
- When a newer dated record conflicts with an older status, retain the older entry as history and identify the newer record that supersedes it.
- Eleven historical source-document bodies have been retired from the develop tree; use Section 9 to distinguish absent provenance paths from the two retained historical records.
- Root `AGENTS.md` is the single mandatory repository entry point, durable operating-rule source, and central navigation document. The former root `rmf.txt` and `temp.txt` contents were consolidated into `AGENTS.md` and canonical documents, then the two root files were retired on 2026-12-03. `doc/DEVELOPMENT-BACKLOG.txt` is the sole active task register. Durable status, history, decisions, and backlogs belong in their owning canonical documents.
- Root `ROLES-CATALOG.txt` is the canonical consolidated role catalog. It contains the complete contents of all 27 former `roles/` text files, preserving each original relative path and source blob SHA. The original `roles/` directory was retired after read-back verification on 2026-12-03.
- `project-analysis/` and WoW_CV_Project_Registry.csv are part of the current documentation set and are indexed below.

## Current file inventory on develop

### Canonical topic and supporting documents
- `ROLES-CATALOG.txt` (complete consolidated role catalog)
- `doc/README-EN.txt`
- `doc/DEVELOPMENT-BACKLOG.txt`
- `doc/01-project-status-and-development-history.txt`
- `doc/02-current-application-architecture.txt`
- `doc/03-computer-vision-algorithm-catalog.txt`
- `doc/04-game-agent-target-architecture.txt`
- `doc/05-screen-region-model.txt`
- `doc/06-algorithm-management-architecture.txt`
- `doc/07-build-test-and-deployment-guide.txt`
- `doc/08-development-and-git-workflow.txt`
- `doc/09-development-automation-and-ai-tools.txt`
- `doc/10-technical-decisions-and-open-issues.txt`
- `doc/11-prioritized-remediation-and-verification-plan-EN.txt` (supporting remediation plan)
- `doc/12-development-history-archive.txt` (detailed chronology)
- `doc/13-ai-agent-roadmap-EN.txt` (planning-only AI-agent roadmap)
- `doc/14-documentation-review-consolidated.txt` (supplemental synthesis)
- `doc/15-historical-repository-tree-map.txt` (historical directory map)\n- `doc/16-visual-algorithm-development-environment-EN.md` (proposed visual algorithm development environment)\n- `doc/17-process-isolation-architecture-EN.md` (owner-approved capture worker process architecture)
- `doc/18-worker-diagnostics-design-EN.md` (ENG-R22 DS-01 common worker diagnostics proposal; implementation approval pending)

### Supplemental cross-document synthesis
- `doc/14-documentation-review-consolidated.txt` — non-canonical synthesis of the topic documents. It is subordinate to the owning documents and must be reconciled after changes to canonical sources.

### External project-analysis workspace
- `doc/project-analysis/_template.txt`
- `doc/project-analysis/project-comparison.txt`
- `doc/project-analysis/wow-bot.txt`
- `doc/project-analysis/wow_bot.txt`
- `doc/project-analysis/WoW_CV_Project_Registry.csv`

The two Persian report paths listed in the registry are not currently present in the develop tree. Do not present them as available files until they are created and verified.

The original 13 source paths are retained only as provenance in Section 9; eleven retired source bodies are absent from the current tree. No separate content-source-matrix file is present.

## External research policy

External sources listed in individual documents were consulted on 2026-11-18. They provide general technical guidance only. The repository's actual code, test evidence, dated decisions, and user approvals remain authoritative for project status and implementation choices.


## Current retirement disposition — 2026-11-18

- **11 retired source bodies (absent from develop):** GitHubActions, adm, algorithm-management-architecture, algorithms, ap, build, decisions, dev, nextstep, opencode, and screen-regions.
- **Historical map retained:** `doc/15-historical-repository-tree-map.txt` (original source identity: `doc/architecture.txt`).
- **Full chronology retained:** `doc/12-development-history-archive.txt` (original source identity: `doc/history.txt`).
- **Review crosswalk:** `doc/10-technical-decisions-and-open-issues.txt`, Sections 14–19.

The historical path inventory in `doc/15-historical-repository-tree-map.txt` was compared against the hardstone source tree, not the documentation-only develop tree. The develop/hardstone topology described here is a historical audit context; the Project Owner resolved the current branch policy on 2026-12-06 as documented at the beginning of this README and in root AGENTS.md. The user-reported source-session manual checks remain valid for the scenarios tested, but a later static review found a distinct deactivate/change/reactivate generation risk (R-18). See documents 01, 02, 07, and 10.


## 9. Original-source disposition and retirement acceptance

This table is the canonical per-file disposition record for the 13 original source documents. The original paths remain useful as provenance identifiers; they are not all active instruction sources.

| Original source | Canonical destination(s) | Current disposition |
|---|---|---|
| `doc/GitHubActions.txt` | Topics 01, 08, 09 | Dated CI/security/workflow history migrated; original body is retired from the current develop tree. R-07 evidence remains open in Topics 09–10. |
| `doc/adm.txt` | Topics 07, 09 | Automation roadmap, local/cloud split, safety principles, priorities and operating workflow migrated; original body is retired from the current develop tree. |
| `doc/algorithm-management-architecture.txt` | Topics 06 and 02 | Proposed management architecture and its boundary from current application modules migrated; original body is retired from the current develop tree. |
| `doc/algorithms.txt` | Topic 03 | CV taxonomy and per-algorithm category/input/output specification migrated; original body is retired from the current develop tree. |
| `doc/ap.txt` | Topics 03, 04, 05; `doc/project-analysis/` | Game Agent discussion, comparative-game research, source links, and screen-region relationships migrated or linked; original body is retired from the current develop tree. Research links remain historical leads, not independently revalidated claims. |
| `doc/architecture.txt` | Topics 02–06 | Current architecture narrative and duplicated taxonomy migrated. The historical 79-path repository-tree snapshot is retained at `doc/15-historical-repository-tree-map.txt`; it is not a current complete inventory. |
| `doc/build.txt` | Topics 07 and 01 | Toolchain snapshot, safe preflight, build/test/deployment procedures, dated results and manual checklist migrated; original body is retired from the current develop tree. Recheck the environment before executing historical commands. |
| `doc/decisions.txt` | Topics 02, 03, 08, 10 | Durable architecture decisions and superseded working-rule material reconciled; original body is retired from the current develop tree. |
| `doc/dev.txt` | Topics 08 and 09 | Durable Git/development workflow and safety rules migrated; original body is retired from the current develop tree. |
| `doc/history.txt` | Topics 01 and 10; cross-references in Topics 02, 07–09 | Detailed chronology remains at `doc/12-development-history-archive.txt`. Sections 16 (temporary checklist protocol), 18 (branch workflow), and 19 (project status summary) were replaced with migration pointers after their durable content was confirmed in canonical topics. Unique dated evidence, commands, test inventories, manual observations, failure reproductions and deployment details remain. |
| `doc/nextstep.txt` | Topics 08 and 09 | One-logical-change rule, validation/failure isolation, user-computer boundary and completion criteria migrated; original body is retired from the current develop tree. |
| `doc/opencode.txt` | Topics 09 and 08 | Model-independent AI policy, permission boundaries, and historical tooling experiment reconciled; original body is retired from the current develop tree. Current adoption remains an owner decision. |
| `doc/screen-regions.txt` | Topics 05, 03 and 04 | Fixed/dynamic definitions, region attributes, examples, CV/skill relationships, limits and validation procedure migrated; original body is retired from the current develop tree. |

### Review method and retirement acceptance

- Review each source against current code/tests, dated Git history, or an explicit owner decision before treating statements as current.
- Retire a source body only when every durable fact, decision, requirement, example and caveat has a canonical destination.
- Preserve dates, commit identifiers, test configurations, test inventories, and the distinction between automated evidence and user-reported manual checks.
- Label unverified or code-dependent claims as historical/checkpoint-specific rather than promoting them to current truth.
- Retain unique historical evidence and research provenance; do not delete it merely because a summary exists.
- Keep the README source-disposition table and topic cross-references aligned when paths or document responsibilities change.

The 13-source disposition is complete: eleven original bodies are absent from develop, `doc/15-historical-repository-tree-map.txt` retains its historical tree map, and `doc/12-development-history-archive.txt` retains the detailed chronology. Source-to-destination ownership is documented in this table and in the topic documents; no separate 22-concept matrix file is present. The current review crosswalk and open-item register are in document 10, Sections 14–19.


## 10. Supplemental automation-report migration — 2026-11-19

The supplemental automation report has been fully distributed and retired. Its dated implementation and validation chronology is in `doc/01-project-status-and-development-history.txt`, Section 12; Git and branch workflow rules are in `doc/08-development-and-git-workflow.txt`; automation architecture, lifecycle policy, CI/LDM technical analysis, and historical technical reconciliations are in `doc/09-development-automation-and-ai-tools.txt`; and the detailed current automation backlog is in `doc/10-technical-decisions-and-open-issues.txt`, Section 18. These documents are the canonical sources; there is no separate supplemental report.


## 11. Prioritized remediation and verification plan — 2026-11-19

`doc/11-prioritized-remediation-and-verification-plan-EN.txt` converts findings R-18 through R-30 into a dependency-ordered engineering plan, with implementation tasks, acceptance criteria, a cross-phase verification matrix, and a definition of done. It is a planning artifact, not authorization to change application code. Its first recommended implementation batch is R-20, R-18/R-29, R-23, R-30, and R-25. That plan's original application-code review baseline is the stated historical `hardstone` commit; current source review and all canonical plan maintenance use `develop`.


## 12. Documentation maintenance checkpoint — 2026-11-20

- The ten canonical topic documents are 01–10. Document 11 is a supporting, dependency-ordered remediation plan for R-18 through R-30; it is not an eleventh topic specification.
- `doc/14-documentation-review-consolidated.txt` is retained as a non-canonical cross-document synthesis. Its summaries must follow the canonical documents; it must not become a competing status or decision register.
- Root `AGENTS.md` contains the durable operating rules and repository navigation. All unfinished development tasks are tracked in `doc/DEVELOPMENT-BACKLOG.txt`, which links each task to its source and return destination.
- The current R-18 through R-30 static findings are recorded in document 10, Section 19; their dependency order and acceptance criteria are in document 11. Static findings and planned remediation must not be described as runtime-reproduced or completed without new evidence.


## Repository entry point and document ownership

- Start every project session with root `AGENTS.md`. It is the single mandatory repository entry point and defines the common operating boundary and navigation.
- Read root `AGENTS.md` as the sole repository-wide instruction source. Read `doc/DEVELOPMENT-BACKLOG.txt` for the sole active development-task register.
- No separate root handoff or temporary checklist is maintained. Use the canonical document map in `AGENTS.md` and this README.
- This README is the detailed document inventory for the current branch. Verify the actual tree before assuming that a path exists on another branch.
- Durable project status and dated validation evidence belong in document 01; technical architecture in documents 02–06; build/test/deployment guidance in document 07; Git workflow in document 08; automation in document 09; decisions/open issues in document 10; remediation sequencing in document 11; and detailed dated records in document 12.

## Bilingual document and filename protocol

For documents intended to be bilingual:

1. Maintain two separate, complete files; do not combine English and Persian in one file.
2. Use the canonical base filename for English (for example, `analysis.txt`).
3. Use the same filename stem with `-FA` immediately before the extension for Persian (for example, `analysis-FA.txt`).
4. Keep section order, headings, tables, evidence, status, and conclusions equivalent. Translation may adapt phrasing but must not add or omit technical findings.
5. Create both language files in the same work item. When either version changes, review and synchronize its counterpart.
6. For project-analysis reports, use the standard report structure and keep the registry paths for the English and Persian reports separately.
7. Preserve established names; do not rename unrelated documents. Normalize legacy Persian filenames only when those documents are intentionally updated.
8. Keep code identifiers, API names, paths, commands, URLs, and exact technical values unchanged between translations. Record reviewed repository, branch, commit SHA, and review date in both versions.

## External-project research workflow and evidence standard

For a session researching or comparing external projects:

1. Read this README and `doc/project-analysis/project-comparison.txt` to identify the most relevant project/capability.
2. Read the selected project's detailed report and verify its recorded repository, branch, exact commit, and review date. Do not assume the external repository is unchanged.
3. Define the research question and scope before inspecting the project.
4. Evaluate **Game Skills** separately from **Computer Vision algorithms and other information sources**. Identify which game-control skills are actually implemented, which visual methods extract information, and which non-visual sources (for example, Addons or SavedVariables) are used. Do not classify every information source as Computer Vision.
5. Inspect code and available model/data artifacts where possible; do not infer implementation from a README alone. Mark unverified behavior, missing weights/datasets, licensing, test limitations, platform compatibility, and reproducibility explicitly.
6. Create/update the project's English and Persian report pair using the shared filename stem and `-FA` suffix. Update `WoW_CV_Project_Registry.csv` and both comparison-language files together; preserve previous findings and do not duplicate full reports in the comparison table.
7. Keep the comparison table as navigation and cross-project synthesis; detailed evidence belongs in the project-specific reports.

**Current inventory caveat:** the current develop tree contains the English template, English comparison, two English project reports, and the CSV registry listed above. The Persian counterparts referenced by the registry, including a Persian template/comparison, are not currently present in this branch. Do not describe them as available until created and verified.


## Phase 2C implementation reconciliation — 2026-12-03

The current implementation and remaining validation/fault-injection boundaries are recorded in the central backlog GH-04 through GH-07 and synchronized in documents 01, 02, 10, 12, 14, and 17. GH-01 through GH-03 are implemented; GH-04 remains in progress; GH-05 documentation reconciliation is complete; GH-06 Windows off-GUI scheduling source work is committed while ENG-R22 backend lifecycle qualification remains open; and GH-07 source-session provenance is implemented while source geometry and transform composition remain open. Do not infer Windows Build/CTest/GUI/hardware validation from source or test definitions.

## 24. ENG-R26-PI validation closeout — 2026-12-03

The Project Owner reports successful full all-target Debug and Release Builds and focused CTest results of 3/3 in each configuration for the final PID-ordering and pending named-pipe I/O lifetime regression tests (six successful focused test executions total). ENG-R26-PI is recorded **Completed**. This is owner-reported local Windows evidence, not assistant-run validation or hosted CI. The focused tests do not represent a rerun of the full CTest suite. Canonical evidence is in documents 01 Section 77, 02 Section 31, 07 Section 30, 10 Section 26.71, 12 Section 31, 14 Section 24, and 17 Section 18.28; the central backlog remains the sole active task register. ENG-R22, ENG-R21, ENG-R28, and clean-machine package acceptance remain separate open work.

## Repository-wide local working-copy path rule (effective 2026-12-04)

The Project Owner has designated exactly one authorized local working-copy root on the owner's computer:

\`C:\Users\ehsra\Documents\GitHub\Rod-of-Moses\`

All manual project work, source edits, repository-local documentation edits, Git operations, and local project commands that operate on the working copy must target this exact repository root (or paths beneath it). Do not use another clone, copied source tree, alternate checkout, Git worktree, mirror, or external directory as a project working root or editable source of truth. Do not manually edit generated copies or build-tree source snapshots.

This is a repository-wide operating constraint, not a statement that the assistant can inspect or control the owner's computer. The path is the required local location; it does not authorize moving, copying, deleting, or recreating any local files. If the repository is absent from this exact path, stop and ask the Project Owner rather than silently using or creating an alternate location.

Tool-managed build directories, caches, logs, reports, and generated source snapshots outside the repository root are not alternate working copies only when they are produced by the project's documented automation, remain generated artifacts, and are not manually edited or treated as the source of truth. Any command or automation that selects a repository root must verify this exact path before operating.

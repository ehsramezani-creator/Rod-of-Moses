# Rod-of-Moses — Agent Instructions

> **mini branch profile:** This branch intentionally excludes test source files, test-only helpers, CTest registration, and test-execution workflows. Test-related statements retained elsewhere are historical records or general engineering policy; they do not describe active test assets in `mini`.

> **Document type:** Repository operating instructions  
> **Scope:** The `mini` branch  
> **Encoding:** UTF-8  
> **Format:** Markdown  
> **Last reviewed:** 2026-12-25

## 1. Purpose

This file is the entry point for AI agents and contributors working in this branch. It explains the branch's current purpose, repository layout, documentation rules, working procedure, and safety boundaries.

Read this file before starting work. Then read [`roles-catalog.txt`](roles-catalog.txt) and select the smallest role set that covers the task. Role descriptions define responsibilities and expertise; they do not grant permissions.

## 2. Authority and precedence

Apply instructions in this order:

1. The Project Owner's latest explicit instruction determines the requested task, scope, and acceptance criteria.
2. The current contents and commit history of the target branch are the source of truth for what exists in this branch.
3. This file defines the branch-specific working rules.
4. [`roles-catalog.txt`](roles-catalog.txt) defines role responsibilities.
5. [`documents/stages.md`](documents/stages.md) describes the stage structure and its intended boundaries.

If instructions conflict in a way that affects permissions, scope, architecture, or acceptance, stop and ask the Project Owner. Do not silently resolve material conflicts.

## 3. Branch context

- The branch being organized here is `mini`.
- All repository modifications for the current work are restricted to `mini`. Other branches, including `develop`, `v3.1`, and `master`, are read-only unless the Project Owner gives a separate, explicit instruction.
- Do not infer permissions or branch policy from archived role text copied from other branches.
- Do not merge, promote, rebase, reset, force-push, rewrite history, or change branch topology without the Project Owner's explicit authorization.
- Do not make changes to any other branch as part of work scoped to `mini`.

## 4. Current repository structure

The intended top-level structure is:

```text
mini/
├── .gitignore
├── agents.md
├── changelog.txt
├── roles-catalog.txt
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
├── comfile/
│   ├── common-module-code/
│   │   └── frame-core/
│   └── common-module-lib/
├── gui/
│   ├── s01-inputsource/
│   │   ├── a-webcam/
│   │   ├── a-recorded/
│   │   ├── a-direct/
│   │   └── b-sourcecoordinator/
│   └── s02-adaptor/
│       └── a-adaptor/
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
```

This tree is a concise map, not an exhaustive inventory. Stage implementation remains under `stages/`; adjacent-stage public contracts are under `contracts/`; root application composition and the runtime bridge are under `app/`; this branch contains no test-source tree or registered CTest targets; reusable project code and third-party libraries are grouped under `comfile/`; presentation files are under `gui/`. S01→S02 and S02→S03 runtime paths are present in source. Build/test status must be established from commit-specific CI or an explicitly executed local check; source presence and CMake test registration alone do not prove a passing build or test run. `documents/source-migration-s01-s02.md` is a historical record of the initial copy pass, not the current integration status.

## 5. Repository layout and ownership

### 5.1 `stages/`

Contains work organized by the eight project stages. Each stage directory owns material whose primary responsibility belongs to that stage.

Read [`documents/stages.md`](documents/stages.md) before adding, moving, or redefining stage content.

### 5.2 `documents/`

Contains repository-level documentation that explains the project structure, shared rules, cross-stage decisions, and other material that does not belong exclusively to one stage.

A document that defines the responsibilities or boundaries of multiple stages belongs here. Stage-specific implementation notes and contracts belong in the corresponding stage directory, unless a shared canonical document is explicitly designated.

### 5.3 `comfile/`

Contains the two shared-resource directories: `common-module-code/` for project-authored reusable code and `common-module-lib/` for third-party libraries. It is an organizational container, not a stage.

### 5.4 `gui/`

Contains GUI and visual-presentation source files, grouped by the stage and module they present. It is not a stage and does not change module ownership. GUI code should present state and forward user actions to the owning module; capture and processing responsibilities must remain in their owning modules. Some copied legacy entry points still combine presentation with operational logic and are marked for later separation in `documents/gui-organization.md`.

### 5.5 Root instruction and history files

- `agents.md`: operating instructions for agents and contributors.
- `roles-catalog.txt`: role definitions and responsibilities.
- `changelog.txt`: concise, dated record of meaningful repository changes.
- `.gitignore`: Git ignore rules.

Do not create duplicate instruction files or competing canonical documents without the Project Owner's approval.

## 6. Naming and document format

1. Use lowercase English letters for all new file and directory names.
2. Use hyphens (`-`) between words. Keep stage numbers and their `sNN-` prefixes consistent.
3. Use `.md` for human-readable documentation, policies, architecture descriptions, and agent instructions.
4. Use `.txt` only when plain text is materially more suitable or when preserving an established format such as `roles-catalog.txt`.
5. Encode text files as UTF-8. Prefer LF line endings.
6. Use Markdown headings in hierarchical order, descriptive lists, tables where they improve comparison, and fenced code blocks for literal paths or examples.
7. Use relative links for files inside this branch. Verify every linked path before committing.
8. Keep documents focused. Do not copy the same authoritative rules into multiple files; link to the canonical document instead.
9. Preserve exact code identifiers, API names, commands, and paths when documenting them.

## 7. Stage boundaries and dependencies

- The eight stages and their intended responsibilities are defined in [`documents/stages.md`](documents/stages.md).
- Place each new item in the stage that owns its primary responsibility.
- Define cross-stage interaction through explicit inputs, outputs, and contracts rather than hidden assumptions or duplicated ownership.
- Treat the stage sequence as a conceptual information flow, not proof that the eventual runtime must be a single linear pipeline.
- Keep shared policies and cross-stage decisions in `documents/`.
- Changes to stage boundaries, shared contracts, or dependency direction require a documented rationale and explicit Project Owner approval before implementation.

## 8. Required workflow for each task

### Before editing

1. Read this file and the relevant role definitions in `roles-catalog.txt`.
2. Inspect the exact target-branch HEAD, tree, and files involved. Do not rely on an earlier conversation summary when current Git evidence is available.
3. Read the relevant stage guide and existing documents.
4. State the task objective, affected paths, out-of-scope areas, acceptance criteria, and validation limits.
5. Distinguish implemented facts, verified behavior, approved design, proposals, and unknowns.

### While editing

6. Make the smallest coherent change set that satisfies the task.
7. Preserve unrelated files and directories.
8. Check all affected links, names, references, and cross-document consistency.
9. Do not invent implementation details, contracts, test results, or project decisions.
10. Stop and ask the Project Owner when a required product, architecture, permission, or acceptance decision is missing.

### At completion

11. Review the complete change set and verify the resulting tree.
12. Commit every authorized completed repository change.
13. Read the changed files back from Git and verify the resulting branch HEAD.
14. Report changed paths, commit SHA, checks actually performed, checks not performed, and unresolved issues.
15. A commit or static inspection is not equivalent to a successful test, independent review, or Project Owner acceptance.

## 9. Evidence and status language

Use precise status descriptions:

- **Implemented:** implementation exists in the inspected target-branch source.
- **Verified:** a stated check was actually performed and its evidence is available.
- **Designed:** a design is documented; this does not imply implementation.
- **Proposed:** a possible future direction, not an approved commitment.
- **Not verified:** available evidence is insufficient to confirm the claim.
- **Not implemented:** the inspected branch does not contain the claimed implementation.

Always identify the relevant commit when making claims about repository state. Never report a test, build, CI run, GUI check, hardware check, or independent review unless it was actually performed.

## 10. Safety and permission boundaries

- Follow the Project Owner's explicit task scope. A request to edit documentation does not authorize unrelated source, dependency, account, workflow, or settings changes.
- Do not run builds, tests, application launches, hardware checks, or CI workflows unless the Project Owner explicitly authorizes the relevant validation.
- Do not access, request, expose, or commit secrets, credentials, tokens, private keys, or environment files containing secrets.
- Do not delete existing content unless deletion is explicitly included in the current task.
- Do not treat empty placeholder files such as `.gitkeep` as implemented functionality.
- Do not claim access to or control over the Project Owner's local computer unless an available tool has actually provided that access.
- When a requested change would violate a higher-authority repository rule, explain the conflict and request direction instead of bypassing it.

## 11. Completion checklist

Before declaring a task complete, confirm:

- [ ] The task stayed within the authorized branch and scope.
- [ ] The correct role responsibilities were applied.
- [ ] All new paths follow lowercase naming.
- [ ] Markdown links and referenced paths resolve in the target branch.
- [ ] Stage ownership and cross-stage boundaries remain clear.
- [ ] Claims are labeled according to the evidence actually available.
- [ ] The changes are committed and read back from Git.
- [ ] The final report identifies the commit and any checks not performed.

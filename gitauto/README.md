# Git Automation Assets

**Branch:** `mini`  
**Last reviewed:** 2026-12-25

This directory contains two kinds of material that must not be confused:

1. **Reference material** copied from the `develop` automation implementation.
2. **The active mini workflow**, located at `.github/workflows/mini-windows-build.yml` (outside this directory).

Files under `gitauto/workflows-reference/` are examples and historical reference only. GitHub Actions discovers active workflow definitions from `.github/workflows/`; files in this reference directory do not run.

## Contents

```text
gitauto/
├── README.md
├── tools/
│   ├── rod-dev.ps1
│   ├── rod-build.ps1
│   ├── automation-report.ps1
│   ├── automation-settings.ps1
│   └── automation.settings.json
└── workflows-reference/
    ├── automation-ci.yml
    ├── windows-dependencies.yml
    ├── windows-ci.yml
    └── dependabot.yml
```

## Active automation on mini

The active workflow is:

- `.github/workflows/mini-windows-build.yml`

It is scoped to branch `mini` and has three principal responsibilities:

1. **Repository validation on Ubuntu:** enforce the branch scope; validate tracked files and JSON; parse tracked YAML; and reject test-source paths or CTest registration.
2. **Windows environment and dependency preparation:** parse tracked PowerShell files, inspect the runner toolchain and vcpkg manifest, fingerprint the environment, restore vcpkg caches, install manifest dependencies, and save available cache contents.
3. **Application build:** configure with the Visual Studio 2026 generator and build the Release configuration; upload diagnostic build logs.

The workflow uses read-only repository permissions, pinned action revisions, disabled persisted checkout credentials, job timeouts, and a concurrency group. It does not run CTest or test-source files: those assets and registrations were intentionally removed from `mini`.

## vcpkg cache behavior

The workflow maintains separate directories for:

- compiled vcpkg packages: `runner.temp/vcpkg-binary-cache`;
- source downloads: `runner.temp/vcpkg-downloads`.

The binary-cache epoch is derived from the runner image, PowerShell, MSVC toolset/compiler, CMake, Git, vcpkg version, manifest baseline, manifest SHA-256, and `x64-windows` triplet. The binary cache uses an epoch-scoped restore prefix. The downloads cache uses a manifest-SHA-scoped prefix and retains a legacy fallback prefix.

Cache save steps can save non-empty partial contents after a dependency-install failure, unless the run is cancelled. This preserves work completed before a later failure. A successful GitHub cache restore step does **not** prove that vcpkg reused compiled packages: inspect the vcpkg output for `Restored N package(s)` and package-level ABI decisions. A cache archive may be restored while vcpkg restores zero compatible binary packages.

Do not change cache keys, retention, runner image, manifest behavior, triplet, or parallelism merely to optimize a single run. Investigate only with comparable run evidence and change one factor at a time.

## Reference tools: limitations

The PowerShell files under `gitauto/tools/` are copied reference assets, not verified mini entry points. They were copied from `develop` and retain assumptions about the older layout, including legacy paths such as `InputSource/CMakeLists.txt` and `InputSource/vcpkg.json`. The current mini layout uses `stages/s01-inputsource/`.

Do not invoke these scripts as supported mini automation without first adapting and validating their paths, root guards, settings, and execution behavior. Do not silently modify the reference copies as though they were already ported.

## Historical provenance

The reference tools and workflow YAMLs originated from `develop`. Their former three-workflow design (automation fixtures, dependency preparation, and application CI) is not the active mini workflow architecture. The reference workflow files remain useful for design comparison only.

The detailed branch-specific operating guide is [`../documents/gitauto.md`](../documents/gitauto.md). The workflow itself is the source of truth for its exact triggers, steps, action pins, cache keys, and commands.

## Change policy

Keep this inventory aligned with the actual `mini` tree. Describe historical/reference material as such. Do not claim that a reference script or workflow is active unless it is located under `.github/workflows/` or is otherwise explicitly invoked by the active workflow.


## Cross-branch source archive

A byte-for-byte archive of relevant automation documents and GitHub Actions workflow definitions from all five other branches: `develop`, `master`, `v3.1`, `v3.1-backup` and `diagnostics/vcpkg-abi-powershell` is available under [`archive/`](archive/README.md).

The archive is intentionally inert: its nested workflow files are not active GitHub Actions workflows. Use [`RECONCILIATION.md`](RECONCILIATION.md) for the branch-by-branch comparison, discrepancies, current mini source-of-truth order, and the latest verified Run #13/Run #14 disposition.

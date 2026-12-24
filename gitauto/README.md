# Git Automation Assets

This directory contains a reference copy of the automation implementation inspected on the `develop` branch. It is intended as the source material for designing and porting automation into the `v3.1` architecture.

## Contents

```text
gitauto/
├── README.md
├── tools/
│   ├── rod-dev.ps1
│   ├── rod-build.ps1
│   ├── automation-report.ps1
│   ├── automation-settings.ps1
│   ├── automation.settings.json
└── workflows-reference/
    ├── automation-ci.yml
    ├── windows-dependencies.yml
    ├── windows-ci.yml
    └── dependabot.yml
```

## Source and provenance

The PowerShell tools and workflow references shown above were copied from the corresponding paths on `develop` as inspected on 2026-12-10. Test fixture scripts from that source branch are not included in `mini`. These remaining copies are references only; they are not a claim that the old project layout is already compatible with `v3.1`.

## Important integration boundaries

1. **These are reference copies, not active GitHub Actions workflows.** GitHub only discovers workflow definitions under `.github/workflows/`. The files under `workflows-reference/` are deliberately stored here for review and future adaptation. Do not expect them to run from this directory.
2. **The PowerShell tools are not yet ported to the v3.1 layout.** The current `rod-dev.ps1` validates the legacy `InputSource/CMakeLists.txt` project root and snapshots the legacy `InputSource`, `Adaptor`, and `Algorithms` directories. The current v3.1 stage layout is different. Do not treat these scripts as a ready-to-run v3.1 automation entry point.
3. **The copied workflow YAML assumes the legacy paths**, including `tools/rod-dev.ps1` and `InputSource/vcpkg.json`. The develop-only fixture test scripts are not present in this branch. It must be deliberately adapted before activation in v3.1.
4. Keep this reference set intact while designing the v3.1 equivalent. Prefer a separate reviewed port/adaptation over silently editing the copied baseline.
5. The current CI performance design and its freeze decision are documented in [`../documents/gitauto.md`](../documents/gitauto.md), with detailed measurements in the linked Configure performance investigation on `develop`.

## Porting checklist

- [ ] Map the old source snapshot inputs to the new v3.1 stages and their contracts.
- [ ] Define which stage(s) are independently configurable/buildable/testable.
- [ ] Establish a root orchestration entry point that respects stage boundaries.
- [ ] Move or adapt report generation without coupling it to application modules.
- [ ] Revalidate execution-root and temporary-directory safety guards.
- [ ] Adapt cache identity to the actual v3.1 dependency manifests, toolchain and build configuration.
- [ ] Keep dependency preparation separate from ordinary validation where appropriate.
- [ ] Adapt workflow paths and branch guards; activate workflows only under `.github/workflows/`.
- [ ] Add fixture tests for the new orchestration and report contracts.
- [ ] Prove the new workflows with explicit hosted runs and record artifacts and timing.
- [ ] Preserve the established CI freeze principle: optimize only when measured evidence demonstrates a material regression or correctness problem.

## Change policy

Do not overwrite these reference files as part of the v3.1 port. Put adapted implementations in their intended active locations, document the differences, and update this inventory when the port is accepted.

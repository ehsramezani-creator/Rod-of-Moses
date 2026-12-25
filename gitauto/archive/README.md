# Archived Automation Sources

This directory contains immutable reference snapshots copied from other branches of `ehsramezani-creator/Rod-of-Moses`.

## Layout

- `develop/` — automation/build/deployment guides, backlog/work log, and workflow definitions at the inspected develop commit.
- `master/` — corresponding master-branch guides and workflow definitions.
- `v3.1/` — v3.1 Git automation guide, vcpkg/local-validation notes, README and v3.1 workflow definitions.
- `diagnostics/vcpkg-abi-powershell/` — v3.1 reference documents/workflows plus the isolated PowerShell/vcpkg ABI diagnostic workflow.
- `v3.1-backup/` — backup-branch documents and workflow snapshots, including versions that differ from current v3.1.

All copied files retain their original contents and Git blob identities. Source branch commit SHAs and the comparison findings are documented in [`../RECONCILIATION.md`](../RECONCILIATION.md).

## Important safety rule

**Nothing under this archive is an active GitHub Actions workflow.** GitHub discovers active workflows only under the repository's root `.github/workflows/` directory. The archived `.github/workflows/` paths are nested below `gitauto/archive/` and are inert reference copies.

Do not copy an archived workflow into the root `.github/workflows/` directory without a separate review and explicit authorization. Several archived workflows target different branches or depend on test infrastructure intentionally removed from mini.

The archive is a comparison record, not a merged implementation. Current mini behavior is governed by the live mini files and the mini-specific guide.

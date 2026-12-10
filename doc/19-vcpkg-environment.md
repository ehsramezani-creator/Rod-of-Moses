# vcpkg Development Environment

## Canonical local checkout

Use this vcpkg checkout for local Windows development:

`C:\Users\ehsra\Documents\GitHub\vcpkg`

Do not use the former sibling checkout name ending in `vcpkg-baseline-a4f7741`.

## Validated baseline

The project manifest's `builtin-baseline` is:

`a4f7741c53c97354fc43222fea17955c657dd549`

The validated local checkout was at this exact commit during the Windows v3.1 validation on 2026-12-10. The checkout path and the pinned baseline commit are separate concepts: the directory name does not determine the baseline.

## Downloads cache

The downloads cache is located at:

`C:\Users\ehsra\Documents\GitHub\vcpkg\downloads`

## Environment variables (PowerShell)

```powershell
$env:VCPKG_ROOT = 'C:\Users\ehsra\Documents\GitHub\vcpkg'
$env:VCPKG_DOWNLOADS = 'C:\Users\ehsra\Documents\GitHub\vcpkg\downloads'
```

Preserve existing local changes and custom ports in this checkout. Do not run checkout, reset, clean, bootstrap, or other repository-mutating operations against it without explicit approval.

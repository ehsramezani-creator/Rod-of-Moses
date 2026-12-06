[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$testScripts = @(
    (Join-Path $PSScriptRoot 'automation-report.tests.ps1'),
    (Join-Path $PSScriptRoot 'automation-runner.e2e.tests.ps1')
)
foreach ($testScript in $testScripts) {
    if (-not (Test-Path -LiteralPath $testScript -PathType Leaf)) {
        throw "Required fixture test was not found: $testScript"
    }
}

$currentProcess = Get-Process -Id $PID -ErrorAction Stop
$powerShellExe = $currentProcess.Path
if ([string]::IsNullOrWhiteSpace($powerShellExe) -or
    -not (Test-Path -LiteralPath $powerShellExe -PathType Leaf)) {
    throw 'Could not resolve the current PowerShell executable for isolated fixture execution.'
}

$results = [System.Collections.Generic.List[object]]::new()
$totalAssertions = 0

foreach ($testScript in $testScripts) {
    $name = Split-Path -Leaf $testScript
    Write-Host ([Environment]::NewLine + "=== FIXTURE: $name ===") -ForegroundColor Cyan
    $assertions = 0
    $exitCode = 1

    try {
        & $powerShellExe -NoLogo -NoProfile -File $testScript 2>&1 |
            ForEach-Object {
                $line = [string]$_
                Write-Host $line
                if ($line -match '^PASS:') {
                    $assertions++
                }
            }
        $exitCode = $LASTEXITCODE
        if ($null -eq $exitCode) { $exitCode = 1 }
    }
    catch {
        Write-Host "ERROR: $($_.Exception.Message)" -ForegroundColor Red
        $exitCode = 1
    }

    $status = if ($exitCode -eq 0) { 'PASS' } else { 'FAIL' }
    $results.Add([pscustomobject]@{
        Fixture = $name
        Status = $status
        Assertions = $assertions
        ExitCode = $exitCode
    })
    $totalAssertions += $assertions
}

Write-Host ([Environment]::NewLine + '=== COMBINED FIXTURE SUMMARY ===') -ForegroundColor Cyan
$results | Format-Table -AutoSize
Write-Host "Assertions passed: $totalAssertions"
$failed = @($results | Where-Object Status -eq 'FAIL').Count
Write-Host "Fixture suites passed: $(@($results | Where-Object Status -eq 'PASS').Count)"
Write-Host "Fixture suites failed: $failed"

if ($failed -gt 0) {
    Write-Host 'AUTOMATION FIXTURES: FAILED' -ForegroundColor Red
    exit 1
}

Write-Host 'AUTOMATION FIXTURES: ALL PASSED' -ForegroundColor Green
exit 0

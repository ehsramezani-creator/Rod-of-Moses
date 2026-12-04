[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('Configure', 'Build', 'Test')]
    [string]$Action,

    [string]$SourceDirectory = (Join-Path $PSScriptRoot '..\InputSource'),
    [string]$BuildDirectory = (Join-Path $env:LOCALAPPDATA 'RodOfMoses-Build'),
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [ValidateRange(1, 128)]
    [int]$Parallel = 4,
    [string]$VcpkgRoot = $env:VCPKG_ROOT,
    [string]$ReportDirectory = (Join-Path $env:LOCALAPPDATA 'RodOfMoses-Build\reports'),
    [ValidateSet('Local', 'GitHubActions', 'TestFixture')]
    [string]$ExecutionMode = 'Local'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$reportHelper = Join-Path $PSScriptRoot 'automation-report.ps1'
if (-not (Test-Path -LiteralPath $reportHelper -PathType Leaf)) {
    throw "Shared report helper was not found: $reportHelper"
}
. $reportHelper

$source = [System.IO.Path]::GetFullPath((Resolve-Path -LiteralPath $SourceDirectory -ErrorAction Stop).Path)
$build = [System.IO.Path]::GetFullPath($BuildDirectory)
$reports = [System.IO.Path]::GetFullPath($ReportDirectory)

function Test-RomPathWithin {
    param([string]$Path, [string]$Parent)
    $pathFull = [System.IO.Path]::GetFullPath($Path)
    $parentFull = [System.IO.Path]::GetFullPath($Parent)
    $parentRoot = [System.IO.Path]::GetPathRoot($parentFull)
    if (-not $parentFull.Equals($parentRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
        $parentFull = $parentFull.TrimEnd([System.IO.Path]::DirectorySeparatorChar, [System.IO.Path]::AltDirectorySeparatorChar)
    }
    $prefix = if ($parentFull.EndsWith([string][System.IO.Path]::DirectorySeparatorChar) -or
        $parentFull.EndsWith([string][System.IO.Path]::AltDirectorySeparatorChar)) {
        $parentFull
    } else {
        $parentFull + [System.IO.Path]::DirectorySeparatorChar
    }
    return $pathFull.Equals($parentFull, [System.StringComparison]::OrdinalIgnoreCase) -or
        $pathFull.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)
}

# Resolve the Git root so build/report paths cannot target any part of the checkout.
$git = Get-Command git -ErrorAction Stop
$previousPreference = $ErrorActionPreference
try {
    $ErrorActionPreference = 'Continue'
    $repoOutput = & $git.Source -C $source rev-parse --show-toplevel 2>$null
    $repoExitCode = $LASTEXITCODE
} finally {
    $ErrorActionPreference = $previousPreference
}
if ($repoExitCode -ne 0 -or [string]::IsNullOrWhiteSpace(($repoOutput | Out-String).Trim())) {
    throw "Could not determine the Git repository containing SourceDirectory: $source"
}
$repoRoot = Assert-RomExecutionRoot -RepositoryRoot ([System.IO.Path]::GetFullPath(($repoOutput | Out-String).Trim())) -Mode $ExecutionMode

foreach ($candidate in @(@{ Name = 'BuildDirectory'; Path = $build }, @{ Name = 'ReportDirectory'; Path = $reports })) {
    if ((Test-RomPathWithin -Path $candidate.Path -Parent $repoRoot) -or
        (Test-RomPathWithin -Path $repoRoot -Parent $candidate.Path)) {
        throw "$($candidate.Name) must be completely outside the Git repository. Repository: $repoRoot; Path: $($candidate.Path)"
    }
    if ((Test-RomPathWithin -Path $candidate.Path -Parent $source) -or
        (Test-RomPathWithin -Path $source -Parent $candidate.Path)) {
        throw "$($candidate.Name) must be separate from SourceDirectory. Source: $source; Path: $($candidate.Path)"
    }
}

# Reports may live under BuildDirectory (the supported default), but BuildDirectory
# must never be inside ReportDirectory and the two paths must not be identical.
if ((Test-RomPathWithin -Path $build -Parent $reports)) {
    throw "BuildDirectory must not be inside ReportDirectory. Build: $build; Reports: $reports"
}
if ($build.Equals($reports, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "BuildDirectory and ReportDirectory must be different paths: $build"
}

# All safety checks complete before either directory is created.
New-Item -ItemType Directory -Force -Path $build, $reports | Out-Null

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$runId = [guid]::NewGuid().ToString('N')
$log = Join-Path $reports "$stamp-$runId-$($Action.ToLowerInvariant())-$($Configuration.ToLowerInvariant()).log"
$junit = Join-Path $reports "$stamp-$runId-$($Configuration.ToLowerInvariant())-tests.xml"
$jsonPath = Join-Path $reports "$stamp-$runId-$($Action.ToLowerInvariant())-summary.json"
$textPath = Join-Path $reports "$stamp-$runId-$($Action.ToLowerInvariant())-summary.txt"
$started = Get-Date
$startedUtc = Get-RomUtcTimestamp
$exitCode = 0
$command = $null
$arguments = @()
$failureMessage = $null
$testSummary = [pscustomobject]@{
    Available = $false
    Total = $null
    Passed = $null
    Failures = $null
    Errors = $null
    Disabled = $null
    Skipped = $null
    JUnitPaths = @()
    Error = $null
}

switch ($Action) {
    'Configure' {
        $cmakeLists = Join-Path $source 'CMakeLists.txt'
        if (-not (Test-Path -LiteralPath $cmakeLists -PathType Leaf)) {
            throw "CMakeLists.txt was not found in source directory: $source"
        }
        $command = (Get-Command cmake -ErrorAction Stop).Source
        $arguments = @('-S', $source, '-B', $build)
        if (-not [string]::IsNullOrWhiteSpace($VcpkgRoot)) {
            $toolchain = Join-Path $VcpkgRoot 'scripts\buildsystems\vcpkg.cmake'
            if (-not (Test-Path -LiteralPath $toolchain -PathType Leaf)) {
                throw "vcpkg toolchain file was not found: $toolchain"
            }
            $arguments += "-DCMAKE_TOOLCHAIN_FILE=$toolchain"
            $arguments += '-DVCPKG_TARGET_TRIPLET=x64-windows'
            $env:VCPKG_ROOT = $VcpkgRoot
        }
        $arguments += '-DINPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT=ON'
    }
    'Build' {
        if (-not (Test-Path -LiteralPath (Join-Path $build 'CMakeCache.txt') -PathType Leaf)) {
            throw "Build tree is not configured: $build"
        }
        $command = (Get-Command cmake -ErrorAction Stop).Source
        $arguments = @('--build', $build, '--config', $Configuration, '--parallel', "$Parallel")
    }
    'Test' {
        if (-not (Test-Path -LiteralPath (Join-Path $build 'CTestTestfile.cmake') -PathType Leaf)) {
            throw "CTest metadata was not found. Configure the build tree first: $build"
        }
        $command = (Get-Command ctest -ErrorAction Stop).Source
        $arguments = @('--test-dir', $build, '-C', $Configuration, '--output-on-failure', '--output-junit', $junit)
    }
}

Write-Host "Action: $Action"
Write-Host "Source: $source"
Write-Host "Build: $build"
Write-Host "Configuration: $Configuration"
Write-Host "> $command $($arguments -join ' ')"

$previousPreference = $ErrorActionPreference
try {
    $ErrorActionPreference = 'Continue'
    & $command @arguments 2>&1 | Tee-Object -FilePath $log
    $exitCode = $LASTEXITCODE
}
catch {
    $failureMessage = $_.Exception.Message
    if ($exitCode -eq 0) { $exitCode = 1 }
}
finally {
    $ErrorActionPreference = $previousPreference
}

if ($Action -eq 'Test' -and $exitCode -eq 0) {
    $parsedTests = Get-RomJUnitSummary -Path @($junit)
    if ($parsedTests.Available) {
        $testSummary = $parsedTests
    } else {
        $failureMessage = $parsedTests.Error
        $exitCode = 1
    }
}

$commit = $null
$branch = $null
$repositoryRoot = $null
try {
    $repositoryRoot = (& git -C $source rev-parse --show-toplevel 2>$null | Out-String).Trim()
    if ($LASTEXITCODE -eq 0 -and $repositoryRoot) {
        $commit = (& git -C $repositoryRoot rev-parse HEAD 2>$null | Out-String).Trim()
        $branch = (& git -C $repositoryRoot branch --show-current 2>$null | Out-String).Trim()
    }
} catch { }

$completed = Get-Date
$completedUtc = Get-RomUtcTimestamp
$duration = [math]::Round(($completed - $started).TotalSeconds, 2)
$status = if ($exitCode -eq 0) { 'SUCCESS' } else { 'FAILED' }
$stage = New-RomReportStage -Name $Action -Status $status -StartedAtUtc $startedUtc -CompletedAtUtc $completedUtc -DurationSeconds $duration -ExitCode $exitCode -FailureMessage $failureMessage -LogPath $log -JUnitPath $(if ($Action -eq 'Test') { $junit } else { $null })

$repository = [ordered]@{
    Root = $repositoryRoot
    Branch = $branch
    Commit = $commit
}
$run = [ordered]@{
    RunId = $runId
    StartedAtUtc = $startedUtc
    CompletedAtUtc = $completedUtc
    DurationSeconds = $duration
    Repository = $repository
    Backend = 'Native'
    EntryPoint = 'tools/rod-build.ps1'
    Action = $Action
    Configuration = $Configuration
    Status = $status
    ExitCode = $exitCode
    FailureStage = if ($failureMessage) { $Action } else { $null }
    FailureMessage = $failureMessage
}
$tests = [ordered]@{
    Total = $testSummary.Total
    Passed = $testSummary.Passed
    Failures = $testSummary.Failures
    Errors = $testSummary.Errors
    Disabled = $testSummary.Disabled
    Skipped = $testSummary.Skipped
    JUnitPaths = @($testSummary.JUnitPaths)
    # v1 Test summary aliases retained during migration.
    Tests = $testSummary.Total
    JUnitReport = if ($testSummary.Available) { $junit } else { $null }
}
$artifacts = [ordered]@{
    JsonSummaryPath = $jsonPath
    TextSummaryPath = $textPath
    LogPaths = @($log)
}
$summary = New-RomReportV2 -Run $run -Stages @($stage) -Tests $tests -Artifacts $artifacts

# Preserve the v1 root-level fields as compatibility aliases during migration.
$summary | Add-Member -NotePropertyName Timestamp -NotePropertyValue $completedUtc
$summary | Add-Member -NotePropertyName Action -NotePropertyValue $Action
$summary | Add-Member -NotePropertyName Configuration -NotePropertyValue $Configuration
$summary | Add-Member -NotePropertyName SourceDirectory -NotePropertyValue $source
$summary | Add-Member -NotePropertyName BuildDirectory -NotePropertyValue $build
$summary | Add-Member -NotePropertyName Branch -NotePropertyValue $branch
$summary | Add-Member -NotePropertyName Commit -NotePropertyValue $commit
$summary | Add-Member -NotePropertyName ExitCode -NotePropertyValue $exitCode
$summary | Add-Member -NotePropertyName Status -NotePropertyValue $(if ($exitCode -eq 0) { 'PASS' } else { 'FAIL' })
$summary | Add-Member -NotePropertyName DurationSeconds -NotePropertyValue $duration
$summary | Add-Member -NotePropertyName Log -NotePropertyValue $log
$summary | Add-Member -NotePropertyName LegacyTests -NotePropertyValue $(if ($testSummary.Available) {
    [pscustomobject]@{
        Tests = $testSummary.Total
        Failures = $testSummary.Failures
        Errors = $testSummary.Errors
        Disabled = $testSummary.Disabled
        Skipped = $testSummary.Skipped
        JUnitReport = $junit
    }
} else { $null })

$textLines = @(
    "Schema version: 2"
    "Run ID: $runId"
    "Action: $Action"
    "Status: $status"
    "Exit code: $exitCode"
    "Source: $source"
    "Build: $build"
    "Branch: $branch"
    "Commit: $commit"
    "Duration seconds: $duration"
    "Log: $log"
)
if ($testSummary.Available) {
    $textLines += "Tests: $($testSummary.Total); Passed: $($testSummary.Passed); Failures: $($testSummary.Failures); Errors: $($testSummary.Errors); Disabled: $($testSummary.Disabled); Skipped: $($testSummary.Skipped)"
}
if ($failureMessage) { $textLines += "Failure: $failureMessage" }

$writeResult = Write-RomReportFiles -Report $summary -JsonPath $jsonPath -TextPath $textPath -TextLines $textLines
if (-not $writeResult.Success) {
    Write-Warning "Could not write automation reports: $($writeResult.Error)"
    if ($exitCode -eq 0) { $exitCode = 1 }
}

Write-Host "STATUS: $(if ($exitCode -eq 0) { 'PASS' } else { 'FAIL' })"
Write-Host "EXIT CODE: $exitCode"
Write-Host "LOG: $log"
Write-Host "JSON: $jsonPath"
if ($testSummary.Available) {
    Write-Host "TESTS: $($testSummary.Total); FAILURES: $($testSummary.Failures); ERRORS: $($testSummary.Errors); DISABLED: $($testSummary.Disabled); SKIPPED: $($testSummary.Skipped)"
}
exit $exitCode

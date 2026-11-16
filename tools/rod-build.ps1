[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('Configure', 'Build', 'Test')]
    [string]$Action,

    [string]$SourceDirectory = (Join-Path $PSScriptRoot '..\InputSource'),
    [string]$BuildDirectory = (Join-Path $env:LOCALAPPDATA 'RodOfMoses-Build'),
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [Nullable[int]]$Parallel = $null,
    [string]$VcpkgRoot,
    [string]$VcpkgDownloads = $env:VCPKG_DOWNLOADS,
    [string]$ReportDirectory = (Join-Path $env:LOCALAPPDATA 'RodOfMoses-Build\reports'),
    [string]$WindowsDeployment,
    [string]$RunId
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$started = Get-Date
if ([string]::IsNullOrWhiteSpace($RunId)) {
    $runId = [guid]::NewGuid().ToString('N')
} else {
    $runId = $RunId.Trim()
}
$stamp = "$(Get-Date -Format 'yyyyMMdd-HHmmss')-$runId"

$source = $SourceDirectory
$build = $BuildDirectory
$reports = $ReportDirectory

$log = Join-Path $reports "$stamp-$($Action.ToLowerInvariant())-$($Configuration.ToLowerInvariant()).log"
$junit = Join-Path $reports "$stamp-$($Configuration.ToLowerInvariant())-tests.xml"
$jsonPath = Join-Path $reports "$stamp-$($Action.ToLowerInvariant())-summary.json"

$exitCode = 1
$command = $null
$arguments = @()
$testSummary = $null
$commit = $null
$branch = $null
$failureStage = 'Preflight'
$logOwnedByRun = $false

trap {
    $failureRecord = $_
    $failureMessage = $failureRecord.Exception.Message

    $finalExitCode = 1
    if ($null -ne $exitCode -and [int]$exitCode -ne 0) {
        $finalExitCode = [int]$exitCode
    }
    elseif ($failureStage -eq 'Report') {
        $finalExitCode = [int]$exitCode
    }

    try {
        if (-not (Test-Path -LiteralPath $reports -PathType Container)) {
            throw "Report directory is unavailable: $reports"
        }

        if ($logOwnedByRun) {
            $failureText = @(
                "STATUS: FAIL"
                "FAILURE STAGE: $failureStage"
                "ERROR: $failureMessage"
            )
            if (Test-Path -LiteralPath $log -PathType Leaf) {
                $failureText | Add-Content -LiteralPath $log -Encoding UTF8
            }
            else {
                $failureText | Set-Content -LiteralPath $log -Encoding UTF8
            }
        }

        if (-not (Test-Path -LiteralPath $jsonPath)) {
            $failureSummary = [pscustomobject]@{
                SchemaVersion = 1
                RunId = $runId
                Timestamp = (Get-Date).ToString('o')
                Action = $Action
                Configuration = $Configuration
                SourceDirectory = $source
                BuildDirectory = $build
                Branch = $branch
                Commit = $commit
                ExitCode = $finalExitCode
                Status = 'FAIL'
                FailureStage = $failureStage
                Error = $failureMessage
                DurationSeconds = [math]::Round(((Get-Date) - $started).TotalSeconds, 2)
                Log = $log
                Tests = $testSummary
            }

            $failureSummary |
                ConvertTo-Json -Depth 6 |
                Set-Content -LiteralPath $jsonPath -Encoding UTF8
        }
        else {
            Write-Warning "Refusing to overwrite existing summary: $jsonPath"
        }
    }
    catch {
        Write-Warning "Could not write failure reports: $($_.Exception.Message)"
    }

    Write-Warning "Runner failed at stage '$failureStage' (exit code $finalExitCode): $failureMessage"
    exit $finalExitCode
}

$settingsHelper = Join-Path $PSScriptRoot 'automation-settings.ps1'
$settingsPath = Join-Path $PSScriptRoot 'automation.settings.json'
if (-not (Test-Path -LiteralPath $settingsHelper -PathType Leaf)) {
    throw "Automation settings helper was not found: $settingsHelper"
}
. $settingsHelper
$settings = Get-RodAutomationSettings -SettingsPath $settingsPath

if ($null -eq $Parallel) {
    $Parallel = [int]$settings.build.parallel.sharedRunnerDefault
}
elseif ($Parallel -lt 1 -or $Parallel -gt 128) {
    throw 'Parallel must be between 1 and 128.'
}

if ([string]::IsNullOrWhiteSpace($VcpkgRoot)) {
    if (-not [string]::IsNullOrWhiteSpace($env:VCPKG_ROOT)) {
        $VcpkgRoot = $env:VCPKG_ROOT
    }
    elseif (-not [string]::IsNullOrWhiteSpace($env:VCPKG_INSTALLATION_ROOT)) {
        $VcpkgRoot = $env:VCPKG_INSTALLATION_ROOT
    }
}

if ([string]::IsNullOrWhiteSpace($WindowsDeployment)) {
    $WindowsDeployment = [string]$settings.build.windowsDeployment.sharedRunnerDefault
}
if ($WindowsDeployment -notin @('ON', 'OFF')) {
    throw 'WindowsDeployment must be ON or OFF.'
}

$source = (Resolve-Path -LiteralPath $SourceDirectory -ErrorAction Stop).Path
$build = [System.IO.Path]::GetFullPath($BuildDirectory)
$reports = [System.IO.Path]::GetFullPath($ReportDirectory)

if (Test-Path -LiteralPath $reports) {
    if (-not (Test-Path -LiteralPath $reports -PathType Container)) {
        throw "Report path exists but is not a directory: $reports"
    }
}
else {
    New-Item -ItemType Directory -Path $reports -ErrorAction Stop | Out-Null
}

$writeProbe = Join-Path $reports ".rod-write-probe-$runId.tmp"
$probeCreated = $false
try {
    $probeStream = [System.IO.File]::Open(
        $writeProbe,
        [System.IO.FileMode]::CreateNew,
        [System.IO.FileAccess]::Write,
        [System.IO.FileShare]::None
    )
    $probeCreated = $true
    $probeStream.Dispose()
}
catch {
    throw "Report directory is not writable: $reports. $($_.Exception.Message)"
}
finally {
    if ($probeCreated -and (Test-Path -LiteralPath $writeProbe -PathType Leaf)) {
        Remove-Item -LiteralPath $writeProbe -Force -ErrorAction SilentlyContinue
    }
}

New-Item -ItemType Directory -Force -Path $build | Out-Null

$log = Join-Path $reports "$stamp-$($Action.ToLowerInvariant())-$($Configuration.ToLowerInvariant()).log"
$junit = Join-Path $reports "$stamp-$($Configuration.ToLowerInvariant())-tests.xml"
$jsonPath = Join-Path $reports "$stamp-$($Action.ToLowerInvariant())-summary.json"

foreach ($outputPath in @($log, $junit, $jsonPath)) {
    if (Test-Path -LiteralPath $outputPath) {
        throw "Refusing to overwrite an existing report artifact: $outputPath"
    }
}
$logOwnedByRun = $true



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
            $arguments += "-DVCPKG_TARGET_TRIPLET=$($settings.build.targetTriplet)"
            $env:VCPKG_ROOT = $VcpkgRoot
            if (-not [string]::IsNullOrWhiteSpace($VcpkgDownloads)) {
                if (-not (Test-Path -LiteralPath $VcpkgDownloads -PathType Container)) {
                    throw "vcpkg downloads directory was not found: $VcpkgDownloads"
                }
                $env:VCPKG_DOWNLOADS = $VcpkgDownloads
            }
        }
        $arguments += "-DINPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT=$WindowsDeployment"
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

$failureStage = $Action
$previousPreference = $ErrorActionPreference

try {
    $ErrorActionPreference = 'Continue'
    & $command @arguments 2>&1 | Tee-Object -FilePath $log
    $exitCode = $LASTEXITCODE
}
finally {
    $ErrorActionPreference = $previousPreference
}
if ($Action -eq 'Test') {
    $failureStage = 'Test'
    if (Test-Path -LiteralPath $junit -PathType Leaf) {
        [xml]$xml = Get-Content -LiteralPath $junit -Raw
        $root = $xml.DocumentElement
        if ($null -eq $root) {
            throw "JUnit report has no document element: $junit"
        }

        if ($root.LocalName -eq 'testsuite') {
            $suites = @($root)
        }
        elseif ($root.LocalName -eq 'testsuites') {
            $suites = @($root.SelectNodes('./testsuite'))
        }
        else {
            throw "Unsupported JUnit root element '$($root.LocalName)': $junit"
        }

        if ($suites.Count -eq 0) {
            throw "JUnit report contains no testsuite elements: $junit"
        }

        $totals = @{ Tests = 0; Failures = 0; Errors = 0; Skipped = 0 }
        foreach ($suite in $suites) {
            foreach ($key in @('Tests', 'Failures', 'Errors', 'Skipped')) {
                $attributeName = $key.ToLowerInvariant()
                $rawValue = $suite.GetAttribute($attributeName)
                $value = 0
                if ([string]::IsNullOrWhiteSpace($rawValue) -or
                    -not [int]::TryParse($rawValue, [ref]$value) -or
                    $value -lt 0) {
                    throw "JUnit testsuite is missing a valid non-negative '$attributeName' count: $junit"
                }
                $totals[$key] += $value
            }
        }

        $testSummary = [pscustomobject]@{
            Tests = $totals.Tests
            Failures = $totals.Failures
            Errors = $totals.Errors
            Skipped = $totals.Skipped
            JUnitReport = $junit
        }
    }
    elseif ($exitCode -eq 0) {
        throw "CTest did not create the expected JUnit report: $junit"
    }
    else {
        Write-Warning "CTest failed and did not create a JUnit report: $junit"
        $testSummary = [pscustomobject]@{
            Tests = $null
            Failures = $null
            Errors = $null
            Skipped = $null
            JUnitReport = $null
        }
    }
}

$failureStage = 'Report'

$commit = $null
$branch = $null
try {
    $repoRoot = (& git -C $source rev-parse --show-toplevel 2>$null | Out-String).Trim()
    if ($LASTEXITCODE -eq 0 -and $repoRoot) {
        $commit = (& git -C $repoRoot rev-parse HEAD 2>$null | Out-String).Trim()
        $branch = (& git -C $repoRoot branch --show-current 2>$null | Out-String).Trim()
    }
} catch { }

$summary = [pscustomobject]@{
    SchemaVersion = 1
            RunId = $runId
    Timestamp = (Get-Date).ToString('o')
    Action = $Action
    Configuration = $Configuration
    SourceDirectory = $source
    BuildDirectory = $build
    Branch = $branch
    Commit = $commit
    ExitCode = $exitCode
    Status = if ($exitCode -eq 0) { 'PASS' } else { 'FAIL' }
    FailureStage = if ($exitCode -eq 0) { $null } else { $failureStage }
    DurationSeconds = [math]::Round(((Get-Date) - $started).TotalSeconds, 2)
    Log = $log
    Tests = $testSummary
}
$jsonPath = Join-Path $reports "$stamp-$($Action.ToLowerInvariant())-summary.json"
$summary | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $jsonPath -Encoding UTF8

Write-Host "STATUS: $($summary.Status)"
Write-Host "EXIT CODE: $exitCode"
Write-Host "LOG: $log"
Write-Host "JSON: $jsonPath"
if ($testSummary) {
    Write-Host "TESTS: $($testSummary.Tests); FAILURES: $($testSummary.Failures); ERRORS: $($testSummary.Errors); SKIPPED: $($testSummary.Skipped)"
}
exit $exitCode

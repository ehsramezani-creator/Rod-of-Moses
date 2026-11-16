[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateSet('status', 'configure', 'build', 'test', 'run', 'report', 'validate')]
    [string]$Action = 'status',
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [string]$BuildDirectory,
    [int]$Parallel = 4,
    [string]$VcpkgRoot = $env:VCPKG_ROOT,
    [string]$VcpkgDownloads = $env:VCPKG_DOWNLOADS,
    [string]$ReportDirectory,
    [ValidateSet('SharedRunner', 'Native')]
    [string]$BuildBackend = 'SharedRunner',
    [string]$WorkspaceDirectory,
    [string]$RepoRoot
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($RepoRoot)) {
    if (-not [string]::IsNullOrWhiteSpace($env:GITHUB_WORKSPACE)) {
        $RepoRoot = $env:GITHUB_WORKSPACE
    } else {
        $RepoRoot = Join-Path $PSScriptRoot '..'
    }
}
if (-not (Test-Path -LiteralPath $RepoRoot -PathType Container)) {
    throw "Repository directory was not found: $RepoRoot"
}
$resolvedRepoPath = (Resolve-Path -LiteralPath $RepoRoot).Path
$gitCommand = Get-Command git -ErrorAction Stop
$previousErrorActionPreference = $ErrorActionPreference
try {
    $ErrorActionPreference = 'Continue'
    $repoTopLevel = & $gitCommand.Source -C $resolvedRepoPath rev-parse --show-toplevel 2>$null
    $gitExitCode = $LASTEXITCODE
} finally {
    $ErrorActionPreference = $previousErrorActionPreference
}
if ($gitExitCode -ne 0 -or [string]::IsNullOrWhiteSpace(($repoTopLevel | Out-String).Trim())) {
    throw "The specified directory is not inside a Git repository: $resolvedRepoPath"
}
$script:RepoRoot = [System.IO.Path]::GetFullPath(($repoTopLevel | Out-String).Trim())
if (-not (Test-Path -LiteralPath (Join-Path $script:RepoRoot 'InputSource/CMakeLists.txt') -PathType Leaf)) {
    throw "InputSource/CMakeLists.txt was not found in repository: $script:RepoRoot"
}
if ([string]::IsNullOrWhiteSpace($BuildDirectory)) {
    # Keep persistent MSBuild intermediates outside both the repository and
    # Windows TEMP, which MSBuild warns against for incremental builds.
    $defaultBuildRoot = Join-Path $env:LOCALAPPDATA 'RodOfMoses-LDM'
    $BuildDirectory = Join-Path $defaultBuildRoot 'build'
    Write-Host "Using isolated default build directory: $BuildDirectory"
}
if ([System.IO.Path]::IsPathRooted($BuildDirectory)) {
    $script:BuildPath = [System.IO.Path]::GetFullPath($BuildDirectory)
} else {
    $script:BuildPath = [System.IO.Path]::GetFullPath((Join-Path $script:RepoRoot $BuildDirectory))
}
function Test-PathWithin {
    param([string]$Path, [string]$Parent)

    $separator = [System.IO.Path]::DirectorySeparatorChar
    $pathFull = [System.IO.Path]::GetFullPath($Path)
    $parentFull = [System.IO.Path]::GetFullPath($Parent)

    $pathRoot = [System.IO.Path]::GetPathRoot($pathFull)
    $parentRoot = [System.IO.Path]::GetPathRoot($parentFull)

    if ($pathFull.Length -gt $pathRoot.Length) {
        $pathFull = $pathFull.TrimEnd([char[]]@('\', '/'))
    }
    if ($parentFull.Length -gt $parentRoot.Length) {
        $parentFull = $parentFull.TrimEnd([char[]]@('\', '/'))
    }

    $prefix = $parentFull.TrimEnd([char[]]@('\', '/')) + $separator

    return $pathFull.Equals($parentFull, [System.StringComparison]::OrdinalIgnoreCase) -or
        $pathFull.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)
}
if ((Test-PathWithin -Path $script:BuildPath -Parent $script:RepoRoot) -or
    (Test-PathWithin -Path $script:RepoRoot -Parent $script:BuildPath)) {
    throw "BuildDirectory must be separate from the repository and must not contain it. Repository: $script:RepoRoot; Build: $script:BuildPath"
}
if ([string]::IsNullOrWhiteSpace($WorkspaceDirectory)) {
    $WorkspaceDirectory = Join-Path $env:LOCALAPPDATA 'RodOfMoses-LDM'
}
if ([System.IO.Path]::IsPathRooted($WorkspaceDirectory)) {
    $script:WorkspaceRoot = [System.IO.Path]::GetFullPath($WorkspaceDirectory)
} else {
    $script:WorkspaceRoot = [System.IO.Path]::GetFullPath((Join-Path $script:RepoRoot $WorkspaceDirectory))
}
if ((Test-PathWithin -Path $script:WorkspaceRoot -Parent $script:RepoRoot) -or
    (Test-PathWithin -Path $script:RepoRoot -Parent $script:WorkspaceRoot)) {
    throw "WorkspaceDirectory must be separate from the repository: $script:WorkspaceRoot"
}
function Test-PathStrictlyWithin {
    param([string]$Path, [string]$Parent)

    $pathFull = [System.IO.Path]::GetFullPath($Path)
    $parentFull = [System.IO.Path]::GetFullPath($Parent)

    $pathRoot = [System.IO.Path]::GetPathRoot($pathFull)
    $parentRoot = [System.IO.Path]::GetPathRoot($parentFull)

    if ($pathFull.Length -gt $pathRoot.Length) {
        $pathFull = $pathFull.TrimEnd([char[]]@('\', '/'))
    }
    if ($parentFull.Length -gt $parentRoot.Length) {
        $parentFull = $parentFull.TrimEnd([char[]]@('\', '/'))
    }

    return (-not $pathFull.Equals($parentFull, [System.StringComparison]::OrdinalIgnoreCase)) -and
        (Test-PathWithin -Path $pathFull -Parent $parentFull)
}
function Test-PathsOverlap {
    param([string]$First, [string]$Second)
    return (Test-PathWithin -Path $First -Parent $Second) -or
        (Test-PathWithin -Path $Second -Parent $First)
}
if ((Test-PathsOverlap -First $script:WorkspaceRoot -Second $script:BuildPath) -and
    -not (Test-PathStrictlyWithin -Path $script:BuildPath -Parent $script:WorkspaceRoot)) {
    throw "BuildDirectory may be inside WorkspaceDirectory, but WorkspaceDirectory must not be inside BuildDirectory. Workspace: $script:WorkspaceRoot; Build: $script:BuildPath"
}
$script:SourceSnapshotRoot = Join-Path $script:WorkspaceRoot 'source-snapshot'
if (Test-PathsOverlap -First $script:SourceSnapshotRoot -Second $script:BuildPath) {
    throw "Source snapshot and CMake build directories must be separate. Snapshot: $script:SourceSnapshotRoot; Build: $script:BuildPath"
}
if ([string]::IsNullOrWhiteSpace($ReportDirectory)) {
    $ReportDirectory = Join-Path $script:BuildPath 'automation-reports'
}
if ([System.IO.Path]::IsPathRooted($ReportDirectory)) {
    $script:ReportPath = [System.IO.Path]::GetFullPath($ReportDirectory)
} else {
    $script:ReportPath = [System.IO.Path]::GetFullPath((Join-Path $script:RepoRoot $ReportDirectory))
}
if ((Test-PathsOverlap -First $script:ReportPath -Second $script:RepoRoot)) {
    throw "ReportDirectory must be separate from the repository. Repository: $script:RepoRoot; Reports: $script:ReportPath"
}
if (Test-PathsOverlap -First $script:ReportPath -Second $script:SourceSnapshotRoot) {
    throw "ReportDirectory and source snapshot directories must be separate. Reports: $script:ReportPath; Snapshot: $script:SourceSnapshotRoot"
}
if ((Test-PathsOverlap -First $script:ReportPath -Second $script:BuildPath) -and
    -not (Test-PathStrictlyWithin -Path $script:ReportPath -Parent $script:BuildPath)) {
    throw "ReportDirectory may be inside BuildDirectory, but must not contain it. Reports: $script:ReportPath; Build: $script:BuildPath"
}
$script:RunId = [guid]::NewGuid().ToString('N')
$script:RunStamp = "$(Get-Date -Format 'yyyyMMdd-HHmmss')-$script:RunId"
$script:EffectiveBuildBackend = $BuildBackend
$runnerPath = Join-Path $script:RepoRoot 'tools\rod-build.ps1'
if ($script:EffectiveBuildBackend -eq 'SharedRunner' -and
    -not (Test-Path -LiteralPath $runnerPath -PathType Leaf)) {
    Write-Warning "Shared Runner not found; selecting Native backend for this run."
    $script:EffectiveBuildBackend = 'Native'
}
$script:Results = [System.Collections.Generic.List[object]]::new()
$script:CurrentLog = $null
$script:TestSummaries = [System.Collections.Generic.List[object]]::new()
New-Item -ItemType Directory -Force -Path $script:ReportPath | Out-Null

function Get-GitValue {
    param([string[]]$GitArguments)
    try {
        $value = & git -C $script:RepoRoot @GitArguments 2>$null
        $code = $LASTEXITCODE
        if ($code -eq 0) { return (($value | Out-String).Trim()) }
    } catch { }
    return $null
}

function Write-StepOutput {
    param([object[]]$Lines)
    foreach ($line in $Lines) {
        $text = [string]$line
        Write-Host $text
        if ($script:CurrentLog) {
            Add-Content -LiteralPath $script:CurrentLog -Value $text -Encoding UTF8
        }
    }
}

function Invoke-Native {
    param(
        [Parameter(Mandatory = $true)][string]$Executable,
        [Parameter(Mandatory = $true)][string[]]$Arguments
    )

    Write-Host ('> ' + $Executable + ' ' + ($Arguments -join ' '))

    $previousPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        & $Executable @Arguments 2>&1 | ForEach-Object {
            Write-StepOutput -Lines @($_)
        }
        $exitCode = $LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $previousPreference
    }
    if ($exitCode -ne 0) {
        throw "$Executable failed with exit code $exitCode."
    }
}

function Invoke-Step {
    param(
        [Parameter(Mandatory = $true)][string]$Name,
        [Parameter(Mandatory = $true)][scriptblock]$Operation
    )
    $started = Get-Date
    $script:CurrentLog = Join-Path $script:ReportPath ($script:RunStamp + '-' + ($Name -replace '[^A-Za-z0-9-]', '-') + '.log')
    Write-Host ([Environment]::NewLine + "=== $Name ===")
    $status = 'PASS'
    $message = 'Completed.'
    try {
        & $Operation
    } catch {
        $status = 'FAIL'
        $message = $_.Exception.Message
        Write-Host "ERROR: $message" -ForegroundColor Red
        if ($script:CurrentLog) {
            Add-Content -LiteralPath $script:CurrentLog -Value ("ERROR: " + $message) -Encoding UTF8
        }
    }
    $duration = [math]::Round(((Get-Date) - $started).TotalSeconds, 2)
    $script:Results.Add([pscustomobject]@{
        Name = $Name
        Status = $status
        DurationSeconds = $duration
        Message = $message
        Log = $script:CurrentLog
    }) | Out-Null
    $script:CurrentLog = $null
    if ($status -eq 'PASS') {
        Write-Host "PASS: $Name ($duration sec)" -ForegroundColor Green
        return $true
    }
    Write-Host "FAIL: $Name ($duration sec)" -ForegroundColor Red
    return $false
}

function Copy-SourceTree {
    param(
        [Parameter(Mandatory = $true)][string]$Source,
        [Parameter(Mandatory = $true)][string]$Destination
    )
    New-Item -ItemType Directory -Force -Path $Destination | Out-Null
    foreach ($item in Get-ChildItem -LiteralPath $Source -Force) {
        if ($item.PSIsContainer) {
            if ($item.Name -eq '.git' -or $item.Name -eq '.vs' -or
                $item.Name -eq 'build-package' -or $item.Name -like 'build*') {
                continue
            }
            Copy-SourceTree -Source $item.FullName -Destination (Join-Path $Destination $item.Name)
        } else {
            Copy-Item -LiteralPath $item.FullName -Destination $Destination -Force
        }
    }
}

function New-SourceSnapshot {
    $requiredDirectories = @('InputSource', 'Adaptor', 'AlgorithmConnector')

    foreach ($directory in $requiredDirectories) {
        $sourceDirectory = Join-Path $script:RepoRoot $directory
        if (-not (Test-Path -LiteralPath $sourceDirectory -PathType Container)) {
            throw "Required source directory was not found: $sourceDirectory"
        }
    }

    if (Test-Path -LiteralPath $script:SourceSnapshotRoot) {
        $snapshotStamp = Get-Date -Format 'yyyyMMdd-HHmmss'
        $snapshotBase = Join-Path $script:WorkspaceRoot "source-snapshot-archive-$snapshotStamp"
        $snapshotArchive = $snapshotBase
        $snapshotIndex = 1

        while (Test-Path -LiteralPath $snapshotArchive) {
            $snapshotArchive = "$snapshotBase-$snapshotIndex"
            $snapshotIndex++
        }

        Move-Item -LiteralPath $script:SourceSnapshotRoot -Destination $snapshotArchive
        Write-StepOutput -Lines @("Archived previous source snapshot: $snapshotArchive")
    }

    New-Item -ItemType Directory -Force -Path $script:SourceSnapshotRoot | Out-Null

    foreach ($directory in $requiredDirectories) {
        $sourceDirectory = Join-Path $script:RepoRoot $directory
        Copy-SourceTree -Source $sourceDirectory -Destination (Join-Path $script:SourceSnapshotRoot $directory)
    }

    $snapshotCMake = Join-Path $script:SourceSnapshotRoot 'InputSource/CMakeLists.txt'
    if (-not (Test-Path -LiteralPath $snapshotCMake -PathType Leaf)) {
        throw "Source snapshot is incomplete: $snapshotCMake"
    }

    Write-StepOutput -Lines @("Isolated source snapshot: $script:SourceSnapshotRoot")
}

function Invoke-SharedRunner {
    param(
        [ValidateSet('Configure', 'Build', 'Test')]
        [string]$RunnerAction,
        [string]$SourceDirectory,
        [ValidateSet('Debug', 'Release')]
        [string]$RunnerConfiguration = $Configuration,
        [ValidateSet('ON', 'OFF')]
        [string]$WindowsDeployment = 'OFF'
    )

    $runnerPath = Join-Path $script:RepoRoot 'tools\rod-build.ps1'
    if (-not (Test-Path -LiteralPath $runnerPath -PathType Leaf)) {
        throw "Shared Runner was not found: $runnerPath"
    }

    $powershell = Get-Command powershell.exe -ErrorAction Stop
    $arguments = @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass',
        '-File', $runnerPath,
        '-Action', $RunnerAction,
        '-SourceDirectory', $SourceDirectory,
        '-BuildDirectory', $script:BuildPath,
        '-Configuration', $RunnerConfiguration,
        '-Parallel', "$Parallel",
        '-ReportDirectory', $script:ReportPath,
        '-WindowsDeployment', $WindowsDeployment,
        '-RunId', $script:RunId
    )

    $selectedVcpkg = $VcpkgRoot
    if ([string]::IsNullOrWhiteSpace($selectedVcpkg)) {
        $selectedVcpkg = $env:VCPKG_INSTALLATION_ROOT
    }
    if (-not [string]::IsNullOrWhiteSpace($selectedVcpkg)) {
        $arguments += @('-VcpkgRoot', $selectedVcpkg)
    }
    if (-not [string]::IsNullOrWhiteSpace($VcpkgDownloads)) {
        $arguments += @('-VcpkgDownloads', $VcpkgDownloads)
    }

    Invoke-Native -Executable $powershell.Source -Arguments $arguments
}
function Invoke-Configure {
    New-SourceSnapshot
    $source = Join-Path $script:SourceSnapshotRoot 'InputSource'
    if (-not (Test-Path (Join-Path $source 'CMakeLists.txt'))) {
        throw "CMake source directory was not found: $source"
    }

    $selectedVcpkg = $VcpkgRoot
    if ([string]::IsNullOrWhiteSpace($selectedVcpkg)) {
        $selectedVcpkg = $env:VCPKG_INSTALLATION_ROOT
    }
    if (-not [string]::IsNullOrWhiteSpace($selectedVcpkg)) {
        $toolchain = Join-Path $selectedVcpkg 'scripts/buildsystems/vcpkg.cmake'
        if (-not (Test-Path $toolchain)) {
            throw "vcpkg toolchain file was not found: $toolchain"
        }
        $env:VCPKG_ROOT = $selectedVcpkg
    }
    if (-not [string]::IsNullOrWhiteSpace($VcpkgDownloads)) {
        if (-not (Test-Path $VcpkgDownloads)) {
            throw "VCPKG_DOWNLOADS directory was not found: $VcpkgDownloads"
        }
        $env:VCPKG_DOWNLOADS = $VcpkgDownloads
    }

    $backend = $script:EffectiveBuildBackend

    if ($backend -eq 'SharedRunner') {
        Invoke-SharedRunner -RunnerAction Configure `
            -SourceDirectory $source -WindowsDeployment ON
    } else {
        $cmake = Get-Command cmake -ErrorAction Stop
        $arguments = @('-S', $source, '-B', $script:BuildPath)
        if (-not [string]::IsNullOrWhiteSpace($selectedVcpkg)) {
            $toolchain = Join-Path $selectedVcpkg 'scripts/buildsystems/vcpkg.cmake'
            $arguments += "-DCMAKE_TOOLCHAIN_FILE=$toolchain"
            $arguments += '-DVCPKG_TARGET_TRIPLET=x64-windows'
        }
        $arguments += '-DINPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT=ON'
        Invoke-Native -Executable $cmake.Source -Arguments $arguments
    }
}
function Invoke-Build {
    param([string]$BuildConfig)
    if (-not (Test-Path (Join-Path $script:BuildPath 'CMakeCache.txt'))) {
        throw "Build tree is not configured. Run the configure action first."
    }

    $backend = $script:EffectiveBuildBackend

    if ($backend -eq 'SharedRunner') {
        Invoke-SharedRunner -RunnerAction Build `
            -SourceDirectory (Join-Path $script:SourceSnapshotRoot 'InputSource') `
            -RunnerConfiguration $BuildConfig
    } else {
        $cmake = Get-Command cmake -ErrorAction Stop
        Invoke-Native -Executable $cmake.Source -Arguments @('--build', $script:BuildPath, '--config', $BuildConfig, '--parallel', "$Parallel")
    }
}
function Invoke-Test {
    param([string]$TestConfig)

    if (-not (Test-Path (Join-Path $script:BuildPath 'CTestTestfile.cmake'))) {
        throw "CTest metadata was not found. Configure the build tree first."
    }

    $backend = $script:EffectiveBuildBackend
    $junit = Join-Path $script:ReportPath ($script:RunStamp + "-$TestConfig-tests.xml")
    $testFailure = $null
    $reportFailure = $null

    try {
        if ($backend -eq 'SharedRunner') {
            try {
                Invoke-SharedRunner -RunnerAction Test `
                    -SourceDirectory (Join-Path $script:SourceSnapshotRoot 'InputSource') `
                    -RunnerConfiguration $TestConfig
            }
            finally {
                $runnerReportName = "*-$($script:RunId)-$($TestConfig.ToLowerInvariant())-tests.xml"
                $runnerReports = @(Get-ChildItem -LiteralPath $script:ReportPath -Filter $runnerReportName -File -ErrorAction SilentlyContinue)
                if ($runnerReports.Count -eq 1) {
                    $junit = $runnerReports[0].FullName
                }
            }
        }
        else {
            $ctest = Get-Command ctest -ErrorAction Stop
            Invoke-Native -Executable $ctest.Source -Arguments @('--test-dir', $script:BuildPath, '-N')
            Invoke-Native -Executable $ctest.Source -Arguments @('--test-dir', $script:BuildPath, '-C', $TestConfig, '--output-on-failure', '--output-junit', $junit)
        }
    }
    catch {
        $testFailure = $_
    }

    try {
        if (-not (Test-Path -LiteralPath $junit -PathType Leaf)) {
            throw "JUnit report was not produced: $junit"
        }

        [xml]$junitXml = Get-Content -LiteralPath $junit -Raw
        $root = $junitXml.DocumentElement

        if ($null -eq $root) {
            throw "JUnit report has no document element: $junit"
        }

        if ($root.LocalName -eq 'testsuite') {
            $suiteNodes = @($root)
        }
        elseif ($root.LocalName -eq 'testsuites') {
            $suiteNodes = @($root.SelectNodes('./testsuite'))
        }
        else {
            throw "Unsupported JUnit root element '$($root.LocalName)' in report: $junit"
        }

        if ($suiteNodes.Count -eq 0) {
            throw "No test suites were found in the JUnit report: $junit"
        }

        $testCounts = @{ Tests = 0; Failures = 0; Errors = 0; Skipped = 0 }

        foreach ($suiteNode in $suiteNodes) {
            foreach ($metric in @('Tests', 'Failures', 'Errors', 'Skipped')) {
                $metricValue = 0
                [void][int]::TryParse(
                    $suiteNode.GetAttribute($metric.ToLowerInvariant()),
                    [ref]$metricValue
                )
                $testCounts[$metric] += $metricValue
            }
        }

        $script:TestSummaries.Add([pscustomobject]@{
            Configuration = $TestConfig
            Tests = $testCounts.Tests
            Failures = $testCounts.Failures
            Errors = $testCounts.Errors
            Skipped = $testCounts.Skipped
            TestSuites = $suiteNodes.Count
            JUnitReport = $junit
        }) | Out-Null
    }
    catch {
        $reportFailure = $_
    }

    if ($null -ne $testFailure) {
        if ($null -ne $reportFailure) {
            Write-Host "WARNING: JUnit parsing also failed: $($reportFailure.Exception.Message)"
        }
        throw $testFailure
    }

    if ($null -ne $reportFailure) {
        throw $reportFailure
    }
}
function Invoke-Application {
    param([string]$RunConfig)
    $candidates = @(
        (Join-Path $script:SourceSnapshotRoot "InputSource/build-package/$RunConfig/InputSourceApp.exe"),
        (Join-Path $script:BuildPath "$RunConfig/InputSourceApp.exe")
    )
    $executable = $null
    foreach ($candidate in $candidates) {
        if (-not (Test-Path -LiteralPath $candidate -PathType Leaf)) {
            continue
        }
        $candidateDirectory = Split-Path -Parent $candidate
        $platformPlugin = Join-Path $candidateDirectory 'platforms/qwindows.dll'
        $qtConfiguration = Join-Path $candidateDirectory 'qt.conf'
        if ((Test-Path -LiteralPath $platformPlugin -PathType Leaf) -and
            (Test-Path -LiteralPath $qtConfiguration -PathType Leaf)) {
            $executable = $candidate
            break
        }
    }
    if (-not $executable) {
        throw "A standalone $RunConfig application package was not found. Build the application and verify that qt.conf and platforms/qwindows.dll are deployed."
    }
    $workingDirectory = Split-Path -Parent $executable
    $pluginDirectory = Join-Path $workingDirectory 'platforms'
    $previousPluginPath = $env:QT_QPA_PLATFORM_PLUGIN_PATH
    try {
        # Override stale Qt plugin paths inherited from the calling shell.
        $env:QT_QPA_PLATFORM_PLUGIN_PATH = $pluginDirectory
        $process = Start-Process -FilePath $executable -WorkingDirectory $workingDirectory -PassThru
    } finally {
        if ($null -eq $previousPluginPath) {
            Remove-Item Env:QT_QPA_PLATFORM_PLUGIN_PATH -ErrorAction SilentlyContinue
        } else {
            $env:QT_QPA_PLATFORM_PLUGIN_PATH = $previousPluginPath
        }
    }
    Write-StepOutput -Lines @("Started standalone InputSourceApp: $executable", "Working directory: $workingDirectory", "Qt platform plugins: $pluginDirectory", "Process ID: $($process.Id)")
}

function Write-RunReport {
    try {
        $branch = Get-GitValue -GitArguments @('branch', '--show-current')
        $commit = Get-GitValue -GitArguments @('rev-parse', 'HEAD')

        $summary = [pscustomobject]@{
            SchemaVersion = 1
            RunId = $script:RunId
            Timestamp = (Get-Date).ToString('o')
            OverallStatus = $script:OverallStatus
            ExitCode = $script:ExitCode
            Action = $Action
            Configuration = $Configuration
            BuildBackend = $script:EffectiveBuildBackend
            Repository = $script:RepoRoot
            Branch = $branch
            Commit = $commit
            BuildDirectory = $script:BuildPath
            SourceSnapshotDirectory = $script:SourceSnapshotRoot
            Tests = @($script:TestSummaries)
            GitHub = [pscustomobject]@{
                Ref = $env:GITHUB_REF
                Sha = $env:GITHUB_SHA
                RunId = $env:GITHUB_RUN_ID
            }
            Results = @($script:Results)
        }

        $jsonPath = Join-Path $script:ReportPath ($script:RunStamp + '-summary.json')
        $textPath = Join-Path $script:ReportPath ($script:RunStamp + '-summary.txt')

        try {
            $summary | ConvertTo-Json -Depth 8 |
                Set-Content -LiteralPath $jsonPath -Encoding UTF8
        }
        catch {
            Write-Warning "JSON report could not be written: $($_.Exception.Message)"
        }

        $lines = [System.Collections.Generic.List[string]]::new()
        $lines.Add("Run ID: $script:RunId")
        $lines.Add("Action: $Action")
        $lines.Add("Repository: $script:RepoRoot")
        $lines.Add("Branch: $branch")
        $lines.Add("Commit: $commit")
        $lines.Add("Build backend: $script:EffectiveBuildBackend")
        $lines.Add("Build directory: $script:BuildPath")
        $lines.Add("Source snapshot: $script:SourceSnapshotRoot")
        $lines.Add('')

        foreach ($result in $script:Results) {
            $lines.Add(('{0,-24} {1,-5} {2,8}s  {3}' -f $result.Name, $result.Status, $result.DurationSeconds, $result.Message))
        }

        $overall = $script:OverallStatus

        $lines.Add("OVERALL: $overall")
        $lines.Add("JSON report: $jsonPath")
        $lines.Add("Text report: $textPath")

        try {
            $lines | Set-Content -LiteralPath $textPath -Encoding UTF8
            Write-Host ([Environment]::NewLine + ($lines -join [Environment]::NewLine))
        }
        catch {
            Write-Warning "Text report could not be written: $($_.Exception.Message)"
        }
    }
    catch {
        Write-Warning "Run report generation failed; the original operation result will be preserved: $($_.Exception.Message)"
    }
}
function Show-LatestReport {
    $latest = Get-ChildItem -LiteralPath $script:ReportPath -Filter '*-summary.txt' -File |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1
    if (-not $latest) {
        Write-Host "No reports found in $script:ReportPath"
        return
    }
    Get-Content -LiteralPath $latest.FullName
}

New-Item -ItemType Directory -Force -Path $script:WorkspaceRoot | Out-Null
$lockPath = Join-Path $script:WorkspaceRoot 'workspace.lock'
try {
    $script:WorkspaceLock = [System.IO.File]::Open(
        $lockPath,
        [System.IO.FileMode]::OpenOrCreate,
        [System.IO.FileAccess]::ReadWrite,
        [System.IO.FileShare]::None
    )
} catch {
    throw "Workspace is already locked by another run or cannot be locked: $lockPath. $($_.Exception.Message)"
}
$locationPushed = $false
try {
    Push-Location $script:RepoRoot
    $locationPushed = $true
    switch ($Action) {
        'status' {
            [void](Invoke-Step -Name 'Repository status' -Operation {
                $git = Get-Command git -ErrorAction Stop
                Invoke-Native -Executable $git.Source -Arguments @('-C', $script:RepoRoot, 'status', '--short', '--branch')

                $headPath = & $git.Source -C $script:RepoRoot rev-parse --git-path HEAD 2>$null
                $headFile = Join-Path $script:RepoRoot $headPath
                $hasCommit = $false

                if (Test-Path -LiteralPath $headFile -PathType Leaf) {
                    $headContent = (Get-Content -LiteralPath $headFile -Raw).Trim()
                    if ($headContent -match '^[0-9a-fA-F]{40,64}$') {
                        $hasCommit = $true
                    }
                    elseif ($headContent -match '^ref: (.+)$') {
                        $refPath = Join-Path (Join-Path $script:RepoRoot '.git') $Matches[1]
                        $packedRefs = Join-Path (Join-Path $script:RepoRoot '.git') 'packed-refs'
                        if ((Test-Path -LiteralPath $refPath -PathType Leaf) -or
                            ((Test-Path -LiteralPath $packedRefs -PathType Leaf) -and
                             (Select-String -LiteralPath $packedRefs -Pattern ("^[0-9a-fA-F]{40,64} " + [regex]::Escape($Matches[1]) + "$") -Quiet))) {
                            $hasCommit = $true
                        }
                    }
                }

                if ($hasCommit) {
                    Invoke-Native -Executable $git.Source -Arguments @('-C', $script:RepoRoot, 'log', '-1', '--format=%H%n%s%n%cI')
                } else {
                    Write-Host 'No commits yet.'
                }
            })
        }
        'configure' {
            [void](Invoke-Step -Name 'CMake configure' -Operation { Invoke-Configure })
        }
        'build' {
            [void](Invoke-Step -Name "$Configuration build" -Operation { Invoke-Build -BuildConfig $Configuration })
        }
        'test' {
            [void](Invoke-Step -Name "$Configuration CTest" -Operation { Invoke-Test -TestConfig $Configuration })
        }
        'run' {
            [void](Invoke-Step -Name "Run $Configuration application" -Operation { Invoke-Application -RunConfig $Configuration })
        }
        'report' {
            Show-LatestReport
        }
        'validate' {
            $continue = Invoke-Step -Name 'CMake configure' -Operation { Invoke-Configure }
            if ($continue) { $continue = Invoke-Step -Name 'Debug build' -Operation { Invoke-Build -BuildConfig 'Debug' } }
            if ($continue) { $continue = Invoke-Step -Name 'Debug CTest' -Operation { Invoke-Test -TestConfig 'Debug' } }
            if ($continue) { $continue = Invoke-Step -Name 'Release build' -Operation { Invoke-Build -BuildConfig 'Release' } }
            if ($continue) { $continue = Invoke-Step -Name 'Release CTest' -Operation { Invoke-Test -TestConfig 'Release' } }
        }
    }
}
finally {
    try {
        if ($locationPushed) {
            try {
                Pop-Location
            } catch {
                Write-Host "WARNING: Could not restore the previous location: $($_.Exception.Message)"
            }
        }
        if ($Action -ne 'report') {
            $script:OverallStatus = if (@($script:Results | Where-Object Status -eq 'FAIL').Count -eq 0) {
                'SUCCESS'
            } else {
                'FAILED'
            }
            $script:ExitCode = if ($script:OverallStatus -eq 'SUCCESS') { 0 } else { 1 }
            Write-RunReport
        }
    } finally {
        if ($null -ne $script:WorkspaceLock) {
            try {
                $script:WorkspaceLock.Dispose()
            } catch {
                Write-Host "WARNING: Could not dispose the workspace lock: $($_.Exception.Message)"
            } finally {
                $script:WorkspaceLock = $null
            }
        }
    }
}

if ($Action -ne 'report' -and $script:ExitCode -ne 0) {
    exit $script:ExitCode
}

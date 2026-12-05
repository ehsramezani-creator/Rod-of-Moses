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
    [string]$RepoRoot,
    [ValidateSet('Local', 'GitHubActions', 'TestFixture')]
    [string]$ExecutionMode = 'Local'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$reportHelper = Join-Path $PSScriptRoot 'automation-report.ps1'
if (-not (Test-Path -LiteralPath $reportHelper -PathType Leaf)) { throw "Shared report helper was not found: $reportHelper" }
. $reportHelper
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
$script:RepoRoot = Assert-RomExecutionRoot -RepositoryRoot ([System.IO.Path]::GetFullPath(($repoTopLevel | Out-String).Trim())) -Mode $ExecutionMode
if (-not (Test-Path -LiteralPath (Join-Path $script:RepoRoot 'InputSource/CMakeLists.txt') -PathType Leaf)) {
    throw "InputSource/CMakeLists.txt was not found in repository: $script:RepoRoot"
}

# Keep one stable source/build identity so configure, build, test, and run
# remain usable as separate actions. Serialize local LDM invocations to prevent
# concurrent snapshot updates or CMake/MSBuild access to the shared build tree.
$script:RunStamp = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N')
$script:WorkspaceRoot = Join-Path $env:LOCALAPPDATA 'RodOfMoses-LDM'
if (-not (Test-Path -LiteralPath $script:WorkspaceRoot -PathType Container)) {
    New-Item -ItemType Directory -Path $script:WorkspaceRoot -Force -ErrorAction Stop | Out-Null
}
if ([string]::IsNullOrWhiteSpace($BuildDirectory)) {
    # Keep persistent MSBuild intermediates outside both the repository and Windows TEMP.
    $BuildDirectory = Join-Path $script:WorkspaceRoot 'build'
    Write-Host "Using stable local build directory: $BuildDirectory"
}
if ([System.IO.Path]::IsPathRooted($BuildDirectory)) {
    $script:BuildPath = [System.IO.Path]::GetFullPath($BuildDirectory)
} else {
    $script:BuildPath = [System.IO.Path]::GetFullPath((Join-Path $script:RepoRoot $BuildDirectory))
}
function Test-PathWithin {
    param([string]$Path, [string]$Parent)
    $prefix = $Parent.TrimEnd([System.IO.Path]::DirectorySeparatorChar, [System.IO.Path]::AltDirectorySeparatorChar) + [System.IO.Path]::DirectorySeparatorChar
    return $Path.Equals($Parent, [System.StringComparison]::OrdinalIgnoreCase) -or
        $Path.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)
}
if ((Test-PathWithin -Path $script:BuildPath -Parent $script:RepoRoot) -or
    (Test-PathWithin -Path $script:RepoRoot -Parent $script:BuildPath)) {
    throw "BuildDirectory must be separate from the repository and must not contain it. Repository: $script:RepoRoot; Build: $script:BuildPath"
}
$script:SourceSnapshotRoot = $null
if ([string]::IsNullOrWhiteSpace($ReportDirectory)) {
    $ReportDirectory = Join-Path $script:BuildPath 'automation-reports'
}
if ([System.IO.Path]::IsPathRooted($ReportDirectory)) {
    $script:ReportPath = [System.IO.Path]::GetFullPath($ReportDirectory)
} else {
    $script:ReportPath = [System.IO.Path]::GetFullPath((Join-Path $script:RepoRoot $ReportDirectory))
}
if ((Test-PathWithin -Path $script:ReportPath -Parent $script:RepoRoot) -or
    (Test-PathWithin -Path $script:RepoRoot -Parent $script:ReportPath)) {
    throw "ReportDirectory must be separate from the repository. Repository: $script:RepoRoot; Reports: $script:ReportPath"
}
$script:SourceSnapshotRoot = Join-Path $script:WorkspaceRoot 'source-snapshot'
if ((Test-PathWithin -Path $script:SourceSnapshotRoot -Parent $script:BuildPath) -or
    (Test-PathWithin -Path $script:BuildPath -Parent $script:SourceSnapshotRoot)) {
    throw "Source snapshot and CMake build directories must be separate. Snapshot: $script:SourceSnapshotRoot; Build: $script:BuildPath"
}

$script:WorkspaceLock = $null
$lockPath = Join-Path $script:WorkspaceRoot 'rod-dev.lock'
try {
    $script:WorkspaceLock = [System.IO.File]::Open(
        $lockPath,
        [System.IO.FileMode]::OpenOrCreate,
        [System.IO.FileAccess]::ReadWrite,
        [System.IO.FileShare]::None
    )
} catch {
    throw "Another rod-dev operation is using the local automation workspace. Wait for it to finish, then retry. Lock: $lockPath"
}
$script:RunId = [guid]::NewGuid().ToString('N')
$script:RunStarted = Get-Date
$script:RunStartedUtc = Get-RomUtcTimestamp
$script:LastNativeExitCode = 0
$script:ReportWriteFailed = $false
$script:NativeLogPaths = [System.Collections.Generic.List[string]]::new()
$script:Results = [System.Collections.Generic.List[object]]::new()
$script:CurrentLog = $null
$script:TestSummaries = [System.Collections.Generic.List[object]]::new()
$script:SourceSnapshotFileCount = 0
$script:SourceSnapshotInvalidatedFiles = 0
$script:LastNativeProcessDurationSeconds = $null
$script:LastNativeStdoutPath = $null
$script:LastNativeStderrPath = $null
$script:PerformanceDiagnostics = [ordered]@{
    Runner = [ordered]@{ OS = $env:RUNNER_OS; Architecture = $env:RUNNER_ARCH; ImageOS = $env:ImageOS; ImageVersion = $env:ImageVersion }
    Toolchain = [ordered]@{ PowerShellVersion = $PSVersionTable.PSVersion.ToString(); GitVersion = $null; VcpkgRevision = $null; VcpkgBaseline = $null; ManifestSha256 = $null }
    Cache = [ordered]@{ Classification = 'UNAVAILABLE'; ExactHit = $null; PrimaryKey = $null; MatchedKey = $null }
    SourceSnapshot = [ordered]@{ DurationSeconds = $null; FileCount = 0; InvalidatedFiles = $null }
    Vcpkg = [ordered]@{ RestoredPackageCount = $null; BinaryRestoreSeconds = $null; ManifestInstallSeconds = $null; OutputLogPath = $null; OutputErrorLogPath = $null }
    CMake = [ordered]@{ Version = $null; ProcessWallSeconds = $null; ConfigureReportedSeconds = $null; GenerateReportedSeconds = $null; Generator = $null; VisualStudioInstance = $null; PlatformToolset = $null; CxxCompiler = $null; TraceStatus = 'NOT_REQUESTED'; TracePath = $null; TraceSizeBytes = $null; OutputLogPath = $null; OutputErrorLogPath = $null; CxxCompilerFileVersion = $null }
}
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

    $token = [guid]::NewGuid().ToString('N')
    $stdoutPath = Join-Path $script:ReportPath ($script:RunStamp + '-' + $token + '-stdout.log')
    $stderrPath = Join-Path $script:ReportPath ($script:RunStamp + '-' + $token + '-stderr.log')
    $script:NativeLogPaths.Add($stdoutPath) | Out-Null
    $script:NativeLogPaths.Add($stderrPath) | Out-Null

    $previousPreference = $ErrorActionPreference
    $nativeWatch = [System.Diagnostics.Stopwatch]::StartNew()
    try {
        $ErrorActionPreference = 'Continue'
        & $Executable @Arguments 1> $stdoutPath 2> $stderrPath
        $exitCode = $LASTEXITCODE
    }
    finally {
        $nativeWatch.Stop()
        $script:LastNativeProcessDurationSeconds = [math]::Round($nativeWatch.Elapsed.TotalSeconds, 3)
        $script:LastNativeStdoutPath = $stdoutPath
        $script:LastNativeStderrPath = $stderrPath
        $ErrorActionPreference = $previousPreference
    }

    $stdout = @()
    $stderr = @()

    if (Test-Path -LiteralPath $stdoutPath) {
        $stdout = @(Get-Content -LiteralPath $stdoutPath)
    }

    if (Test-Path -LiteralPath $stderrPath) {
        $stderr = @(Get-Content -LiteralPath $stderrPath)
    }

    Write-StepOutput -Lines @($stdout + $stderr)

    $script:LastNativeExitCode = $exitCode
    if ($exitCode -ne 0) {
        $nativeError = New-Object System.InvalidOperationException("$Executable failed with exit code $exitCode.")
        $nativeError.Data['NativeExitCode'] = $exitCode
        throw $nativeError
    }
}

function Invoke-Step {
    param(
        [Parameter(Mandatory = $true)][string]$Name,
        [Parameter(Mandatory = $true)][scriptblock]$Operation
    )
    $started = Get-Date
    $startedUtc = Get-RomUtcTimestamp
    $script:LastNativeExitCode = 0
    $script:CurrentLog = Join-Path $script:ReportPath ($script:RunStamp + '-' + ($Name -replace '[^A-Za-z0-9-]', '-') + '.log')
    Write-Host ([Environment]::NewLine + "=== $Name ===")
    $status = 'PASS'
    $message = 'Completed.'
    try {
        & $Operation
    } catch {
        $status = 'FAIL'
        $message = $_.Exception.Message
        $nativeCode = $_.Exception.Data['NativeExitCode']
        if ($null -ne $nativeCode) { $script:LastNativeExitCode = [int]$nativeCode } else { $script:LastNativeExitCode = 1 }
        Write-Host "ERROR: $message" -ForegroundColor Red
        if ($script:CurrentLog) {
            Add-Content -LiteralPath $script:CurrentLog -Value ("ERROR: " + $message) -Encoding UTF8
        }
    }
    $completed = Get-Date
    $completedUtc = Get-RomUtcTimestamp
    $duration = [math]::Round(($completed - $started).TotalSeconds, 2)
    $script:Results.Add([pscustomobject]@{
        Name = $Name
        Status = $status
        StartedAtUtc = $startedUtc
        CompletedAtUtc = $completedUtc
        DurationSeconds = $duration
        ExitCode = if ($status -eq 'PASS') { 0 } else { $script:LastNativeExitCode }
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

function Copy-TrackedSourceFiles {
    $git = Get-Command git -ErrorAction Stop
    $trackedPaths = & $git.Source -C $script:RepoRoot ls-files --cached --full-name -- InputSource Adaptor Algorithms 2>$null
    $gitExitCode = $LASTEXITCODE
    if ($gitExitCode -ne 0) { throw "git ls-files failed while preparing the source snapshot (exit $gitExitCode)." }
    $copiedFiles = 0
    foreach ($trackedPathValue in @($trackedPaths)) {
        $relativePath = [string]$trackedPathValue
        if ($relativePath.Length -eq 0) { continue }
        $relativePath = $relativePath.Replace('\', '/')
        $segments = $relativePath.Split('/')
        if ($segments[0] -notin @('InputSource', 'Adaptor', 'Algorithms')) { continue }
        $excludedGeneratedDirectory = $false
        for ($segmentIndex = 0; $segmentIndex -lt ($segments.Length - 1); $segmentIndex++) {
            $segment = $segments[$segmentIndex]
            if ($segment -eq '.git' -or $segment -eq '.vs' -or $segment -eq 'build-package' -or $segment -like 'build*') {
                $excludedGeneratedDirectory = $true
                break
            }
        }
        if ($excludedGeneratedDirectory) { continue }
        $sourcePath = Join-Path $script:RepoRoot ($relativePath.Replace('/', [string][System.IO.Path]::DirectorySeparatorChar))
        if (-not (Test-Path -LiteralPath $sourcePath -PathType Leaf)) { throw "Git-tracked source file is missing from the working tree: $relativePath" }
        $destinationPath = Join-Path $script:SourceSnapshotRoot ($relativePath.Replace('/', [string][System.IO.Path]::DirectorySeparatorChar))
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $destinationPath) | Out-Null
        Copy-Item -LiteralPath $sourcePath -Destination $destinationPath -Force
        $copiedFiles++
    }
    if ($copiedFiles -eq 0) { throw 'git ls-files returned no eligible tracked source files for InputSource, Adaptor, or Algorithms.' }
    $script:SourceSnapshotFileCount = $copiedFiles
    Write-StepOutput -Lines @("Copied $copiedFiles Git-tracked source file(s) into the isolated snapshot.")
}

function Get-SourceSnapshotManifest {
    param([Parameter(Mandatory = $true)][string]$Root)

    $rootPath = [System.IO.Path]::GetFullPath($Root)
    $rootPrefix = $rootPath.TrimEnd([char[]]@('\', '/')) + [System.IO.Path]::DirectorySeparatorChar
    $manifest = @{}

    foreach ($file in Get-ChildItem -LiteralPath $rootPath -File -Recurse -Force) {
        $relativePath = $file.FullName.Substring($rootPrefix.Length)
        $relativePath = $relativePath.Replace(
            [System.IO.Path]::AltDirectorySeparatorChar,
            [System.IO.Path]::DirectorySeparatorChar)
        $manifest[$relativePath] = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256 -ErrorAction Stop).Hash
    }

    return $manifest
}

function Write-SourceSnapshotManifest {
    if ($null -eq $script:PendingSourceSnapshotManifest) {
        throw 'The source snapshot manifest was not prepared before CMake configure.'
    }

    $manifestPath = Join-Path $script:BuildPath '.rod-source-snapshot-manifest.json'
    $temporaryPath = "$manifestPath.$($script:RunStamp).tmp"
    $json = ConvertTo-Json -InputObject $script:PendingSourceSnapshotManifest -Depth 3
    [System.IO.File]::WriteAllText($temporaryPath, $json)
    Move-Item -LiteralPath $temporaryPath -Destination $manifestPath -Force -ErrorAction Stop
    Write-StepOutput -Lines @("Recorded source snapshot manifest: $manifestPath")
}

function New-SourceSnapshot {
    # Preserve the previous generated snapshot, then create a clean destination.
    # Copy-SourceTree intentionally skips generated directories; replacing the
    # snapshot prevents skipped or deleted paths from surviving older runs.
    if (Test-Path -LiteralPath $script:SourceSnapshotRoot -PathType Container) {
        $snapshotBackupName = 'source-snapshot-preserved-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N')
        $snapshotBackupPath = Join-Path $script:WorkspaceRoot $snapshotBackupName
        Move-Item -LiteralPath $script:SourceSnapshotRoot -Destination $snapshotBackupPath -ErrorAction Stop
        Write-StepOutput -Lines @("Preserved previous source snapshot: $snapshotBackupPath")
    }
    New-Item -ItemType Directory -Path $script:SourceSnapshotRoot -Force -ErrorAction Stop | Out-Null
    Copy-TrackedSourceFiles

    # InputSource adds the complete Algorithms tree, which owns AlgorithmConnector
    # and the other algorithm modules. Keep the snapshot layout identical to Git.
    foreach ($relativePath in @(
        'InputSource/CMakeLists.txt',
        'Adaptor/CMakeLists.txt',
        'Algorithms/CMakeLists.txt',
        'Algorithms/AlgorithmConnector/CMakeLists.txt'
    )) {
        $requiredPath = Join-Path $script:SourceSnapshotRoot $relativePath
        if (-not (Test-Path -LiteralPath $requiredPath -PathType Leaf)) {
            throw "Source snapshot is missing required project file: $requiredPath"
        }
    }
    $snapshotCMake = Join-Path $script:SourceSnapshotRoot 'InputSource/CMakeLists.txt'
    if (-not (Test-Path -LiteralPath $snapshotCMake -PathType Leaf)) {
        throw "Source snapshot is incomplete: $snapshotCMake"
    }

    # The persistent CMake build tree can outlive a replaced source snapshot.
    # Compare content, not copied file timestamps: changed headers must become
    # newer than existing MSBuild objects so dependent translation units rebuild.
    $manifestPath = Join-Path $script:BuildPath '.rod-source-snapshot-manifest.json'
    $previousManifest = @{}
    $hasPreviousManifest = $false
    if (Test-Path -LiteralPath $manifestPath -PathType Leaf) {
        try {
            $storedManifest = Get-Content -LiteralPath $manifestPath -Raw -ErrorAction Stop |
                ConvertFrom-Json -ErrorAction Stop
            foreach ($property in $storedManifest.PSObject.Properties) {
                $previousManifest[$property.Name] = [string]$property.Value
            }
            $hasPreviousManifest = $true
        } catch {
            Write-StepOutput -Lines @("Existing source snapshot manifest is unreadable; all source dependencies will be invalidated: $manifestPath")
        }
    }

    $currentManifest = Get-SourceSnapshotManifest -Root $script:SourceSnapshotRoot
    $script:SourceSnapshotInvalidatedFiles = 0
    $dependencyTimestamp = [DateTime]::UtcNow.AddSeconds(2)
    foreach ($entry in $currentManifest.GetEnumerator()) {
        $changed = -not $hasPreviousManifest
        if ($hasPreviousManifest) {
            $changed = -not $previousManifest.ContainsKey($entry.Key) -or
                $previousManifest[$entry.Key] -ne $entry.Value
        }
        if ($changed) {
            $sourcePath = Join-Path $script:SourceSnapshotRoot $entry.Key
            [System.IO.File]::SetLastWriteTimeUtc($sourcePath, $dependencyTimestamp)
            $script:SourceSnapshotInvalidatedFiles++
        }
    }
    $script:PendingSourceSnapshotManifest = $currentManifest

    Write-StepOutput -Lines @(
        "Isolated source snapshot: $script:SourceSnapshotRoot",
        "Incremental dependency invalidation: $script:SourceSnapshotInvalidatedFiles changed/new source file(s)."
    )
}

function Get-CMakeCacheValue {
    param([Parameter(Mandatory = $true)][string]$CachePath,[Parameter(Mandatory = $true)][string]$Name)
    if (-not (Test-Path -LiteralPath $CachePath -PathType Leaf)) { return $null }
    $pattern = '^' + [regex]::Escape($Name) + ':[^=]*=(.*)$'
    foreach ($line in [System.IO.File]::ReadLines($CachePath)) {
        if ($line -match $pattern) { return $Matches[1] }
    }
    return $null
}

function Invoke-Configure {
    $cmake = Get-Command cmake -ErrorAction Stop
    $script:PerformanceDiagnostics.Runner.OS = $env:RUNNER_OS
    $script:PerformanceDiagnostics.Runner.Architecture = $env:RUNNER_ARCH
    $script:PerformanceDiagnostics.Runner.ImageOS = $env:ImageOS
    $script:PerformanceDiagnostics.Runner.ImageVersion = $env:ImageVersion

    try {
        $git = Get-Command git -ErrorAction Stop
        $gitVersion = & $git.Source --version 2>$null
        if ($LASTEXITCODE -eq 0) { $script:PerformanceDiagnostics.Toolchain.GitVersion = ([string]$gitVersion).Trim() }
    } catch { Write-StepOutput -Lines @("Git version diagnostic unavailable: $($_.Exception.Message)") }

    $manifestPath = Join-Path $script:RepoRoot 'InputSource/vcpkg.json'
    if (Test-Path -LiteralPath $manifestPath -PathType Leaf) {
        $script:PerformanceDiagnostics.Toolchain.ManifestSha256 = (Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash
        try {
            $manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
            $script:PerformanceDiagnostics.Toolchain.VcpkgBaseline = [string]$manifest.'builtin-baseline'
        } catch { Write-StepOutput -Lines @("Could not read vcpkg manifest baseline: $($_.Exception.Message)") }
    }

    $selectedVcpkgRoot = if (-not [string]::IsNullOrWhiteSpace($VcpkgRoot)) { $VcpkgRoot } else { $env:VCPKG_INSTALLATION_ROOT }
    if (-not [string]::IsNullOrWhiteSpace($selectedVcpkgRoot) -and (Test-Path -LiteralPath $selectedVcpkgRoot -PathType Container)) {
        try {
            $git = Get-Command git -ErrorAction Stop
            $revision = & $git.Source -C $selectedVcpkgRoot rev-parse HEAD 2>$null
            if ($LASTEXITCODE -eq 0) { $script:PerformanceDiagnostics.Toolchain.VcpkgRevision = ([string]$revision).Trim() }
        } catch { Write-StepOutput -Lines @("Could not read vcpkg revision: $($_.Exception.Message)") }
    }

    $primaryKey = [string]$env:ROD_VCPKG_CACHE_PRIMARY_KEY
    $matchedKey = [string]$env:ROD_VCPKG_CACHE_MATCHED_KEY
    $exactHit = [string]$env:ROD_VCPKG_CACHE_EXACT_HIT
    $classification = if ($exactHit -eq 'true') { 'EXACT_HIT' } elseif (-not [string]::IsNullOrWhiteSpace($matchedKey)) { 'PREFIX_RESTORE' } elseif (-not [string]::IsNullOrWhiteSpace($primaryKey)) { 'MISS' } else { 'UNAVAILABLE' }
    $script:PerformanceDiagnostics.Cache.Classification = $classification
    $script:PerformanceDiagnostics.Cache.ExactHit = $exactHit
    $script:PerformanceDiagnostics.Cache.PrimaryKey = $primaryKey
    $script:PerformanceDiagnostics.Cache.MatchedKey = $matchedKey

    $versionOutput = @(& $cmake.Source --version 2>&1)
    if ($versionOutput.Count -gt 0) { $script:PerformanceDiagnostics.CMake.Version = ([string]$versionOutput[0]).Trim() }

    $snapshotWatch = [System.Diagnostics.Stopwatch]::StartNew()
    try {
        New-SourceSnapshot
    } finally {
        $snapshotWatch.Stop()
        $script:PerformanceDiagnostics.SourceSnapshot.DurationSeconds = [math]::Round($snapshotWatch.Elapsed.TotalSeconds, 3)
        $script:PerformanceDiagnostics.SourceSnapshot.FileCount = $script:SourceSnapshotFileCount
        $script:PerformanceDiagnostics.SourceSnapshot.InvalidatedFiles = $script:SourceSnapshotInvalidatedFiles
    }

    $source = Join-Path $script:SourceSnapshotRoot 'InputSource'
    if (-not (Test-Path (Join-Path $source 'CMakeLists.txt'))) { throw "CMake source directory was not found: $source" }
    $cachePath = Join-Path $script:BuildPath 'CMakeCache.txt'
    if (Test-Path -LiteralPath $cachePath -PathType Leaf) {
        $cacheEntry = Get-Content -LiteralPath $cachePath |
            Where-Object { $_ -match '^CMAKE_HOME_DIRECTORY:INTERNAL=' } |
            Select-Object -First 1
        $cachedSource = if ($cacheEntry) { $cacheEntry.Substring('CMAKE_HOME_DIRECTORY:INTERNAL='.Length) } else { $null }
        if ([string]::IsNullOrWhiteSpace($cachedSource)) { throw "BuildDirectory contains a CMake cache without a readable CMAKE_HOME_DIRECTORY entry: $cachePath" }
        $currentSource = [System.IO.Path]::GetFullPath($source)
        $cachedSource = [System.IO.Path]::GetFullPath($cachedSource)
        if (-not $cachedSource.Equals($currentSource, [System.StringComparison]::OrdinalIgnoreCase)) {
            throw "BuildDirectory is already configured for a different source snapshot. Supply a fresh BuildDirectory for this run. Existing cache: $cachePath; cached source: $cachedSource; current source: $currentSource"
        }
    }

    $arguments = @('-S', $source, '-B', $script:BuildPath)
    $selectedVcpkg = $VcpkgRoot
    if ([string]::IsNullOrWhiteSpace($selectedVcpkg)) { $selectedVcpkg = $env:VCPKG_INSTALLATION_ROOT }
    if (-not [string]::IsNullOrWhiteSpace($selectedVcpkg)) {
        $toolchain = Join-Path $selectedVcpkg 'scripts/buildsystems/vcpkg.cmake'
        if (-not (Test-Path $toolchain)) { throw "vcpkg toolchain file was not found: $toolchain" }
        $arguments += "-DCMAKE_TOOLCHAIN_FILE=$toolchain"
        $arguments += '-DVCPKG_TARGET_TRIPLET=x64-windows'
        $env:VCPKG_ROOT = $selectedVcpkg
    }
    if (-not [string]::IsNullOrWhiteSpace($VcpkgDownloads)) {
        if (-not (Test-Path $VcpkgDownloads)) { throw "VCPKG_DOWNLOADS directory was not found: $VcpkgDownloads" }
        $env:VCPKG_DOWNLOADS = $VcpkgDownloads
    }
    $arguments += '-DINPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT=ON'

    $profileRequested = $env:ROD_CMAKE_PROFILE -eq '1'
    $versionMatch = [regex]::Match([string]$script:PerformanceDiagnostics.CMake.Version, '(\d+\.\d+(?:\.\d+)?)')
    if ($profileRequested -and $versionMatch.Success -and ([version]$versionMatch.Groups[1].Value -ge [version]'3.18')) {
        $tracePath = Join-Path $script:ReportPath ($script:RunStamp + '-cmake-google-trace.json')
        $arguments += '--profiling-format=google-trace'
        $arguments += "--profiling-output=$tracePath"
        $script:PerformanceDiagnostics.CMake.TraceStatus = 'REQUESTED'
        $script:PerformanceDiagnostics.CMake.TracePath = $tracePath
    } elseif ($profileRequested) {
        $script:PerformanceDiagnostics.CMake.TraceStatus = 'UNSUPPORTED_CMAKE_VERSION'
    }

    try {
        Invoke-Native -Executable $cmake.Source -Arguments $arguments
    } finally {
        $script:PerformanceDiagnostics.CMake.ProcessWallSeconds = $script:LastNativeProcessDurationSeconds
        $script:PerformanceDiagnostics.CMake.OutputLogPath = $script:LastNativeStdoutPath
        $script:PerformanceDiagnostics.Vcpkg.OutputLogPath = $script:LastNativeStdoutPath
        $script:PerformanceDiagnostics.CMake.OutputErrorLogPath = $script:LastNativeStderrPath
        $script:PerformanceDiagnostics.Vcpkg.OutputErrorLogPath = $script:LastNativeStderrPath
        $cmakeLog = ''
        foreach ($logPath in @($script:LastNativeStdoutPath, $script:LastNativeStderrPath)) {
            if (-not [string]::IsNullOrWhiteSpace($logPath) -and (Test-Path -LiteralPath $logPath -PathType Leaf)) {
                $cmakeLog += [System.IO.File]::ReadAllText($logPath) + [Environment]::NewLine
            }
        }
        $configureMatch = [regex]::Match($cmakeLog, 'Configuring done \(([\d.]+)s\)')
        if ($configureMatch.Success) { $script:PerformanceDiagnostics.CMake.ConfigureReportedSeconds = [double]$configureMatch.Groups[1].Value }
        $generateMatch = [regex]::Match($cmakeLog, 'Generating done \(([\d.]+)s\)')
        if ($generateMatch.Success) { $script:PerformanceDiagnostics.CMake.GenerateReportedSeconds = [double]$generateMatch.Groups[1].Value }
        $restoreMatch = [regex]::Match($cmakeLog, '(?i)Restored\s+(\d+)\s+package(?:\(s\)|s)?\s+from\s+.+?\s+in\s+([\d.]+)\s*s')
        if ($restoreMatch.Success) {
            $script:PerformanceDiagnostics.Vcpkg.RestoredPackageCount = [int]$restoreMatch.Groups[1].Value
            $script:PerformanceDiagnostics.Vcpkg.BinaryRestoreSeconds = [double]$restoreMatch.Groups[2].Value
        }
        $installMatch = [regex]::Match($cmakeLog, '(?i)All requested installations completed successfully in:\s*([\d.]+)\s*s')
        if ($installMatch.Success) { $script:PerformanceDiagnostics.Vcpkg.ManifestInstallSeconds = [double]$installMatch.Groups[1].Value }

        $script:PerformanceDiagnostics.CMake.Generator = Get-CMakeCacheValue -CachePath $cachePath -Name 'CMAKE_GENERATOR'
        $script:PerformanceDiagnostics.CMake.VisualStudioInstance = Get-CMakeCacheValue -CachePath $cachePath -Name 'CMAKE_GENERATOR_INSTANCE'
        $script:PerformanceDiagnostics.CMake.PlatformToolset = Get-CMakeCacheValue -CachePath $cachePath -Name 'CMAKE_VS_PLATFORM_TOOLSET'
        $script:PerformanceDiagnostics.CMake.CxxCompiler = Get-CMakeCacheValue -CachePath $cachePath -Name 'CMAKE_CXX_COMPILER'
        $compilerPath = $script:PerformanceDiagnostics.CMake.CxxCompiler
        if (-not [string]::IsNullOrWhiteSpace($compilerPath) -and (Test-Path -LiteralPath $compilerPath -PathType Leaf)) {
            $script:PerformanceDiagnostics.CMake.CxxCompilerFileVersion = (Get-Item -LiteralPath $compilerPath).VersionInfo.FileVersion
        }

        if ($script:PerformanceDiagnostics.CMake.TraceStatus -eq 'REQUESTED') {
            if (Test-Path -LiteralPath $script:PerformanceDiagnostics.CMake.TracePath -PathType Leaf) {
                $traceFile = Get-Item -LiteralPath $script:PerformanceDiagnostics.CMake.TracePath
                $script:PerformanceDiagnostics.CMake.TraceSizeBytes = $traceFile.Length
                $script:PerformanceDiagnostics.CMake.TraceStatus = if ($traceFile.Length -gt 0) { 'GENERATED' } else { 'EMPTY' }
            } else {
                $script:PerformanceDiagnostics.CMake.TraceStatus = 'NOT_GENERATED'
            }
        }
    }

    Write-StepOutput -Lines @(
        "Source snapshot duration: $($script:PerformanceDiagnostics.SourceSnapshot.DurationSeconds) sec ($($script:PerformanceDiagnostics.SourceSnapshot.FileCount) files; $($script:PerformanceDiagnostics.SourceSnapshot.InvalidatedFiles) invalidated).",
        "CMake process wall time: $($script:PerformanceDiagnostics.CMake.ProcessWallSeconds) sec.",
        "vcpkg cache classification: $($script:PerformanceDiagnostics.Cache.Classification); restored key: $($script:PerformanceDiagnostics.Cache.MatchedKey)",
        "vcpkg restored packages: $($script:PerformanceDiagnostics.Vcpkg.RestoredPackageCount); binary restore: $($script:PerformanceDiagnostics.Vcpkg.BinaryRestoreSeconds) sec; manifest install: $($script:PerformanceDiagnostics.Vcpkg.ManifestInstallSeconds) sec.",
        "CMake trace: $($script:PerformanceDiagnostics.CMake.TraceStatus); $($script:PerformanceDiagnostics.CMake.TracePath)"
    )
    Write-SourceSnapshotManifest
}

function Invoke-Build {
    param([string]$BuildConfig)
    if (-not (Test-Path (Join-Path $script:BuildPath 'CMakeCache.txt'))) {
        throw "Build tree is not configured. Run the configure action first."
    }
    $cmake = Get-Command cmake -ErrorAction Stop
    Invoke-Native -Executable $cmake.Source -Arguments @('--build', $script:BuildPath, '--config', $BuildConfig, '--parallel', "$Parallel")
}

function Invoke-Test {
    param([string]$TestConfig)
    if (-not (Test-Path (Join-Path $script:BuildPath 'CTestTestfile.cmake'))) {
        throw "CTest metadata was not found. Configure the build tree first."
    }
    $ctest = Get-Command ctest -ErrorAction Stop
    $junit = Join-Path $script:ReportPath ($script:RunStamp + "-$TestConfig-tests.xml")
    Invoke-Native -Executable $ctest.Source -Arguments @('--test-dir', $script:BuildPath, '-N')
    Invoke-Native -Executable $ctest.Source -Arguments @('--test-dir', $script:BuildPath, '-C', $TestConfig, '--output-on-failure', '--output-junit', $junit)
    $testCounts = Get-RomJUnitSummary -Path @($junit)
    if (-not $testCounts.Available) { throw $testCounts.Error }
    $script:TestSummaries.Add([pscustomobject]@{
        Configuration = $TestConfig
        Tests = $testCounts.Total
        Passed = $testCounts.Passed
        Failures = $testCounts.Failures
        Errors = $testCounts.Errors
        Disabled = $testCounts.Disabled
        Skipped = $testCounts.Skipped
        JUnitReport = $junit
    }) | Out-Null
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
    $branch = Get-GitValue -GitArguments @('branch', '--show-current')
    $commit = Get-GitValue -GitArguments @('rev-parse', 'HEAD')
    $completed = Get-Date
    $completedUtc = Get-RomUtcTimestamp
    $duration = [math]::Round(($completed - $script:RunStarted).TotalSeconds, 2)
    $failed = @($script:Results | Where-Object Status -eq 'FAIL')
    $overall = if ($failed.Count -eq 0) { 'SUCCESS' } else { 'FAILED' }
    $runExitCode = 0
    $failureStage = $null
    $failureMessage = $null
    if ($failed.Count -gt 0) {
        $firstFailure = $failed[0]
        $runExitCode = if ($firstFailure.ExitCode -ne 0) { [int]$firstFailure.ExitCode } else { 1 }
        $failureStage = $firstFailure.Name
        $failureMessage = $firstFailure.Message
    }
    $stageReports = @()
    foreach ($result in $script:Results) {
        $stageStatus = if ($result.Status -eq 'PASS') { 'SUCCESS' } else { 'FAILED' }
        $stageJUnit = $null
        if ($result.Name -match '^(Debug|Release) CTest$') {
            $stageConfig = $Matches[1]
            $matchingTest = @($script:TestSummaries | Where-Object Configuration -eq $stageConfig | Select-Object -Last 1)
            if ($matchingTest.Count -gt 0) { $stageJUnit = $matchingTest[0].JUnitReport }
        }
        $stageReports += New-RomReportStage -Name $result.Name -Status $stageStatus -StartedAtUtc $result.StartedAtUtc -CompletedAtUtc $result.CompletedAtUtc -DurationSeconds $result.DurationSeconds -ExitCode $result.ExitCode -FailureMessage $(if ($result.Status -eq 'FAIL') { $result.Message } else { $null }) -LogPath $result.Log -JUnitPath $stageJUnit
    }
    $testPaths = @($script:TestSummaries | ForEach-Object { $_.JUnitReport })
    if ($testPaths.Count -gt 0) {
        $testAggregate = Get-RomJUnitSummary -Path $testPaths
    } else {
        $testAggregate = [pscustomobject]@{ Available = $false; Total = $null; Passed = $null; Failures = $null; Errors = $null; Disabled = $null; Skipped = $null; JUnitPaths = @(); Error = 'No test stage was executed.' }
    }
    if (-not $testAggregate.Available -and $testPaths.Count -gt 0 -and $runExitCode -eq 0) {
        $runExitCode = 1
        $overall = 'FAILED'
        $failureStage = 'JUnit aggregation'
        $failureMessage = $testAggregate.Error
    }
    $jsonPath = Join-Path $script:ReportPath ($script:RunStamp + '-summary.json')
    $textPath = Join-Path $script:ReportPath ($script:RunStamp + '-summary.txt')
    $tests = [ordered]@{
        Total = $testAggregate.Total
        Passed = $testAggregate.Passed
        Failures = $testAggregate.Failures
        Errors = $testAggregate.Errors
        Disabled = $testAggregate.Disabled
        Skipped = $testAggregate.Skipped
        JUnitPaths = @($testAggregate.JUnitPaths)
        TestSummaries = @($script:TestSummaries)
    }
    $run = [ordered]@{
        RunId = $script:RunId
        StartedAtUtc = $script:RunStartedUtc
        CompletedAtUtc = $completedUtc
        DurationSeconds = $duration
        Repository = [ordered]@{ Root = $script:RepoRoot; Branch = $branch; Commit = $commit }
        Backend = 'Native'
        EntryPoint = 'tools/rod-dev.ps1'
        Action = $Action
        Configuration = if ($Action -eq 'validate') { $null } else { $Configuration }
        Status = $overall
        ExitCode = $runExitCode
        FailureStage = $failureStage
        FailureMessage = $failureMessage
    }
    $artifacts = [ordered]@{
        JsonSummaryPath = $jsonPath
        TextSummaryPath = $textPath
        LogPaths = @($script:Results | ForEach-Object { $_.Log }) + @($script:NativeLogPaths)
        CMakeTracePath = $script:PerformanceDiagnostics.CMake.TracePath
    }
    $summary = New-RomReportV2 -Run $run -Stages $stageReports -Tests $tests -Artifacts $artifacts
    $summary | Add-Member -NotePropertyName PerformanceDiagnostics -NotePropertyValue $script:PerformanceDiagnostics
    $summary | Add-Member -NotePropertyName Timestamp -NotePropertyValue $completedUtc
    $summary | Add-Member -NotePropertyName Action -NotePropertyValue $Action
    $summary | Add-Member -NotePropertyName Configuration -NotePropertyValue $run.Configuration
    $summary | Add-Member -NotePropertyName Repository -NotePropertyValue $script:RepoRoot
    $summary | Add-Member -NotePropertyName Branch -NotePropertyValue $branch
    $summary | Add-Member -NotePropertyName Commit -NotePropertyValue $commit
    $summary | Add-Member -NotePropertyName BuildDirectory -NotePropertyValue $script:BuildPath
    $summary | Add-Member -NotePropertyName SourceSnapshotDirectory -NotePropertyValue $script:SourceSnapshotRoot
    $summary | Add-Member -NotePropertyName TestsLegacy -NotePropertyValue @($script:TestSummaries)
    $summary | Add-Member -NotePropertyName Results -NotePropertyValue @($script:Results)
    $lines = [System.Collections.Generic.List[string]]::new()
    $lines.Add('Schema version: 2')
    $lines.Add("Action: $Action")
    $lines.Add("Repository: $script:RepoRoot")
    $lines.Add("Branch: $branch")
    $lines.Add("Commit: $commit")
    $lines.Add("Build directory: $script:BuildPath")
    $lines.Add("Source snapshot: $script:SourceSnapshotRoot")
    $lines.Add("Source snapshot seconds: $($script:PerformanceDiagnostics.SourceSnapshot.DurationSeconds)")
    $lines.Add("CMake process wall seconds: $($script:PerformanceDiagnostics.CMake.ProcessWallSeconds)")
    $lines.Add("CMake configure/generate seconds: $($script:PerformanceDiagnostics.CMake.ConfigureReportedSeconds) / $($script:PerformanceDiagnostics.CMake.GenerateReportedSeconds)")
    $lines.Add("vcpkg cache: $($script:PerformanceDiagnostics.Cache.Classification); matched key: $($script:PerformanceDiagnostics.Cache.MatchedKey)")
    $lines.Add("vcpkg restored packages/install seconds: $($script:PerformanceDiagnostics.Vcpkg.RestoredPackageCount) / $($script:PerformanceDiagnostics.Vcpkg.ManifestInstallSeconds)")
    $lines.Add("CMake trace: $($script:PerformanceDiagnostics.CMake.TraceStatus); $($script:PerformanceDiagnostics.CMake.TracePath)")
    $lines.Add("Status: $overall")
    $lines.Add("Exit code: $runExitCode")
    foreach ($result in $script:Results) {
        $lines.Add(('{0,-24} {1,-5} {2,8}s  {3}' -f $result.Name, $result.Status, $result.DurationSeconds, $result.Message))
    }
    if ($testAggregate.Available) {
        $lines.Add("Tests: $($testAggregate.Total); Passed: $($testAggregate.Passed); Failures: $($testAggregate.Failures); Errors: $($testAggregate.Errors); Disabled: $($testAggregate.Disabled); Skipped: $($testAggregate.Skipped)")
    } else {
        $lines.Add("Tests: unknown ($($testAggregate.Error))")
    }
    $lines.Add("JSON report: $jsonPath")
    $lines.Add("Text report: $textPath")
    $writeResult = Write-RomReportFiles -Report $summary -JsonPath $jsonPath -TextPath $textPath -TextLines @($lines)
    if (-not $writeResult.Success) {
        Write-Warning "Could not write failure reports: $($writeResult.Error)"
        $script:ReportWriteFailed = $true
    }
    Write-Host ([Environment]::NewLine + ($lines -join [Environment]::NewLine))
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

Push-Location $script:RepoRoot
try {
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
        Pop-Location
        if ($Action -ne 'report') {
            Write-RunReport
        }
    } finally {
        if ($null -ne $script:WorkspaceLock) {
            $script:WorkspaceLock.Dispose()
            $script:WorkspaceLock = $null
        }
    }
}

if ($script:ReportWriteFailed -or @($script:Results | Where-Object Status -eq 'FAIL').Count -gt 0) {
    $failed = @($script:Results | Where-Object Status -eq 'FAIL')
    if ($failed.Count -gt 0 -and $failed[0].ExitCode -ne 0) { exit ([int]$failed[0].ExitCode) }
    exit 1
}

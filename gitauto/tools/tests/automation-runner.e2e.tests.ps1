[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$script:WindowsPowerShellPath = [string](Get-Command powershell.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1 -ExpandProperty Source)

$toolsRoot = Split-Path -Parent $PSScriptRoot
$rodBuild = Join-Path $toolsRoot 'rod-build.ps1'
$rodDev = Join-Path $toolsRoot 'rod-dev.ps1'
foreach ($required in @($rodBuild, $rodDev, (Join-Path $toolsRoot 'automation-report.ps1'))) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Required automation file was not found: $required"
    }
}
. (Join-Path $toolsRoot 'automation-report.ps1')

$fixtureRoot = Join-Path ([System.IO.Path]::GetTempPath()) ('RodOfMoses-RunnerE2E-' + [guid]::NewGuid().ToString('N'))
$mockBin = Join-Path $fixtureRoot 'mock-bin'
$repoRoot = Join-Path $fixtureRoot 'repository'
$buildRoot = Join-Path $fixtureRoot 'build'
$reportRoot = Join-Path $fixtureRoot 'reports'
$localAppData = Join-Path $fixtureRoot 'local-app-data'
$originalPath = $env:PATH
$originalLocalAppData = $env:LOCALAPPDATA
$originalMockExit = $env:ROM_MOCK_EXIT
$originalMockJunit = $env:ROM_MOCK_JUNIT_MODE
$originalMockBuild = $env:ROM_MOCK_BUILD_DIR
$originalMockCmakeStartedFile = $env:ROM_MOCK_CMAKE_STARTED_FILE
$originalGitHubActions = $env:GITHUB_ACTIONS
$originalGitHubWorkspace = $env:GITHUB_WORKSPACE
$originalRunnerOs = $env:RUNNER_OS
$originalGitHubRunId = $env:GITHUB_RUN_ID
$originalGitHubJob = $env:GITHUB_JOB
$lockProcess = $null

function Assert-RunnerTest {
    param([bool]$Condition, [string]$Message)
    if (-not $Condition) { throw "ASSERTION FAILED: $Message" }
    Write-Host "PASS: $Message"
}

function Invoke-RunnerProcess {
    param(
        [Parameter(Mandatory = $true)][string]$ScriptPath,
        [Parameter(Mandatory = $true)][string[]]$Arguments
    )
    # Start-Process exposes the exact child ExitCode without depending on the
    # host's automatic $LASTEXITCODE variable or native-stderr preferences.
    $childArguments = @('-NoLogo', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $ScriptPath) + $Arguments
    $quotedArguments = ($childArguments | ForEach-Object { '"' + ([string]$_).Replace('"', '\"') + '"' }) -join ' '
    $token = [guid]::NewGuid().ToString('N')
    $stdoutPath = Join-Path $fixtureRoot ($token + '.stdout.log')
    $stderrPath = Join-Path $fixtureRoot ($token + '.stderr.log')
    # Windows PowerShell 5.1 can inherit PowerShell 7 module paths through
    # Start-Process. That can shadow its own Microsoft.PowerShell.Utility module
    # and make Get-FileHash unavailable. Remove the variable only for this child
    # launch; Windows PowerShell rebuilds its edition-specific default value.
    $originalPSModulePath = $env:PSModulePath
    try {
        Remove-Item Env:PSModulePath -ErrorAction SilentlyContinue
        $process = Start-Process -FilePath $script:WindowsPowerShellPath `
            -ArgumentList $quotedArguments -Wait -PassThru -NoNewWindow `
            -RedirectStandardOutput $stdoutPath -RedirectStandardError $stderrPath
    }
    finally {
        if ($null -eq $originalPSModulePath) {
            Remove-Item Env:PSModulePath -ErrorAction SilentlyContinue
        }
        else {
            $env:PSModulePath = $originalPSModulePath
        }
    }
    $output = @()
    if (Test-Path -LiteralPath $stdoutPath -PathType Leaf) { $output += @(Get-Content -LiteralPath $stdoutPath) }
    if (Test-Path -LiteralPath $stderrPath -PathType Leaf) { $output += @(Get-Content -LiteralPath $stderrPath) }
    $code = [int]$process.ExitCode
    if ($code -ne 0 -and $output.Count -gt 0) { Write-Host ($output -join [Environment]::NewLine) }
    return [pscustomobject]@{ ExitCode = $code; Output = $output }
}

function Get-LatestJsonReport {
    param([string]$Directory)
    $file = Get-ChildItem -LiteralPath $Directory -Filter '*-summary.json' -File |
        Sort-Object LastWriteTimeUtc -Descending |
        Select-Object -First 1
    if (-not $file) { throw "No JSON report was created in $Directory" }
    return (Get-Content -LiteralPath $file.FullName -Raw | ConvertFrom-Json)
}

try {
    New-Item -ItemType Directory -Path $mockBin, $repoRoot, $buildRoot, $reportRoot, $localAppData -Force | Out-Null

    $cmakeMock = @'
@echo off
setlocal
set "builddir="
set "sourcedir="
:scan
if "%~1"=="" goto scanned
if "%~1"=="-B" (
  set "builddir=%~2"
  shift
) else if "%~1"=="-S" (
  set "sourcedir=%~2"
  shift
)
shift
goto scan
:scanned
if defined builddir (
  if not exist "%builddir%" mkdir "%builddir%"
  > "%builddir%\CMakeCache.txt" echo CMAKE_HOME_DIRECTORY:INTERNAL=%sourcedir%
  > "%builddir%\CTestTestfile.cmake" echo # isolated mock CTest metadata
)
if defined ROM_MOCK_CMAKE_STARTED_FILE (
  > "%ROM_MOCK_CMAKE_STARTED_FILE%" echo started
  ping -n 7 127.0.0.1 >nul
)
if not defined ROM_MOCK_EXIT set ROM_MOCK_EXIT=0
exit /b %ROM_MOCK_EXIT%
'@
    $ctestMock = @'
@echo off
setlocal
set "junit="
:scan
if "%~1"=="" goto scanned
if /I "%~1"=="--output-junit" (
  set "junit=%~2"
  shift
)
shift
goto scan
:scanned
if defined junit (
  if /I "%ROM_MOCK_JUNIT_MODE%"=="missing" goto finish
  if /I "%ROM_MOCK_JUNIT_MODE%"=="invalid" (
    > "%junit%" echo ^<testsuite tests="x" failures="0" errors="0" skipped="0" /^>
  ) else if /I "%ROM_MOCK_JUNIT_MODE%"=="ctest" (
    > "%junit%" echo ^<testsuite tests="3" failures="0" disabled="1" skipped="0" /^>
  ) else (
    > "%junit%" echo ^<testsuite tests="3" failures="0" errors="0" skipped="0" /^>
  )
)
:finish
if not defined ROM_MOCK_EXIT set ROM_MOCK_EXIT=0
exit /b %ROM_MOCK_EXIT%
'@
    Set-Content -LiteralPath (Join-Path $mockBin 'cmake.cmd') -Value $cmakeMock -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $mockBin 'ctest.cmd') -Value $ctestMock -Encoding ASCII

    $env:PATH = $mockBin + ';' + $originalPath
    $env:LOCALAPPDATA = $localAppData
    $env:ROM_MOCK_BUILD_DIR = $buildRoot
    $env:ROM_MOCK_EXIT = '0'
    $env:ROM_MOCK_JUNIT_MODE = 'valid'

    # Minimal disposable Git repository for rod-dev; no project source is used.
    New-Item -ItemType Directory -Path (Join-Path $repoRoot 'InputSource'), (Join-Path $repoRoot 'Adaptor'), (Join-Path $repoRoot 'Algorithms\AlgorithmConnector') -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $repoRoot 'InputSource\CMakeLists.txt') -Value '# isolated mock project' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Adaptor\CMakeLists.txt') -Value '# mock Adaptor project' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Adaptor\fixture.txt') -Value 'mock' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Adaptor\build-notes.txt') -Value 'tracked file with build prefix' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Algorithms\CMakeLists.txt') -Value '# mock Algorithms project' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Algorithms\AlgorithmConnector\CMakeLists.txt') -Value '# mock AlgorithmConnector project' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Algorithms\AlgorithmConnector\fixture.txt') -Value 'mock' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot '.gitignore') -Value 'Adaptor/ignored-fixture.txt' -Encoding ASCII
    $gitExecutable = [string](Get-Command git.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1 -ExpandProperty Source)
    $gitInit = Start-Process -FilePath $gitExecutable -ArgumentList 'init' -WorkingDirectory $repoRoot -Wait -PassThru -NoNewWindow
    if ($gitInit.ExitCode -ne 0) { throw "Could not initialize disposable fixture repository (exit $($gitInit.ExitCode))." }
    & $gitExecutable -C $repoRoot config user.name 'RodOfMoses Fixture'
    & $gitExecutable -C $repoRoot config user.email 'fixture@example.invalid'
    & $gitExecutable -C $repoRoot add .
    $gitCommit = Start-Process -FilePath $gitExecutable -ArgumentList 'commit -m "Create isolated runner fixture"' -WorkingDirectory $repoRoot -Wait -PassThru -NoNewWindow
    if ($gitCommit.ExitCode -ne 0) { throw "Could not commit disposable fixture repository (exit $($gitCommit.ExitCode))." }
    Set-Content -LiteralPath (Join-Path $repoRoot '.rod-of-moses-automation-test-fixture') -Value 'ROD-OF-MOSES-AUTOMATION-TEST-FIXTURE-V1' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Adaptor\ignored-fixture.txt') -Value 'ignored' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Adaptor\untracked-fixture.txt') -Value 'untracked' -Encoding ASCII
    # Explicit execution-mode guard coverage.
    [void](Assert-RomExecutionRoot -RepositoryRoot 'C:\Users\ehsra\Documents\GitHub\Rod-of-Moses' -Mode Local)
    Assert-RunnerTest $true 'local execution mode recognizes only the exact authorized working-copy path'
    $wrongLocalRootRejected = $false
    try { [void](Assert-RomExecutionRoot -RepositoryRoot $repoRoot -Mode Local) } catch { $wrongLocalRootRejected = $_.Exception.Message -match 'restricted to the authorized repository root' }
    Assert-RunnerTest $wrongLocalRootRejected 'local execution mode rejects a temporary repository root'
    [void](Assert-RomExecutionRoot -RepositoryRoot $repoRoot -Mode TestFixture)
    Assert-RunnerTest $true 'TestFixture mode accepts a marked repository below the system temp directory'
    $unmarkedRoot = Join-Path $fixtureRoot 'unmarked-repository'
    New-Item -ItemType Directory -Path $unmarkedRoot -Force | Out-Null
    $unmarkedRejected = $false
    try { [void](Assert-RomExecutionRoot -RepositoryRoot $unmarkedRoot -Mode TestFixture) } catch { $unmarkedRejected = $_.Exception.Message -match 'requires the exact fixture marker' }
    Assert-RunnerTest $unmarkedRejected 'TestFixture mode rejects a repository without the exact marker'
    $env:GITHUB_ACTIONS = 'true'
    $env:GITHUB_WORKSPACE = $repoRoot
    $env:RUNNER_OS = 'Windows'
    $env:GITHUB_RUN_ID = 'fixture-run'
    $env:GITHUB_JOB = 'fixture-job'
    [void](Assert-RomExecutionRoot -RepositoryRoot $repoRoot -Mode GitHubActions)
    Assert-RunnerTest $true 'GitHubActions mode requires and accepts the explicit hosted-runner environment'
    if ($null -eq $originalGitHubActions) { Remove-Item Env:GITHUB_ACTIONS -ErrorAction SilentlyContinue } else { $env:GITHUB_ACTIONS = $originalGitHubActions }
    if ($null -eq $originalGitHubWorkspace) { Remove-Item Env:GITHUB_WORKSPACE -ErrorAction SilentlyContinue } else { $env:GITHUB_WORKSPACE = $originalGitHubWorkspace }
    if ($null -eq $originalRunnerOs) { Remove-Item Env:RUNNER_OS -ErrorAction SilentlyContinue } else { $env:RUNNER_OS = $originalRunnerOs }
    if ($null -eq $originalGitHubRunId) { Remove-Item Env:GITHUB_RUN_ID -ErrorAction SilentlyContinue } else { $env:GITHUB_RUN_ID = $originalGitHubRunId }
    if ($null -eq $originalGitHubJob) { Remove-Item Env:GITHUB_JOB -ErrorAction SilentlyContinue } else { $env:GITHUB_JOB = $originalGitHubJob }

    # rod-build: successful configure, preserved native failure code, valid and invalid JUnit.
    $buildPath = Join-Path $buildRoot 'rod-build'
    $buildReports = Join-Path $reportRoot 'rod-build'

    # Both local entry points must reject this temporary repository before side effects.
    $wrongRootBuild = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', (Join-Path $buildRoot 'wrong-root-build'), '-ReportDirectory', (Join-Path $reportRoot 'wrong-root-reports'))
    Assert-RunnerTest ($wrongRootBuild.ExitCode -ne 0 -and (($wrongRootBuild.Output | Out-String) -match 'restricted to the authorized repository root')) 'rod-build Local mode rejects a temporary repository before creating output directories'
    $wrongRootDev = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('status', '-RepoRoot', $repoRoot)
    Assert-RunnerTest ($wrongRootDev.ExitCode -ne 0 -and (($wrongRootDev.Output | Out-String) -match 'restricted to the authorized repository root')) 'rod-dev Local mode rejects a temporary repository before creating its workspace'
    # rod-build path safety: reject paths inside the repository/source before creating anything.
    $unsafeBuildInRepo = Join-Path $repoRoot 'unsafe-build'
    $unsafeReportsInRepo = Join-Path $repoRoot 'unsafe-reports'
    $unsafeBuildInSource = Join-Path (Join-Path $repoRoot 'InputSource') 'unsafe-build'
    $repoSentinel = Join-Path $repoRoot 'Adaptor\fixture.txt'
    $sentinelBefore = (Get-Content -LiteralPath $repoSentinel -Raw)
    $unsafeBuildResult = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-ExecutionMode', 'TestFixture', '-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $unsafeBuildInRepo, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($unsafeBuildResult.ExitCode -ne 0 -and -not (Test-Path -LiteralPath $unsafeBuildInRepo)) 'rod-build rejects BuildDirectory inside repository before creating it'
    $unsafeReportsResult = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-ExecutionMode', 'TestFixture', '-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $unsafeReportsInRepo)
    Assert-RunnerTest ($unsafeReportsResult.ExitCode -ne 0 -and -not (Test-Path -LiteralPath $unsafeReportsInRepo)) 'rod-build rejects ReportDirectory inside repository before creating it'
    $unsafeSourceResult = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-ExecutionMode', 'TestFixture', '-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $unsafeBuildInSource, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($unsafeSourceResult.ExitCode -ne 0 -and -not (Test-Path -LiteralPath $unsafeBuildInSource)) 'rod-build rejects BuildDirectory inside SourceDirectory before creating it'
    Assert-RunnerTest ((Get-Content -LiteralPath $repoSentinel -Raw) -ceq $sentinelBefore) 'rod-build path rejection preserves repository sentinel content'

    $nestedBuild = Join-Path $buildRoot 'nested-default'
    $nestedReports = Join-Path $nestedBuild 'reports'
    $nestedConfigure = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-ExecutionMode', 'TestFixture', '-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $nestedBuild, '-ReportDirectory', $nestedReports)
    Assert-RunnerTest ($nestedConfigure.ExitCode -eq 0 -and (Test-Path -LiteralPath $nestedReports -PathType Container)) 'rod-build allows ReportDirectory nested inside BuildDirectory'

    $env:ROM_MOCK_BUILD_DIR = $buildPath
    $configure = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-ExecutionMode', 'TestFixture', '-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($configure.ExitCode -eq 0) 'rod-build Configure succeeds with mocked CMake'
    $configureReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($configureReport.SchemaVersion -eq 2 -and $configureReport.Run.ExitCode -eq 0 -and $configureReport.Stages.Count -eq 1) 'rod-build Configure emits a consistent v2 report'

    $env:ROM_MOCK_EXIT = '29'
    $buildFailure = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-ExecutionMode', 'TestFixture', '-Action', 'Build', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($buildFailure.ExitCode -eq 29) 'rod-build Build preserves native exit code 29'
    $buildFailureReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($buildFailureReport.Run.ExitCode -eq 29 -and $buildFailureReport.Run.Status -eq 'FAILED' -and $buildFailureReport.Stages[0].ExitCode -eq 29) 'rod-build failure report preserves exit code and failed status'

    $env:ROM_MOCK_EXIT = '0'
    $env:ROM_MOCK_JUNIT_MODE = 'ctest'
    $testSuccess = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-ExecutionMode', 'TestFixture', '-Action', 'Test', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($testSuccess.ExitCode -eq 0) 'rod-build Test accepts valid mocked JUnit'
    $testSuccessReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($testSuccessReport.Tests.Total -eq 3 -and $testSuccessReport.Tests.Passed -eq 2 -and $null -eq $testSuccessReport.Tests.Errors -and $testSuccessReport.Tests.Disabled -eq 1) 'rod-build Test reports JUnit totals'

    $env:ROM_MOCK_JUNIT_MODE = 'missing'
    $missingJunit = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-ExecutionMode', 'TestFixture', '-Action', 'Test', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($missingJunit.ExitCode -eq 1) 'rod-build Test rejects missing JUnit after native success'
    $missingJunitReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($null -eq $missingJunitReport.Tests.Total -and $missingJunitReport.Run.Status -eq 'FAILED') 'rod-build missing-JUnit report keeps test counts unknown'

    # rod-dev Native path: CTest-shaped XML in both configurations, then native failure.
    $env:ROM_MOCK_JUNIT_MODE = 'ctest'
    $env:ROM_MOCK_EXIT = '0'
    $devBuild = Join-Path $buildRoot 'rod-dev-validate'
    $devReports = Join-Path $reportRoot 'rod-dev-validate'
    $validate = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('validate', '-ExecutionMode', 'TestFixture', '-RepoRoot', $repoRoot, '-BuildDirectory', $devBuild, '-ReportDirectory', $devReports, '-Configuration', 'Release')
    Assert-RunnerTest ($validate.ExitCode -eq 0) 'rod-dev Native validate succeeds with mocked CMake/CTest'
    $validateReport = Get-LatestJsonReport -Directory $devReports
    Assert-RunnerTest ($validateReport.SchemaVersion -eq 2 -and $validateReport.Stages.Count -eq 5 -and $validateReport.Run.Backend -eq 'Native') 'rod-dev validate emits five Native v2 stages'
    Assert-RunnerTest ($validateReport.Tests.Total -eq 6 -and $validateReport.Tests.Passed -eq 4 -and $null -eq $validateReport.Tests.Errors -and $validateReport.Tests.Disabled -eq 2 -and $validateReport.Tests.JUnitPaths.Count -eq 2) 'rod-dev aggregates Debug and Release CTest reports with unknown errors and disabled counts'
    $snapshot = [string]$validateReport.SourceSnapshotDirectory
    Assert-RunnerTest ((Test-Path -LiteralPath (Join-Path $snapshot 'Algorithms\CMakeLists.txt') -PathType Leaf) -and (Test-Path -LiteralPath (Join-Path $snapshot 'Algorithms\AlgorithmConnector\CMakeLists.txt') -PathType Leaf) -and (Test-Path -LiteralPath (Join-Path $snapshot 'Algorithms\AlgorithmConnector\fixture.txt') -PathType Leaf) -and -not (Test-Path -LiteralPath (Join-Path $snapshot 'AlgorithmConnector') -PathType Container)) 'rod-dev snapshot preserves the current Algorithms/AlgorithmConnector source layout'
    Assert-RunnerTest (-not (Test-Path -LiteralPath (Join-Path $snapshot 'Adaptor\ignored-fixture.txt') -PathType Leaf) -and -not (Test-Path -LiteralPath (Join-Path $snapshot 'Adaptor\untracked-fixture.txt') -PathType Leaf)) 'rod-dev snapshot excludes ignored and untracked files'
    Assert-RunnerTest (Test-Path -LiteralPath (Join-Path $snapshot 'Adaptor\fixture.txt') -PathType Leaf) 'rod-dev snapshot retains Git-tracked source files'
    Assert-RunnerTest (Test-Path -LiteralPath (Join-Path $snapshot 'Adaptor\build-notes.txt') -PathType Leaf) 'rod-dev snapshot retains tracked files whose names begin with build'

    # The stable source path must remain compatible with the persistent default
    # CMake tree across separate Configure invocations.
    $defaultConfigureOne = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-ExecutionMode', 'TestFixture', '-RepoRoot', $repoRoot)
    $defaultConfigureTwo = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-ExecutionMode', 'TestFixture', '-RepoRoot', $repoRoot)
    $defaultBuild = Join-Path $localAppData 'RodOfMoses-LDM\build'
    $defaultCache = Join-Path $defaultBuild 'CMakeCache.txt'
    $stableSource = Join-Path $localAppData 'RodOfMoses-LDM\source-snapshot\InputSource'
    $cacheText = if (Test-Path -LiteralPath $defaultCache) { Get-Content -LiteralPath $defaultCache -Raw } else { '' }
    Assert-RunnerTest ($defaultConfigureOne.ExitCode -eq 0 -and $defaultConfigureTwo.ExitCode -eq 0 -and $cacheText.Contains($stableSource)) 'rod-dev default Configure reuses a stable source/build identity'
    Set-Content -LiteralPath $defaultCache -Value ('CMAKE_HOME_DIRECTORY:INTERNAL=' + (Join-Path $fixtureRoot 'stale-source')) -Encoding ASCII
    $staleBuild = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-ExecutionMode', 'TestFixture', '-RepoRoot', $repoRoot)
    Assert-RunnerTest ($staleBuild.ExitCode -ne 0 -and (($staleBuild.Output | Out-String) -match 'different source snapshot')) 'rod-dev rejects a CMake cache with a mismatched source path'

    # Hold the real rod-dev workspace lock inside a delayed mocked CMake call,
    # then prove a second process cannot enter the same isolated workspace.
    $lockStartedFile = Join-Path $fixtureRoot 'rod-dev-lock-held.txt'
    $lockStdout = Join-Path $fixtureRoot 'rod-dev-lock-holder.stdout.log'
    $lockStderr = Join-Path $fixtureRoot 'rod-dev-lock-holder.stderr.log'
    $lockExitCodeFile = Join-Path $fixtureRoot 'rod-dev-lock-holder.exitcode'
    $lockWrapper = Join-Path $fixtureRoot 'rod-dev-lock-holder.cmd'
    $env:ROM_MOCK_CMAKE_STARTED_FILE = $lockStartedFile
    $env:ROM_MOCK_EXIT = '0'
    $lockBuild = Join-Path $buildRoot 'rod-dev-lock-holder-build'
    $lockReports = Join-Path $reportRoot 'rod-dev-lock-holder-reports'
    $lockArguments = '-NoLogo -NoProfile -ExecutionPolicy Bypass -File "{0}" configure -ExecutionMode TestFixture -RepoRoot "{1}" -BuildDirectory "{2}" -ReportDirectory "{3}"' -f $rodDev, $repoRoot, $lockBuild, $lockReports
    @(
        '@echo off'
        'setlocal'
        'set "PSModulePath="'
        "powershell.exe $lockArguments 1> `"$lockStdout`" 2> `"$lockStderr`""
        "> `"$lockExitCodeFile`" echo %ERRORLEVEL%"
    ) | Set-Content -LiteralPath $lockWrapper -Encoding ASCII
    $lockProcess = Start-Process -FilePath (Get-Command cmd.exe -ErrorAction Stop).Source -ArgumentList @('/d', '/c', "`"$lockWrapper`"") -PassThru
    $lockDeadline = (Get-Date).AddSeconds(20)
    while (-not (Test-Path -LiteralPath $lockStartedFile -PathType Leaf) -and
        -not $lockProcess.HasExited -and (Get-Date) -lt $lockDeadline) {
        Start-Sleep -Milliseconds 100
        $lockProcess.Refresh()
    }
    $lockProcess.Refresh()
    # The wrapper owns the redirected output handles until its child exits.
    # Do not read those files while the lock-holder is still running.
    if ($lockProcess.HasExited) {
        $lockStdoutAtStart = if (Test-Path -LiteralPath $lockStdout -PathType Leaf) { [System.IO.File]::ReadAllText($lockStdout).Trim() } else { '<stdout not created>' }
        $lockStderrAtStart = if (Test-Path -LiteralPath $lockStderr -PathType Leaf) { [System.IO.File]::ReadAllText($lockStderr).Trim() } else { '<stderr not created>' }
        $lockExitAtStart = if (Test-Path -LiteralPath $lockExitCodeFile -PathType Leaf) { [System.IO.File]::ReadAllText($lockExitCodeFile).Trim() } else { '<exit code not written>' }
    }
    else {
        $lockStdoutAtStart = '<process still running; output not read>'
        $lockStderrAtStart = '<process still running; output not read>'
        $lockExitAtStart = '<process still running; exit code not written>'
    }
    $lockStarted = Test-Path -LiteralPath $lockStartedFile -PathType Leaf
    $lockDiagnostic = "rod-dev holds its exclusive workspace lock during native Configure (started=$lockStarted; processExited=$($lockProcess.HasExited); wrapperExit=$($lockProcess.ExitCode); childExit=$lockExitAtStart; stdout=$lockStdoutAtStart; stderr=$lockStderrAtStart)"
    Assert-RunnerTest ($lockStarted -and -not $lockProcess.HasExited) $lockDiagnostic

    $overlap = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-ExecutionMode', 'TestFixture', '-RepoRoot', $repoRoot)
    $overlapOutput = $overlap.Output | Out-String
    Assert-RunnerTest ($overlap.ExitCode -ne 0 -and $overlapOutput -match 'Another rod-dev operation is using the local automation workspace') 'rod-dev rejects a concurrent invocation while the workspace lock is held'

    if (-not $lockProcess.WaitForExit(30000)) {
        throw 'The isolated lock-holder Configure process did not finish within 30 seconds.'
    }
    $lockProcess.Refresh()
    $lockStdoutText = if (Test-Path -LiteralPath $lockStdout) { [System.IO.File]::ReadAllText($lockStdout) } else { '<stdout file missing>' }
    $lockStderrText = if (Test-Path -LiteralPath $lockStderr) { [System.IO.File]::ReadAllText($lockStderr) } else { '<stderr file missing>' }
    $lockExitCodeText = if (Test-Path -LiteralPath $lockExitCodeFile) { [System.IO.File]::ReadAllText($lockExitCodeFile).Trim() } else { '<exit-code file missing>' }
    $lockExitCode = 1
    if ($lockExitCodeText -match '^\d+$') { $lockExitCode = [int]$lockExitCodeText }
    $lockCompletionMessage = "rod-dev lock-holder Configure completes successfully after contention (exit=$lockExitCode; wrapper=$($lockProcess.ExitCode)); stdout: $lockStdoutText; stderr: $lockStderrText"
    Assert-RunnerTest ($lockExitCode -eq 0) $lockCompletionMessage
    $lockProcess = $null
    Remove-Item Env:ROM_MOCK_CMAKE_STARTED_FILE -ErrorAction SilentlyContinue

    $env:ROM_MOCK_JUNIT_MODE = 'valid'
    $env:ROM_MOCK_EXIT = '29'
    $devFailureBuild = Join-Path $buildRoot 'rod-dev-failure'
    $devFailureReports = Join-Path $reportRoot 'rod-dev-failure'
    $devFailure = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-ExecutionMode', 'TestFixture', '-RepoRoot', $repoRoot, '-BuildDirectory', $devFailureBuild, '-ReportDirectory', $devFailureReports)
    Assert-RunnerTest ($devFailure.ExitCode -eq 29) 'rod-dev Configure preserves native exit code 29'
    $devFailureReport = Get-LatestJsonReport -Directory $devFailureReports
    Assert-RunnerTest ($devFailureReport.Run.ExitCode -eq 29 -and $devFailureReport.Run.Status -eq 'FAILED' -and $devFailureReport.Stages[0].ExitCode -eq 29) 'rod-dev failure report preserves exit code and failed status'

    Write-Host 'ALL AUTOMATION RUNNER E2E FIXTURE TESTS PASSED'
}
catch {
    $fixtureError = $_
    Write-Host 'E2E FIXTURE UNHANDLED ERROR DETAILS'
    Write-Host ("Message: " + [string]$fixtureError.Exception.Message)
    Write-Host ("Category: " + [string]$fixtureError.CategoryInfo)
    if ($fixtureError.InvocationInfo) {
        Write-Host ([string]$fixtureError.InvocationInfo.PositionMessage)
    }
    if ($fixtureError.ScriptStackTrace) {
        Write-Host ("ScriptStackTrace: " + [string]$fixtureError.ScriptStackTrace)
    }
    throw
}
finally {
    if ($null -ne $lockProcess) {
        $lockProcess.Refresh()
        if (-not $lockProcess.HasExited) {
            Stop-Process -Id $lockProcess.Id -Force -ErrorAction SilentlyContinue
            $lockProcess.WaitForExit()
        }
    }
    $env:PATH = $originalPath
    $env:LOCALAPPDATA = $originalLocalAppData
    if ($null -eq $originalMockExit) { Remove-Item Env:ROM_MOCK_EXIT -ErrorAction SilentlyContinue } else { $env:ROM_MOCK_EXIT = $originalMockExit }
    if ($null -eq $originalMockJunit) { Remove-Item Env:ROM_MOCK_JUNIT_MODE -ErrorAction SilentlyContinue } else { $env:ROM_MOCK_JUNIT_MODE = $originalMockJunit }
    if ($null -eq $originalMockBuild) { Remove-Item Env:ROM_MOCK_BUILD_DIR -ErrorAction SilentlyContinue } else { $env:ROM_MOCK_BUILD_DIR = $originalMockBuild }
    if ($null -eq $originalMockCmakeStartedFile) { Remove-Item Env:ROM_MOCK_CMAKE_STARTED_FILE -ErrorAction SilentlyContinue } else { $env:ROM_MOCK_CMAKE_STARTED_FILE = $originalMockCmakeStartedFile }
    if ($null -eq $originalGitHubActions) { Remove-Item Env:GITHUB_ACTIONS -ErrorAction SilentlyContinue } else { $env:GITHUB_ACTIONS = $originalGitHubActions }
    if ($null -eq $originalGitHubWorkspace) { Remove-Item Env:GITHUB_WORKSPACE -ErrorAction SilentlyContinue } else { $env:GITHUB_WORKSPACE = $originalGitHubWorkspace }
    if ($null -eq $originalRunnerOs) { Remove-Item Env:RUNNER_OS -ErrorAction SilentlyContinue } else { $env:RUNNER_OS = $originalRunnerOs }
    if ($null -eq $originalGitHubRunId) { Remove-Item Env:GITHUB_RUN_ID -ErrorAction SilentlyContinue } else { $env:GITHUB_RUN_ID = $originalGitHubRunId }
    if ($null -eq $originalGitHubJob) { Remove-Item Env:GITHUB_JOB -ErrorAction SilentlyContinue } else { $env:GITHUB_JOB = $originalGitHubJob }
    if (Test-Path -LiteralPath $fixtureRoot -PathType Container) {
        Remove-Item -LiteralPath $fixtureRoot -Recurse -Force
    }
}

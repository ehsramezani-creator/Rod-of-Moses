[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$script:WindowsPowerShellPath = (Get-Command powershell.exe -CommandType Application -ErrorAction Stop).Source

$toolsRoot = Split-Path -Parent $PSScriptRoot
$rodBuild = Join-Path $toolsRoot 'rod-build.ps1'
$rodDev = Join-Path $toolsRoot 'rod-dev.ps1'
foreach ($required in @($rodBuild, $rodDev, (Join-Path $toolsRoot 'automation-report.ps1'))) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Required automation file was not found: $required"
    }
}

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
    $process = Start-Process -FilePath $script:WindowsPowerShellPath `
        -ArgumentList $quotedArguments -Wait -PassThru -NoNewWindow `
        -RedirectStandardOutput $stdoutPath -RedirectStandardError $stderrPath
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
    Set-Content -LiteralPath (Join-Path $repoRoot 'Algorithms\CMakeLists.txt') -Value '# mock Algorithms project' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Algorithms\AlgorithmConnector\CMakeLists.txt') -Value '# mock AlgorithmConnector project' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Algorithms\AlgorithmConnector\fixture.txt') -Value 'mock' -Encoding ASCII
    if ($LASTEXITCODE -ne 0) { throw 'Could not initialize disposable fixture repository.' }
    & git -C $repoRoot config user.name 'RodOfMoses Fixture'
    & git -C $repoRoot config user.email 'fixture@example.invalid'
    & git -C $repoRoot add .
    & git -C $repoRoot commit -m 'Create isolated runner fixture' | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Could not commit disposable fixture repository.' }

    # rod-build: successful configure, preserved native failure code, valid and invalid JUnit.
    $buildPath = Join-Path $buildRoot 'rod-build'
    $buildReports = Join-Path $reportRoot 'rod-build'

    # rod-build path safety: reject paths inside the repository/source before creating anything.
    $unsafeBuildInRepo = Join-Path $repoRoot 'unsafe-build'
    $unsafeReportsInRepo = Join-Path $repoRoot 'unsafe-reports'
    $unsafeBuildInSource = Join-Path (Join-Path $repoRoot 'InputSource') 'unsafe-build'
    $repoSentinel = Join-Path $repoRoot 'Adaptor\fixture.txt'
    $sentinelBefore = (Get-Content -LiteralPath $repoSentinel -Raw)
    $unsafeBuildResult = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $unsafeBuildInRepo, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($unsafeBuildResult.ExitCode -ne 0 -and -not (Test-Path -LiteralPath $unsafeBuildInRepo)) 'rod-build rejects BuildDirectory inside repository before creating it'
    $unsafeReportsResult = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $unsafeReportsInRepo)
    Assert-RunnerTest ($unsafeReportsResult.ExitCode -ne 0 -and -not (Test-Path -LiteralPath $unsafeReportsInRepo)) 'rod-build rejects ReportDirectory inside repository before creating it'
    $unsafeSourceResult = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $unsafeBuildInSource, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($unsafeSourceResult.ExitCode -ne 0 -and -not (Test-Path -LiteralPath $unsafeBuildInSource)) 'rod-build rejects BuildDirectory inside SourceDirectory before creating it'
    Assert-RunnerTest ((Get-Content -LiteralPath $repoSentinel -Raw) -ceq $sentinelBefore) 'rod-build path rejection preserves repository sentinel content'

    $nestedBuild = Join-Path $buildRoot 'nested-default'
    $nestedReports = Join-Path $nestedBuild 'reports'
    $nestedConfigure = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $nestedBuild, '-ReportDirectory', $nestedReports)
    Assert-RunnerTest ($nestedConfigure.ExitCode -eq 0 -and (Test-Path -LiteralPath $nestedReports -PathType Container)) 'rod-build allows ReportDirectory nested inside BuildDirectory'

    $env:ROM_MOCK_BUILD_DIR = $buildPath
    $configure = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($configure.ExitCode -eq 0) 'rod-build Configure succeeds with mocked CMake'
    $configureReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($configureReport.SchemaVersion -eq 2 -and $configureReport.Run.ExitCode -eq 0 -and $configureReport.Stages.Count -eq 1) 'rod-build Configure emits a consistent v2 report'

    $env:ROM_MOCK_EXIT = '29'
    $buildFailure = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Build', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($buildFailure.ExitCode -eq 29) 'rod-build Build preserves native exit code 29'
    $buildFailureReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($buildFailureReport.Run.ExitCode -eq 29 -and $buildFailureReport.Run.Status -eq 'FAILED' -and $buildFailureReport.Stages[0].ExitCode -eq 29) 'rod-build failure report preserves exit code and failed status'

    $env:ROM_MOCK_EXIT = '0'
    $env:ROM_MOCK_JUNIT_MODE = 'ctest'
    $testSuccess = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Test', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($testSuccess.ExitCode -eq 0) 'rod-build Test accepts valid mocked JUnit'
    $testSuccessReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($testSuccessReport.Tests.Total -eq 3 -and $testSuccessReport.Tests.Passed -eq 2 -and $null -eq $testSuccessReport.Tests.Errors -and $testSuccessReport.Tests.Disabled -eq 1) 'rod-build Test reports JUnit totals'

    $env:ROM_MOCK_JUNIT_MODE = 'missing'
    $missingJunit = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Test', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($missingJunit.ExitCode -eq 1) 'rod-build Test rejects missing JUnit after native success'
    $missingJunitReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($null -eq $missingJunitReport.Tests.Total -and $missingJunitReport.Run.Status -eq 'FAILED') 'rod-build missing-JUnit report keeps test counts unknown'

    # rod-dev Native path: CTest-shaped XML in both configurations, then native failure.
    $env:ROM_MOCK_JUNIT_MODE = 'ctest'
    $env:ROM_MOCK_EXIT = '0'
    $devBuild = Join-Path $buildRoot 'rod-dev-validate'
    $devReports = Join-Path $reportRoot 'rod-dev-validate'
    $validate = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('validate', '-RepoRoot', $repoRoot, '-BuildDirectory', $devBuild, '-ReportDirectory', $devReports, '-Configuration', 'Release')
    Assert-RunnerTest ($validate.ExitCode -eq 0) 'rod-dev Native validate succeeds with mocked CMake/CTest'
    $validateReport = Get-LatestJsonReport -Directory $devReports
    Assert-RunnerTest ($validateReport.SchemaVersion -eq 2 -and $validateReport.Stages.Count -eq 5 -and $validateReport.Run.Backend -eq 'Native') 'rod-dev validate emits five Native v2 stages'
    Assert-RunnerTest ($validateReport.Tests.Total -eq 6 -and $validateReport.Tests.Passed -eq 4 -and $null -eq $validateReport.Tests.Errors -and $validateReport.Tests.Disabled -eq 2 -and $validateReport.Tests.JUnitPaths.Count -eq 2) 'rod-dev aggregates Debug and Release CTest reports with unknown errors and disabled counts'
    $snapshot = [string]$validateReport.SourceSnapshotDirectory
    Assert-RunnerTest ((Test-Path -LiteralPath (Join-Path $snapshot 'Algorithms\CMakeLists.txt') -PathType Leaf) -and (Test-Path -LiteralPath (Join-Path $snapshot 'Algorithms\AlgorithmConnector\CMakeLists.txt') -PathType Leaf) -and (Test-Path -LiteralPath (Join-Path $snapshot 'Algorithms\AlgorithmConnector\fixture.txt') -PathType Leaf) -and -not (Test-Path -LiteralPath (Join-Path $snapshot 'AlgorithmConnector') -PathType Container)) 'rod-dev snapshot preserves the current Algorithms/AlgorithmConnector source layout'

    # The stable source path must remain compatible with the persistent default
    # CMake tree across separate Configure invocations.
    $defaultConfigureOne = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-RepoRoot', $repoRoot)
    $defaultConfigureTwo = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-RepoRoot', $repoRoot)
    $defaultBuild = Join-Path $localAppData 'RodOfMoses-LDM\build'
    $defaultCache = Join-Path $defaultBuild 'CMakeCache.txt'
    $stableSource = Join-Path $localAppData 'RodOfMoses-LDM\source-snapshot\InputSource'
    $cacheText = if (Test-Path -LiteralPath $defaultCache) { Get-Content -LiteralPath $defaultCache -Raw } else { '' }
    Assert-RunnerTest ($defaultConfigureOne.ExitCode -eq 0 -and $defaultConfigureTwo.ExitCode -eq 0 -and $cacheText.Contains($stableSource)) 'rod-dev default Configure reuses a stable source/build identity'
    Set-Content -LiteralPath $defaultCache -Value ('CMAKE_HOME_DIRECTORY:INTERNAL=' + (Join-Path $fixtureRoot 'stale-source')) -Encoding ASCII
    $staleBuild = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-RepoRoot', $repoRoot)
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
    $lockArguments = '-NoLogo -NoProfile -ExecutionPolicy Bypass -File "{0}" configure -RepoRoot "{1}" -BuildDirectory "{2}" -ReportDirectory "{3}"' -f $rodDev, $repoRoot, $lockBuild, $lockReports
    @(
        '@echo off'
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
    Assert-RunnerTest ((Test-Path -LiteralPath $lockStartedFile -PathType Leaf) -and -not $lockProcess.HasExited) 'rod-dev holds its exclusive workspace lock during native Configure'

    $overlap = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-RepoRoot', $repoRoot)
    $overlapOutput = $overlap.Output | Out-String
    Assert-RunnerTest ($overlap.ExitCode -ne 0 -and $overlapOutput -match 'Another rod-dev operation is using the local automation workspace') 'rod-dev rejects a concurrent invocation while the workspace lock is held'

    if (-not $lockProcess.WaitForExit(30000)) {
        throw 'The isolated lock-holder Configure process did not finish within 30 seconds.'
    }
    $lockProcess.Refresh()
    $lockStdoutText = if (Test-Path -LiteralPath $lockStdout) { Get-Content -LiteralPath $lockStdout -Raw } else { '<stdout file missing>' }
    $lockStderrText = if (Test-Path -LiteralPath $lockStderr) { Get-Content -LiteralPath $lockStderr -Raw } else { '<stderr file missing>' }
    $lockExitCodeText = if (Test-Path -LiteralPath $lockExitCodeFile) { (Get-Content -LiteralPath $lockExitCodeFile -Raw).Trim() } else { '<exit-code file missing>' }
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
    $devFailure = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-RepoRoot', $repoRoot, '-BuildDirectory', $devFailureBuild, '-ReportDirectory', $devFailureReports)
    Assert-RunnerTest ($devFailure.ExitCode -eq 29) 'rod-dev Configure preserves native exit code 29'
    $devFailureReport = Get-LatestJsonReport -Directory $devFailureReports
    Assert-RunnerTest ($devFailureReport.Run.ExitCode -eq 29 -and $devFailureReport.Run.Status -eq 'FAILED' -and $devFailureReport.Stages[0].ExitCode -eq 29) 'rod-dev failure report preserves exit code and failed status'

    Write-Host 'ALL AUTOMATION RUNNER E2E FIXTURE TESTS PASSED'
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
    if (Test-Path -LiteralPath $fixtureRoot -PathType Container) {
        Remove-Item -LiteralPath $fixtureRoot -Recurse -Force
    }
}, '$1$1'
        '"' + $escaped + '"'
    }
    $token = [guid]::NewGuid().ToString('N')
    $stdoutPath = Join-Path $fixtureRoot ($token + '.stdout.log')
    $stderrPath = Join-Path $fixtureRoot ($token + '.stderr.log')
    $process = Start-Process -FilePath $script:WindowsPowerShellPath `
        -ArgumentList ($quotedArguments -join ' ') -Wait -PassThru -NoNewWindow `
        -RedirectStandardOutput $stdoutPath -RedirectStandardError $stderrPath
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
    Set-Content -LiteralPath (Join-Path $repoRoot 'Algorithms\CMakeLists.txt') -Value '# mock Algorithms project' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Algorithms\AlgorithmConnector\CMakeLists.txt') -Value '# mock AlgorithmConnector project' -Encoding ASCII
    Set-Content -LiteralPath (Join-Path $repoRoot 'Algorithms\AlgorithmConnector\fixture.txt') -Value 'mock' -Encoding ASCII
    if ($LASTEXITCODE -ne 0) { throw 'Could not initialize disposable fixture repository.' }
    & git -C $repoRoot config user.name 'RodOfMoses Fixture'
    & git -C $repoRoot config user.email 'fixture@example.invalid'
    & git -C $repoRoot add .
    & git -C $repoRoot commit -m 'Create isolated runner fixture' | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Could not commit disposable fixture repository.' }

    # rod-build: successful configure, preserved native failure code, valid and invalid JUnit.
    $buildPath = Join-Path $buildRoot 'rod-build'
    $buildReports = Join-Path $reportRoot 'rod-build'

    # rod-build path safety: reject paths inside the repository/source before creating anything.
    $unsafeBuildInRepo = Join-Path $repoRoot 'unsafe-build'
    $unsafeReportsInRepo = Join-Path $repoRoot 'unsafe-reports'
    $unsafeBuildInSource = Join-Path (Join-Path $repoRoot 'InputSource') 'unsafe-build'
    $repoSentinel = Join-Path $repoRoot 'Adaptor\fixture.txt'
    $sentinelBefore = (Get-Content -LiteralPath $repoSentinel -Raw)
    $unsafeBuildResult = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $unsafeBuildInRepo, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($unsafeBuildResult.ExitCode -ne 0 -and -not (Test-Path -LiteralPath $unsafeBuildInRepo)) 'rod-build rejects BuildDirectory inside repository before creating it'
    $unsafeReportsResult = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $unsafeReportsInRepo)
    Assert-RunnerTest ($unsafeReportsResult.ExitCode -ne 0 -and -not (Test-Path -LiteralPath $unsafeReportsInRepo)) 'rod-build rejects ReportDirectory inside repository before creating it'
    $unsafeSourceResult = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $unsafeBuildInSource, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($unsafeSourceResult.ExitCode -ne 0 -and -not (Test-Path -LiteralPath $unsafeBuildInSource)) 'rod-build rejects BuildDirectory inside SourceDirectory before creating it'
    Assert-RunnerTest ((Get-Content -LiteralPath $repoSentinel -Raw) -ceq $sentinelBefore) 'rod-build path rejection preserves repository sentinel content'

    $nestedBuild = Join-Path $buildRoot 'nested-default'
    $nestedReports = Join-Path $nestedBuild 'reports'
    $nestedConfigure = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $nestedBuild, '-ReportDirectory', $nestedReports)
    Assert-RunnerTest ($nestedConfigure.ExitCode -eq 0 -and (Test-Path -LiteralPath $nestedReports -PathType Container)) 'rod-build allows ReportDirectory nested inside BuildDirectory'

    $env:ROM_MOCK_BUILD_DIR = $buildPath
    $configure = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Configure', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($configure.ExitCode -eq 0) 'rod-build Configure succeeds with mocked CMake'
    $configureReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($configureReport.SchemaVersion -eq 2 -and $configureReport.Run.ExitCode -eq 0 -and $configureReport.Stages.Count -eq 1) 'rod-build Configure emits a consistent v2 report'

    $env:ROM_MOCK_EXIT = '29'
    $buildFailure = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Build', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($buildFailure.ExitCode -eq 29) 'rod-build Build preserves native exit code 29'
    $buildFailureReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($buildFailureReport.Run.ExitCode -eq 29 -and $buildFailureReport.Run.Status -eq 'FAILED' -and $buildFailureReport.Stages[0].ExitCode -eq 29) 'rod-build failure report preserves exit code and failed status'

    $env:ROM_MOCK_EXIT = '0'
    $env:ROM_MOCK_JUNIT_MODE = 'ctest'
    $testSuccess = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Test', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($testSuccess.ExitCode -eq 0) 'rod-build Test accepts valid mocked JUnit'
    $testSuccessReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($testSuccessReport.Tests.Total -eq 3 -and $testSuccessReport.Tests.Passed -eq 2 -and $null -eq $testSuccessReport.Tests.Errors -and $testSuccessReport.Tests.Disabled -eq 1) 'rod-build Test reports JUnit totals'

    $env:ROM_MOCK_JUNIT_MODE = 'missing'
    $missingJunit = Invoke-RunnerProcess -ScriptPath $rodBuild -Arguments @('-Action', 'Test', '-SourceDirectory', (Join-Path $repoRoot 'InputSource'), '-BuildDirectory', $buildPath, '-ReportDirectory', $buildReports)
    Assert-RunnerTest ($missingJunit.ExitCode -eq 1) 'rod-build Test rejects missing JUnit after native success'
    $missingJunitReport = Get-LatestJsonReport -Directory $buildReports
    Assert-RunnerTest ($null -eq $missingJunitReport.Tests.Total -and $missingJunitReport.Run.Status -eq 'FAILED') 'rod-build missing-JUnit report keeps test counts unknown'

    # rod-dev Native path: CTest-shaped XML in both configurations, then native failure.
    $env:ROM_MOCK_JUNIT_MODE = 'ctest'
    $env:ROM_MOCK_EXIT = '0'
    $devBuild = Join-Path $buildRoot 'rod-dev-validate'
    $devReports = Join-Path $reportRoot 'rod-dev-validate'
    $validate = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('validate', '-RepoRoot', $repoRoot, '-BuildDirectory', $devBuild, '-ReportDirectory', $devReports, '-Configuration', 'Release')
    Assert-RunnerTest ($validate.ExitCode -eq 0) 'rod-dev Native validate succeeds with mocked CMake/CTest'
    $validateReport = Get-LatestJsonReport -Directory $devReports
    Assert-RunnerTest ($validateReport.SchemaVersion -eq 2 -and $validateReport.Stages.Count -eq 5 -and $validateReport.Run.Backend -eq 'Native') 'rod-dev validate emits five Native v2 stages'
    Assert-RunnerTest ($validateReport.Tests.Total -eq 6 -and $validateReport.Tests.Passed -eq 4 -and $null -eq $validateReport.Tests.Errors -and $validateReport.Tests.Disabled -eq 2 -and $validateReport.Tests.JUnitPaths.Count -eq 2) 'rod-dev aggregates Debug and Release CTest reports with unknown errors and disabled counts'
    $snapshot = [string]$validateReport.SourceSnapshotDirectory
    Assert-RunnerTest ((Test-Path -LiteralPath (Join-Path $snapshot 'Algorithms\CMakeLists.txt') -PathType Leaf) -and (Test-Path -LiteralPath (Join-Path $snapshot 'Algorithms\AlgorithmConnector\CMakeLists.txt') -PathType Leaf) -and (Test-Path -LiteralPath (Join-Path $snapshot 'Algorithms\AlgorithmConnector\fixture.txt') -PathType Leaf) -and -not (Test-Path -LiteralPath (Join-Path $snapshot 'AlgorithmConnector') -PathType Container)) 'rod-dev snapshot preserves the current Algorithms/AlgorithmConnector source layout'

    # The stable source path must remain compatible with the persistent default
    # CMake tree across separate Configure invocations.
    $defaultConfigureOne = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-RepoRoot', $repoRoot)
    $defaultConfigureTwo = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-RepoRoot', $repoRoot)
    $defaultBuild = Join-Path $localAppData 'RodOfMoses-LDM\build'
    $defaultCache = Join-Path $defaultBuild 'CMakeCache.txt'
    $stableSource = Join-Path $localAppData 'RodOfMoses-LDM\source-snapshot\InputSource'
    $cacheText = if (Test-Path -LiteralPath $defaultCache) { Get-Content -LiteralPath $defaultCache -Raw } else { '' }
    Assert-RunnerTest ($defaultConfigureOne.ExitCode -eq 0 -and $defaultConfigureTwo.ExitCode -eq 0 -and $cacheText.Contains($stableSource)) 'rod-dev default Configure reuses a stable source/build identity'
    Set-Content -LiteralPath $defaultCache -Value ('CMAKE_HOME_DIRECTORY:INTERNAL=' + (Join-Path $fixtureRoot 'stale-source')) -Encoding ASCII
    $staleBuild = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-RepoRoot', $repoRoot)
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
    $lockArguments = '-NoLogo -NoProfile -ExecutionPolicy Bypass -File "{0}" configure -RepoRoot "{1}" -BuildDirectory "{2}" -ReportDirectory "{3}"' -f $rodDev, $repoRoot, $lockBuild, $lockReports
    @(
        '@echo off'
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
    Assert-RunnerTest ((Test-Path -LiteralPath $lockStartedFile -PathType Leaf) -and -not $lockProcess.HasExited) 'rod-dev holds its exclusive workspace lock during native Configure'

    $overlap = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-RepoRoot', $repoRoot)
    $overlapOutput = $overlap.Output | Out-String
    Assert-RunnerTest ($overlap.ExitCode -ne 0 -and $overlapOutput -match 'Another rod-dev operation is using the local automation workspace') 'rod-dev rejects a concurrent invocation while the workspace lock is held'

    if (-not $lockProcess.WaitForExit(30000)) {
        throw 'The isolated lock-holder Configure process did not finish within 30 seconds.'
    }
    $lockProcess.Refresh()
    $lockStdoutText = if (Test-Path -LiteralPath $lockStdout) { Get-Content -LiteralPath $lockStdout -Raw } else { '<stdout file missing>' }
    $lockStderrText = if (Test-Path -LiteralPath $lockStderr) { Get-Content -LiteralPath $lockStderr -Raw } else { '<stderr file missing>' }
    $lockExitCodeText = if (Test-Path -LiteralPath $lockExitCodeFile) { (Get-Content -LiteralPath $lockExitCodeFile -Raw).Trim() } else { '<exit-code file missing>' }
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
    $devFailure = Invoke-RunnerProcess -ScriptPath $rodDev -Arguments @('configure', '-RepoRoot', $repoRoot, '-BuildDirectory', $devFailureBuild, '-ReportDirectory', $devFailureReports)
    Assert-RunnerTest ($devFailure.ExitCode -eq 29) 'rod-dev Configure preserves native exit code 29'
    $devFailureReport = Get-LatestJsonReport -Directory $devFailureReports
    Assert-RunnerTest ($devFailureReport.Run.ExitCode -eq 29 -and $devFailureReport.Run.Status -eq 'FAILED' -and $devFailureReport.Stages[0].ExitCode -eq 29) 'rod-dev failure report preserves exit code and failed status'

    Write-Host 'ALL AUTOMATION RUNNER E2E FIXTURE TESTS PASSED'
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
    if (Test-Path -LiteralPath $fixtureRoot -PathType Container) {
        Remove-Item -LiteralPath $fixtureRoot -Recurse -Force
    }
}
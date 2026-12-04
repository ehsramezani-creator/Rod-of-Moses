Set-StrictMode -Version Latest

function Assert-RomExecutionRoot {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string]$RepositoryRoot,
        [ValidateSet('Local', 'GitHubActions', 'TestFixture')]
        [string]$Mode = 'Local'
    )
    $actualRoot = [System.IO.Path]::GetFullPath($RepositoryRoot).TrimEnd([char[]]@([System.IO.Path]::DirectorySeparatorChar, [System.IO.Path]::AltDirectorySeparatorChar))
    $comparison = [System.StringComparison]::OrdinalIgnoreCase
    switch ($Mode) {
        'Local' {
            $authorizedRoot = 'C:\Users\ehsra\Documents\GitHub\Rod-of-Moses'
            if (-not $actualRoot.Equals($authorizedRoot, $comparison)) { throw "Local automation is restricted to the authorized repository root '$authorizedRoot'. Refusing: $actualRoot" }
        }
        'GitHubActions' {
            if ($env:GITHUB_ACTIONS -cne 'true' -or [string]::IsNullOrWhiteSpace($env:GITHUB_WORKSPACE) -or [string]::IsNullOrWhiteSpace($env:RUNNER_OS) -or [string]::IsNullOrWhiteSpace($env:GITHUB_RUN_ID) -or [string]::IsNullOrWhiteSpace($env:GITHUB_JOB)) { throw 'GitHubActions mode requires the complete GitHub-hosted runner environment.' }
            $workspaceRoot = [System.IO.Path]::GetFullPath($env:GITHUB_WORKSPACE).TrimEnd([char[]]@([System.IO.Path]::DirectorySeparatorChar, [System.IO.Path]::AltDirectorySeparatorChar))
            if (-not $actualRoot.Equals($workspaceRoot, $comparison)) { throw "GitHubActions repository root must equal GITHUB_WORKSPACE. Workspace: $workspaceRoot; repository: $actualRoot" }
        }
        'TestFixture' {
            $tempRoot = [System.IO.Path]::GetFullPath([System.IO.Path]::GetTempPath()).TrimEnd([char[]]@([System.IO.Path]::DirectorySeparatorChar, [System.IO.Path]::AltDirectorySeparatorChar))
            $tempPrefix = $tempRoot + [System.IO.Path]::DirectorySeparatorChar
            if (-not $actualRoot.StartsWith($tempPrefix, $comparison)) { throw "TestFixture mode is restricted to a disposable repository below the system temporary directory. Refusing: $actualRoot" }
            $markerPath = Join-Path $actualRoot '.rod-of-moses-automation-test-fixture'
            if (-not (Test-Path -LiteralPath $markerPath -PathType Leaf) -or (Get-Content -LiteralPath $markerPath -Raw -ErrorAction Stop).Trim() -cne 'ROD-OF-MOSES-AUTOMATION-TEST-FIXTURE-V1') { throw "TestFixture mode requires the exact fixture marker: $markerPath" }
        }
    }
    return $actualRoot
}
function Get-RomUtcTimestamp {
    return [DateTimeOffset]::UtcNow.ToString('o')
}

function New-RomReportStage {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string]$Name,
        [Parameter(Mandatory = $true)][ValidateSet('SUCCESS', 'FAILED')][string]$Status,
        [Parameter(Mandatory = $true)][string]$StartedAtUtc,
        [Parameter(Mandatory = $true)][string]$CompletedAtUtc,
        [Parameter(Mandatory = $true)][double]$DurationSeconds,
        [AllowNull()][Nullable[int]]$ExitCode,
        [AllowNull()][string]$FailureMessage,
        [AllowNull()][string]$LogPath,
        [AllowNull()][string]$JUnitPath
    )

    return [pscustomobject]@{
        Name = $Name
        Status = $Status
        StartedAtUtc = $StartedAtUtc
        CompletedAtUtc = $CompletedAtUtc
        DurationSeconds = [math]::Max(0, $DurationSeconds)
        ExitCode = $ExitCode
        FailureMessage = $FailureMessage
        LogPath = $LogPath
        JUnitPath = $JUnitPath
    }
}

function Get-RomJUnitSummary {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string[]]$Path
    )

    $paths = @($Path | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
    $empty = [pscustomobject]@{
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

    if ($paths.Count -eq 0) {
        $empty.Error = 'No JUnit paths were supplied.'
        return $empty
    }

    $totals = @{ Total = 0; Failures = 0; Disabled = 0; Skipped = 0; Errors = 0 }
    $errorsKnown = $true
    foreach ($file in $paths) {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
            $empty.Error = "JUnit report was not found: $file"
            return $empty
        }

        try {
            $document = New-Object System.Xml.XmlDocument
            $document.XmlResolver = $null
            $document.Load([System.IO.Path]::GetFullPath($file))
            $root = $document.DocumentElement
            if ($null -eq $root) {
                throw 'The XML document has no root element.'
            }

            if ($root.LocalName -eq 'testsuite') {
                $suites = @($root)
            } elseif ($root.LocalName -eq 'testsuites') {
                $suites = @($root.SelectNodes('./testsuite'))
            } else {
                throw "Unsupported JUnit root element '$($root.LocalName)'."
            }
            if ($suites.Count -eq 0) {
                throw 'The JUnit document contains no test suites.'
            }

            foreach ($suite in $suites) {
                foreach ($metric in @('Total', 'Failures', 'Disabled', 'Skipped')) {
                    $attribute = switch ($metric) {
                        'Total' { 'tests' }
                        'Failures' { 'failures' }
                        'Disabled' { 'disabled' }
                        'Skipped' { 'skipped' }
                    }
                    if (-not $suite.HasAttribute($attribute)) {
                        if ($metric -eq 'Disabled') { continue }
                        throw "JUnit suite is missing required '$attribute' attribute."
                    }
                    $value = 0
                    if (-not [int]::TryParse($suite.GetAttribute($attribute), [ref]$value) -or $value -lt 0) {
                        throw "JUnit suite has an invalid '$attribute' value."
                    }
                    $totals[$metric] += $value
                }

                if ($suite.HasAttribute('errors')) {
                    $errorCount = 0
                    if (-not [int]::TryParse($suite.GetAttribute('errors'), [ref]$errorCount) -or $errorCount -lt 0) {
                        throw "JUnit suite has an invalid 'errors' value."
                    }
                    $totals.Errors += $errorCount
                } else {
                    $errorsKnown = $false
                }
            }
        } catch {
            $empty.Error = "Could not parse JUnit report '$file': $($_.Exception.Message)"
            return $empty
        }
    }

    $passed = $totals.Total - $totals.Failures - $totals.Skipped - $totals.Disabled
    if ($passed -lt 0) {
        $empty.Error = 'JUnit failure/skipped/disabled counts exceed the total test count.'
        return $empty
    }

    return [pscustomobject]@{
        Available = $true
        Total = $totals.Total
        Passed = $passed
        Failures = $totals.Failures
        Errors = if ($errorsKnown) { $totals.Errors } else { $null }
        Disabled = $totals.Disabled
        Skipped = $totals.Skipped
        JUnitPaths = @($paths | ForEach-Object { [System.IO.Path]::GetFullPath($_) })
        Error = $null
    }
}

function New-RomReportV2 {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][System.Collections.IDictionary]$Run,
        [Parameter(Mandatory = $true)][object[]]$Stages,
        [Parameter(Mandatory = $true)][System.Collections.IDictionary]$Tests,
        [Parameter(Mandatory = $true)][System.Collections.IDictionary]$Artifacts
    )

    foreach ($required in @('RunId', 'StartedAtUtc', 'CompletedAtUtc', 'DurationSeconds', 'Repository', 'Backend', 'EntryPoint', 'Action', 'Configuration', 'Status', 'ExitCode', 'FailureStage', 'FailureMessage')) {
        if (-not $Run.Contains($required)) {
            throw "Report Run section is missing required field '$required'."
        }
    }
    foreach ($required in @('Total', 'Passed', 'Failures', 'Errors', 'Disabled', 'Skipped', 'JUnitPaths')) {
        if (-not $Tests.Contains($required)) {
            throw "Report Tests section is missing required field '$required'."
        }
    }
    foreach ($required in @('JsonSummaryPath', 'TextSummaryPath', 'LogPaths')) {
        if (-not $Artifacts.Contains($required)) {
            throw "Report Artifacts section is missing required field '$required'."
        }
    }

    return [pscustomobject]@{
        SchemaVersion = 2
        Run = [pscustomobject]$Run
        Stages = @($Stages)
        Tests = [pscustomobject]$Tests
        Artifacts = [pscustomobject]$Artifacts
    }
}

function Write-RomReportFiles {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][object]$Report,
        [Parameter(Mandatory = $true)][string]$JsonPath,
        [AllowNull()][string]$TextPath,
        [string[]]$TextLines = @()
    )

    $result = [pscustomobject]@{
        Success = $false
        JsonPath = $null
        TextPath = $null
        Error = $null
    }

    try {
        $jsonFullPath = [System.IO.Path]::GetFullPath($JsonPath)
        $jsonParent = Split-Path -Parent $jsonFullPath
        if (-not (Test-Path -LiteralPath $jsonParent -PathType Container)) {
            throw "JSON report directory does not exist: $jsonParent"
        }
        if (-not [string]::IsNullOrWhiteSpace($TextPath)) {
            $textFullPath = [System.IO.Path]::GetFullPath($TextPath)
            $textParent = Split-Path -Parent $textFullPath
            if (-not (Test-Path -LiteralPath $textParent -PathType Container)) {
                throw "Text report directory does not exist: $textParent"
            }
            Set-Content -LiteralPath $textFullPath -Value $TextLines -Encoding UTF8
            $result.TextPath = $textFullPath
        }

        $json = ConvertTo-Json -InputObject $Report -Depth 10
        Set-Content -LiteralPath $jsonFullPath -Value $json -Encoding UTF8
        $result.JsonPath = $jsonFullPath
        $result.Success = $true
    } catch {
        $result.Error = $_.Exception.Message
    }
    return $result
}

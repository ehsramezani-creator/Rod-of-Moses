[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$helper = Join-Path $PSScriptRoot '..\automation-report.ps1'
if (-not (Test-Path -LiteralPath $helper -PathType Leaf)) {
    throw "Report helper was not found: $helper"
}
. $helper

$fixtureRoot = Join-Path ([System.IO.Path]::GetTempPath()) ('RodOfMoses-ReportV2-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixtureRoot | Out-Null

function Assert-ReportTest {
    param([bool]$Condition, [string]$Message)
    if (-not $Condition) { throw "ASSERTION FAILED: $Message" }
    Write-Host "PASS: $Message"
}

try {
    $validSingle = Join-Path $fixtureRoot 'valid-single.xml'
    $validMultiple = Join-Path $fixtureRoot 'valid-multiple.xml'
    $missingAttribute = Join-Path $fixtureRoot 'missing-attribute.xml'
    $invalidCount = Join-Path $fixtureRoot 'invalid-count.xml'
    $malformed = Join-Path $fixtureRoot 'malformed.xml'

    Set-Content -LiteralPath $validSingle -Encoding UTF8 -Value '<testsuite tests="5" failures="1" errors="0" skipped="1" />'
    Set-Content -LiteralPath $validMultiple -Encoding UTF8 -Value '<testsuites><testsuite tests="2" failures="0" errors="0" skipped="0" /><testsuite tests="3" failures="1" errors="0" skipped="1" /></testsuites>'
    Set-Content -LiteralPath $missingAttribute -Encoding UTF8 -Value '<testsuite tests="1" failures="0" errors="0" />'
    Set-Content -LiteralPath $invalidCount -Encoding UTF8 -Value '<testsuite tests="x" failures="0" errors="0" skipped="0" />'
    Set-Content -LiteralPath $malformed -Encoding UTF8 -Value '<testsuite tests="2"'

    $single = Get-RomJUnitSummary -Path @($validSingle)
    Assert-ReportTest ($single.Available -and $single.Total -eq 5 -and $single.Passed -eq 3 -and $single.Failures -eq 1 -and $single.Skipped -eq 1) 'single testsuite counts'
    $multiple = Get-RomJUnitSummary -Path @($validMultiple)
    Assert-ReportTest ($multiple.Available -and $multiple.Total -eq 5 -and $multiple.Passed -eq 3 -and $multiple.Failures -eq 1 -and $multiple.Skipped -eq 1) 'multiple testsuite aggregation'

    foreach ($badPath in @($missingAttribute, $invalidCount, $malformed)) {
        $bad = Get-RomJUnitSummary -Path @($badPath)
        Assert-ReportTest ((-not $bad.Available) -and $null -eq $bad.Total -and -not [string]::IsNullOrWhiteSpace($bad.Error)) ("reject invalid JUnit: " + (Split-Path -Leaf $badPath))
    }

    $none = Get-RomJUnitSummary -Path @('   ')
    Assert-ReportTest ((-not $none.Available) -and $null -eq $none.Total) 'missing JUnit remains unknown/null'

    $started = Get-RomUtcTimestamp
    $stage = New-RomReportStage -Name 'Test' -Status 'SUCCESS' -StartedAtUtc $started -CompletedAtUtc (Get-RomUtcTimestamp) -DurationSeconds 0.25 -ExitCode 0 -FailureMessage $null -LogPath (Join-Path $fixtureRoot 'test.log') -JUnitPath $validSingle
    $run = [ordered]@{
        RunId = 'fixture-run'
        StartedAtUtc = $started
        CompletedAtUtc = Get-RomUtcTimestamp
        DurationSeconds = 0.25
        Repository = [ordered]@{ Root = 'fixture'; Branch = 'test'; Commit = '0000000' }
        Backend = 'Native'
        EntryPoint = 'automation-report.tests.ps1'
        Action = 'test'
        Configuration = 'Debug'
        Status = 'SUCCESS'
        ExitCode = 0
        FailureStage = $null
        FailureMessage = $null
    }
    $tests = [ordered]@{
        Total = $single.Total
        Passed = $single.Passed
        Failures = $single.Failures
        Errors = $single.Errors
        Skipped = $single.Skipped
        JUnitPaths = @($single.JUnitPaths)
    }
    $artifacts = [ordered]@{
        JsonSummaryPath = Join-Path $fixtureRoot 'summary.json'
        TextSummaryPath = Join-Path $fixtureRoot 'summary.txt'
        LogPaths = @((Join-Path $fixtureRoot 'test.log'))
    }
    $report = New-RomReportV2 -Run $run -Stages @($stage) -Tests $tests -Artifacts $artifacts
    Assert-ReportTest ($report.SchemaVersion -eq 2 -and $report.Stages.Count -eq 1 -and $report.Tests.Total -eq 5) 'v2 report contract construction'

    $written = Write-RomReportFiles -Report $report -JsonPath $artifacts.JsonSummaryPath -TextPath $artifacts.TextSummaryPath -TextLines @('SchemaVersion: 2', 'Fixture report')
    Assert-ReportTest ($written.Success -and (Test-Path -LiteralPath $written.JsonPath -PathType Leaf) -and (Test-Path -LiteralPath $written.TextPath -PathType Leaf)) 'JSON and text report writing'
    $roundTrip = Get-Content -LiteralPath $written.JsonPath -Raw | ConvertFrom-Json
    Assert-ReportTest ($roundTrip.SchemaVersion -eq 2 -and $roundTrip.Run.RunId -eq 'fixture-run') 'JSON round-trip'

    Write-Host 'ALL REPORT V2 FIXTURE TESTS PASSED'
}
finally {
    if (Test-Path -LiteralPath $fixtureRoot -PathType Container) {
        Remove-Item -LiteralPath $fixtureRoot -Recurse -Force
    }
}

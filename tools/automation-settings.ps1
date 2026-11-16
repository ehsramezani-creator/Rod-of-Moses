# Shared automation settings reader.
# Compatible with Windows PowerShell 5.1 and PowerShell 7.
# This file defines functions only; callers decide when to load settings.

function Get-RodAutomationSettings {
    [CmdletBinding()]
    param(
        [Parameter()]
        [string]$SettingsPath
    )

    if ([string]::IsNullOrWhiteSpace($SettingsPath)) {
        $SettingsPath = Join-Path $PSScriptRoot "automation.settings.json"
    }

    if (-not (Test-Path -LiteralPath $SettingsPath -PathType Leaf)) {
        throw "Automation settings file was not found: $SettingsPath"
    }

    try {
        $raw = Get-Content -LiteralPath $SettingsPath -Raw -ErrorAction Stop
        $settings = ConvertFrom-Json -InputObject $raw -ErrorAction Stop
    }
    catch {
        throw "Unable to read or parse automation settings '$SettingsPath': $($_.Exception.Message)"
    }

    if ($null -eq $settings -or $settings -isnot [pscustomobject]) {
        throw "Automation settings must contain a JSON object at the root."
    }
    if ($settings.schemaVersion -ne 1) {
        throw "Unsupported automation settings schemaVersion. Expected 1."
    }

    foreach ($name in @("build", "vcpkg", "reports")) {
        if ($null -eq $settings.$name -or $settings.$name -isnot [pscustomobject]) {
            throw "Automation settings section '$name' is missing or invalid."
        }
    }

    $build = $settings.build
    if ([string]::IsNullOrWhiteSpace([string]$build.targetTriplet) -or
        [string]$build.targetTriplet -ne "x64-windows") {
        throw "build.targetTriplet must be 'x64-windows'."
    }

    if ($null -eq $build.parallel -or $build.parallel -isnot [pscustomobject]) {
        throw "build.parallel is missing or invalid."
    }
    foreach ($name in @("localDefault", "sharedRunnerDefault")) {
        $value = $build.parallel.$name
        # ConvertFrom-Json may produce Int64 for JSON integer literals.
        if ($null -eq $value -or
            (($value -isnot [int]) -and ($value -isnot [long])) -or
            $value -lt 1) {
            throw "build.parallel.$name must be a positive integer."
        }
    }
    if ($build.parallel.ciMode -ne "runner-default") {
        throw "build.parallel.ciMode must be 'runner-default'."
    }

    if ($null -eq $build.windowsDeployment -or
        $build.windowsDeployment -isnot [pscustomobject]) {
        throw "build.windowsDeployment is missing or invalid."
    }
    foreach ($name in @("ldmConfigure", "sharedRunnerDefault", "ci")) {
        if ($build.windowsDeployment.$name -notin @("ON", "OFF")) {
            throw "build.windowsDeployment.$name must be ON or OFF."
        }
    }

    if ($null -eq $build.configurations -or
        @($build.configurations).Count -ne 2 -or
        @($build.configurations) -notcontains "Debug" -or
        @($build.configurations) -notcontains "Release") {
        throw "build.configurations must contain exactly Debug and Release."
    }

    if ($settings.vcpkg.baselineSource -ne "InputSource/vcpkg.json" -or
        $settings.vcpkg.baselineProperty -ne "builtin-baseline") {
        throw "vcpkg baseline must be sourced only from InputSource/vcpkg.json."
    }
    $expectedPrecedence = @("parameter", "VCPKG_ROOT", "VCPKG_INSTALLATION_ROOT")
    $actualPrecedence = @($settings.vcpkg.rootPrecedence)
    if ($actualPrecedence.Count -ne $expectedPrecedence.Count) {
        throw "vcpkg.rootPrecedence has an invalid number of entries."
    }
    for ($i = 0; $i -lt $expectedPrecedence.Count; $i++) {
        if ($actualPrecedence[$i] -ne $expectedPrecedence[$i]) {
            throw "vcpkg.rootPrecedence must be parameter, VCPKG_ROOT, VCPKG_INSTALLATION_ROOT."
        }
    }

    if ($settings.reports.schemaVersion -ne 2 -or
        $settings.reports.writeLegacyV1FieldsDuringMigration -isnot [bool]) {
        throw "reports schema settings are missing or invalid."
    }

    return $settings
}

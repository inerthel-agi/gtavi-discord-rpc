# Builds, tests, then copies the plugin next to vise_core.dll: in the launcher folder or in its bin folder. An existing discord-rpc.ini is kept.
# -PackageZip also writes build\discord-rpc.zip, ready to share, with the client_id of package\plugins\discord-rpc.ini.
#Requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$TargetDir,
    [switch]$PackageZip
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$build = "$PSScriptRoot\build"
$package = "$PSScriptRoot\package" # same folders as next to vise_core.dll

function Invoke-Step([string]$Name, [string]$File, [string[]]$Arguments) {
    Write-Host "== $Name"
    & $File @Arguments | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "$Name failed (exit code $LASTEXITCODE)" }
}

function Assert-PowerShellScript([string]$Path) {
    $errors = $null
    [void][System.Management.Automation.Language.Parser]::ParseFile($Path, [ref]$null, [ref]$errors)
    if ($errors) { throw "$Path line $($errors[0].Extent.StartLineNumber): $($errors[0].Message)" }
    # Without a BOM, Windows PowerShell 5.1 reads the file as ANSI and garbles the accents.
    if (([IO.File]::ReadAllBytes($Path)[0..2] -join ',') -ne '239,187,191') { throw "$Path must be UTF-8 with BOM" }
}

function Copy-Payload([string]$Destination) {
    New-Item -ItemType Directory -Force -Path "$Destination\plugins", "$Destination\tools" | Out-Null
    # The plugin first: the game locks it while it runs, and nothing else is copied then.
    Copy-Item -LiteralPath "$build\Release\discord-rpc.asi" -Destination "$Destination\plugins" -Force
    Copy-Item -LiteralPath "$build\Release\test_ipc.exe" -Destination "$Destination\tools" -Force # Test Live button
    foreach ($file in Get-ChildItem -LiteralPath $package -Recurse -File) {
        $relative = $file.FullName.Substring($package.Length + 1)
        $target = Join-Path $Destination $relative
        if ($relative -eq 'plugins\discord-rpc.ini' -and (Test-Path -LiteralPath $target)) {
            Write-Host "$relative kept as it is"
            continue
        }
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        Copy-Item -LiteralPath $file.FullName -Destination $target -Force
    }
}

$runner = $TargetDir, "$TargetDir\bin" | Where-Object { Test-Path -LiteralPath "$_\vise_core.dll" } |
    Select-Object -First 1
if (-not $runner) { throw "no vise_core.dll in '$TargetDir' or in its bin folder: install VISE in this launcher first" }
$TargetDir = $runner

# 1. Build
$cmake = Get-Command cmake -CommandType Application -ErrorAction SilentlyContinue |
    Select-Object -First 1 -ExpandProperty Source
if (-not $cmake) {
    $visualStudio = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products * -latest `
        -requires Microsoft.VisualStudio.Component.VC.CMake.Project -property installationPath
    $cmake = "$visualStudio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
}
Invoke-Step 'configure' $cmake @('-S', $PSScriptRoot, '-B', $build, '-A', 'x64')
Invoke-Step 'build' $cmake @('--build', $build, '--config', 'Release')

# 2. Checks: nothing is copied when one fails
Invoke-Step 'plugin tests' "$build\Release\test_ipc.exe"
Write-Host '== settings window'
Assert-PowerShellScript "$package\tools\discord-rpc-settings.ps1"
Invoke-Step 'settings window tests' 'powershell.exe' @(
    '-NoProfile', '-STA', '-ExecutionPolicy', 'Bypass', '-File', "$PSScriptRoot\tests\test_settings.ps1")
$modTest = Get-ChildItem -Path "$PSScriptRoot\vise-sdk" -Recurse -Filter 'vise-mod-test.exe' |
    Select-Object -First 1 -ExpandProperty FullName
if (-not $modTest) { throw 'vise-mod-test.exe not found: extract the VISE SDK into vise-sdk' }
$localAppData = $env:LOCALAPPDATA
$env:LOCALAPPDATA = "$build\luau-test" # else the menu under test replaces the game's own custom_menu.json
try {
    Invoke-Step 'in-game menu tests (Luau)' $modTest @("$package\scripts", '--tests', "$PSScriptRoot\tests")
} finally {
    $env:LOCALAPPDATA = $localAppData
}

# 3. Deploy
Write-Host "== deploy to $TargetDir"
Copy-Payload $TargetDir

# 4. Package
if ($PackageZip) {
    Write-Host '== package'
    $stage = "$build\package"
    $zip = "$build\discord-rpc.zip"
    Remove-Item -LiteralPath $stage, $zip -Recurse -Force -ErrorAction SilentlyContinue
    Copy-Payload $stage
    Copy-Item -LiteralPath "$PSScriptRoot\README.md" -Destination "$stage\discord-rpc-README.md"

    # The .asi contains these name tables: their MIT licenses go with it, after the plugin's own.
    $notices = [IO.File]::ReadAllLines("$PSScriptRoot\LICENSE")
    $notices += foreach ($table in 'vehicle_names', 'street_names') {
        ''
        foreach ($line in [IO.File]::ReadAllLines("$PSScriptRoot\src\data\$table.inc")) {
            if (-not $line.StartsWith('//')) { break }
            $line.Substring(2).TrimStart()
        }
    }
    [IO.File]::WriteAllLines("$stage\discord-rpc-licenses.txt", [string[]]$notices)

    $leaks = Get-ChildItem -Path $stage -Recurse -File -Include *.ps1, *.ini, *.cmd, *.luau, *.md, *.txt |
        Select-String -SimpleMatch '\Users\'
    if ($leaks) { throw "personal path in the package: $($leaks -join '; ')" }

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip)
    Write-Host $zip
}
Write-Host 'done'

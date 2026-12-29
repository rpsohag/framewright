<#
.SYNOPSIS
    Configures and builds Framewright from any PowerShell prompt.
.EXAMPLE
    .\scripts\build.ps1               # release build
    .\scripts\build.ps1 -Test         # build, then run the tests
    .\scripts\build.ps1 -Run          # build, then start the app
    .\scripts\build.ps1 -Preset debug
#>
[CmdletBinding()]
param([ValidateSet('release', 'debug', 'asan')][string]$Preset = 'release', [switch]$Test, [switch]$Run, [string]$Target)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

if (-not (Test-Path (Join-Path $root 'third_party\ffmpeg\include')) -or -not (Test-Path (Join-Path $root 'third_party\qt\lib\cmake'))) {
    & (Join-Path $PSScriptRoot 'setup-deps.ps1')
}

if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio 2022 or newer is required.' }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'Install the "Desktop development with C++" workload in the Visual Studio Installer.' }
    # Import the developer environment into this process.
    $env:PATH = "$(Split-Path $vswhere);$env:PATH" # vcvars looks for vswhere itself
    cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "Env:$($Matches[1])" -Value $Matches[2] }
    }
    $env:PATH = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;$env:PATH"
}

Push-Location $root
try {
    if (-not (Test-Path "build\$Preset\build.ninja")) {
        cmake --preset $Preset
        if ($LASTEXITCODE) { throw 'Configuration failed.' }
    }
    $buildArgs = @('--build', '--preset', $Preset)
    if ($Target) { $buildArgs += @('--target', $Target) }
    $buildArgs += @('--', '-k', '0') # report every error, not just the first
    cmake @buildArgs
    if ($LASTEXITCODE) { throw 'Build failed.' }
    if ($Test) {
        ctest --preset $Preset
        if ($LASTEXITCODE) { throw 'Tests failed.' }
    }
    if ($Run) { Start-Process "build\$Preset\bin\Framewright.exe" }
} finally { Pop-Location }

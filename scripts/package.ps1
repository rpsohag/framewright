<#
.SYNOPSIS
    Builds a self-contained zip of Framewright in dist\, including the libraries and licence texts it needs.
#>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
& (Join-Path $PSScriptRoot 'build.ps1') -Target Framewright

$version = ([regex]'project\(\s*Framewright\s+VERSION\s+([\d.]+)').Match((Get-Content -Raw (Join-Path $root 'CMakeLists.txt'))).Groups[1].Value
if (-not $version) { throw 'Could not read the version from CMakeLists.txt.' }
$name = "Framewright-$version-win64"
$dist = Join-Path $root 'dist'
$stage = Join-Path $dist $name
$zip = "$stage.zip"
foreach ($old in $stage, $zip) { if (Test-Path $old) { Remove-Item -Recurse -Force $old } }
New-Item -ItemType Directory -Force $stage | Out-Null

$bin = Join-Path $root 'build\release\bin'
Copy-Item (Join-Path $bin 'Framewright.exe') $stage
Copy-Item (Join-Path $bin '*.dll') $stage
foreach ($plugins in 'platforms', 'styles', 'imageformats', 'iconengines', 'sqldrivers') {
    Copy-Item -Recurse (Join-Path $bin $plugins) $stage
}

# The Visual C++ runtime, next to the program so that nothing has to be installed.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -property installationPath
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT" -Directory | Sort-Object FullName | Select-Object -Last 1
if (-not $crt) { throw 'The Visual C++ redistributable files were not found in Visual Studio.' }
Copy-Item (Join-Path $crt.FullName '*.dll') $stage
# The speech recognizer, which is downloaded when it is first used, also needs the OpenMP part.
Copy-Item (Join-Path $crt.Parent.FullName 'Microsoft.VC*.OpenMP\vcomp140.dll') $stage

$licenses = New-Item -ItemType Directory (Join-Path $stage 'licenses')
Copy-Item (Join-Path $root 'THIRD-PARTY-NOTICES.md') $licenses
Copy-Item (Join-Path $root 'third_party\ffmpeg\LICENSE.txt') (Join-Path $licenses 'LGPL-3.0.txt')
Copy-Item (Join-Path $root 'licenses\*') $licenses

Compress-Archive -Path $stage -DestinationPath $zip
Write-Host "Created $zip ($([math]::Round((Get-Item $zip).Length / 1MB)) MB)"

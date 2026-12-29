<#
.SYNOPSIS
    Downloads and unpacks the prebuilt third-party dependencies into third_party\.

.DESCRIPTION
    * Qt 6.8.3 (MSVC 2022 x64)  - from the official download.qt.io repository, SHA-1 verified.
    * FFmpeg 8.1 LGPL shared    - from the FFmpeg-Builds (BtbN) GitHub releases, SHA-256 verified.

    Only the pieces Framewright uses are fetched (~125 MB download, ~900 MB unpacked).
    Nothing is installed system-wide. Re-running skips whatever is already present;
    use -Force to fetch everything again.
#>
[CmdletBinding()]
param([switch]$Force)

$ErrorActionPreference = 'Stop'
$root       = Split-Path -Parent $PSScriptRoot
$thirdParty = Join-Path $root 'third_party'
$cache      = Join-Path $thirdParty '_downloads'
$qtDir      = Join-Path $thirdParty 'qt'
$ffDir      = Join-Path $thirdParty 'ffmpeg'
$curl       = Join-Path $env:SystemRoot 'System32\curl.exe'
$tar        = Join-Path $env:SystemRoot 'System32\tar.exe'

$qtBase = 'https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_683/qt6_683/qt.qt6.683.win64_msvc2022_64'
# Official mirrors (from download.qt.io's own mirror list). Checksums always come from download.qt.io itself,
# so a stale or tampered mirror is detected.
$qtMirrors = @(
    'https://mirrors.20i.com/pub/qt.io',
    'https://mirror.accum.se/mirror/qt.io/qtproject',
    'https://qt.mirror.constant.com',
    'https://ftp.fau.de/qtproject')
$qtPath = $qtBase.Replace('https://download.qt.io', '')
$qtPre  = '6.8.3-0-202503201308'
$qtSuf  = 'Windows-Windows_11_23H2-MSVC2022-Windows-Windows_11_23H2-X86_64.7z'
$qtArchives = @("${qtPre}qtbase-$qtSuf", "${qtPre}qtsvg-$qtSuf")

$ffBase = 'https://github.com/BtbN/FFmpeg-Builds/releases/download/latest'
$ffZip  = 'ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip'

function Assert-Exit([string]$what) { if ($LASTEXITCODE -ne 0) { throw "$what failed (exit code $LASTEXITCODE)" } }

# Downloads one file as parallel byte ranges spread over the mirrors; returns $false if that did not work out.
function Get-Segmented([string]$name, [string]$outFile) {
    $head = & $curl --silent --head --location --max-time 20 "$($qtMirrors[0])$qtPath/$name"
    $len = ($head | Select-String '^Content-Length:\s*(\d+)' | Select-Object -Last 1).Matches.Groups[1].Value -as [long]
    if (-not $len) { return $false }
    $parts = [Math]::Max(1, [Math]::Min(12, [int]($len / 3MB)))
    $size = [long][Math]::Ceiling($len / $parts)
    $cfg = @()
    for ($i = 0; $i -lt $parts; $i++) {
        if ($i) { $cfg += 'next' }
        $m = $qtMirrors[$i % $qtMirrors.Count]
        $cfg += "url = `"$m$qtPath/$name`""
        $cfg += "range = $($i * $size)-$([Math]::Min($len, ($i + 1) * $size) - 1)"
        $cfg += "output = `"$($outFile.Replace('\','/')).part$i`""
        $cfg += 'fail', 'location', 'silent', 'show-error', 'retry = 3', 'connect-timeout = 15'
    }
    $cfgFile = "$outFile.curl"
    [IO.File]::WriteAllLines($cfgFile, $cfg)
    & $curl --parallel --parallel-max 12 --config $cfgFile
    $ok = $LASTEXITCODE -eq 0
    if ($ok) {
        $out = [IO.File]::Create($outFile)
        try { for ($i = 0; $i -lt $parts; $i++) { $b = [IO.File]::ReadAllBytes("$outFile.part$i"); $out.Write($b, 0, $b.Length) } }
        finally { $out.Dispose() }
    }
    Remove-Item "$outFile.part*", $cfgFile -ErrorAction SilentlyContinue
    return $ok
}

New-Item -ItemType Directory -Force $cache | Out-Null

$needQt = $Force -or -not (Test-Path (Join-Path $qtDir 'lib\cmake\Qt6Svg\Qt6SvgConfig.cmake'))
$needFf = $Force -or -not (Test-Path (Join-Path $ffDir 'include\libavcodec\avcodec.h'))

$urls = @()
if ($needQt) { foreach ($a in $qtArchives) { $urls += "$qtBase/$a.sha1" } }
if ($needFf) { if ($Force -or -not (Test-Path (Join-Path $cache $ffZip))) { $urls += "$ffBase/$ffZip" }; $urls += "$ffBase/checksums.sha256" }

if ($urls.Count -eq 0) { Write-Host 'Dependencies already present in third_party\. Use -Force to refresh.'; return }

Write-Host "Downloading $($urls.Count) files..."
Push-Location $cache
try {
    & $curl --parallel --fail --location --silent --show-error --retry 3 --remote-name-all @urls
    Assert-Exit 'Download'
} finally { Pop-Location }

if ($needQt) {
    New-Item -ItemType Directory -Force $qtDir | Out-Null
    foreach ($a in $qtArchives) {
        $file = Join-Path $cache $a
        $want = ((Get-Content "$file.sha1" -Raw).Trim() -split '\s+')[0]
        if (-not (Test-Path $file) -or (Get-FileHash $file -Algorithm SHA1).Hash -ne $want) {
            Write-Host "Downloading $a"
            if (-not (Get-Segmented $a $file)) {
                & $curl --fail --location --show-error --retry 3 --output $file "$qtBase/$a"
                Assert-Exit 'Qt download'
            }
        }
        $have = (Get-FileHash $file -Algorithm SHA1).Hash
        if ($want -ne $have) { throw "Checksum mismatch for $a" }
        Write-Host "Unpacking $a"
        & $tar -xf $file -C $qtDir
        Assert-Exit 'Unpacking Qt'
    }
    # The repository archives carry no qt.conf / licence choice; both are normally written by the installer.
    [IO.File]::WriteAllText((Join-Path $qtDir 'bin\qt.conf'), "[Paths]`nPrefix=..`n")
}

if ($needFf) {
    $file = Join-Path $cache $ffZip
    $line = Get-Content (Join-Path $cache 'checksums.sha256') | Where-Object { $_ -match [regex]::Escape($ffZip) + '$' } | Select-Object -First 1
    if (-not $line) { throw "No published checksum for $ffZip" }
    $want = ($line.Trim() -split '\s+')[0]
    $have = (Get-FileHash $file -Algorithm SHA256).Hash
    if ($want -ne $have) {
        # The "latest" build is replaced regularly, so a cached copy goes out of date. Fetch it once more.
        Write-Host "The cached $ffZip is out of date, downloading the current one"
        & $curl --fail --location --silent --show-error --retry 3 --output $file "$ffBase/$ffZip"
        Assert-Exit "Downloading $ffZip"
        if ($want -ne (Get-FileHash $file -Algorithm SHA256).Hash) { throw "Checksum mismatch for $ffZip" }
    }
    Write-Host "Unpacking $ffZip"
    $tmp = Join-Path $thirdParty '_ffmpeg_unpack'
    if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
    New-Item -ItemType Directory -Force $tmp | Out-Null
    & $tar -xf $file -C $tmp
    Assert-Exit 'Unpacking FFmpeg'
    if (Test-Path $ffDir) { Remove-Item -Recurse -Force $ffDir }
    Move-Item (Get-ChildItem $tmp -Directory | Select-Object -First 1).FullName $ffDir
    Remove-Item -Recurse -Force $tmp
}

Write-Host 'Dependencies ready:'
Write-Host "  Qt      $qtDir"
Write-Host "  FFmpeg  $ffDir"

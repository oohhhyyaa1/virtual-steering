# Builds the PC release zip: pc\build\VirtualSteering-PC.zip
# Contents: VirtualSteering.exe, VirtualSteeringScs.dll (ETS2/ATS plugin), allow-firewall.ps1, README.txt
# Run after: cmake --build pc/build --config Release
# -PlatformTools <folder>: Google's unmodified platform-tools (adb.exe, AdbWinApi.dll, AdbWinUsbApi.dll, NOTICE.txt) to ship in platform-tools\
#   next to the exe, with pc\platform-tools-notice.txt saying it is Google's. Without it the zip has no adb and USB mode needs the user's own.
param([string]$PlatformTools = '')
$ErrorActionPreference = 'Stop'
$pc = $PSScriptRoot
$rel = Join-Path $pc 'build\Release'
$files = @(
    @{ src = Join-Path $rel 'VirtualSteering.exe';    name = 'VirtualSteering.exe' },
    @{ src = Join-Path $rel 'VirtualSteeringScs.dll'; name = 'VirtualSteeringScs.dll' },
    @{ src = Join-Path $pc 'allow-firewall.ps1';      name = 'allow-firewall.ps1' },
    @{ src = Join-Path $pc 'release-readme.txt';      name = 'README.txt' }
)
foreach ($f in $files) { if (-not (Test-Path $f.src)) { throw "Missing $($f.src). Build Release first." } }

$stage = Join-Path $pc 'build\package\VirtualSteering-PC'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null
foreach ($f in $files) { Copy-Item $f.src (Join-Path $stage $f.name) }

if ($PlatformTools) {
    $pt = Join-Path $stage 'platform-tools'
    New-Item -ItemType Directory -Force $pt | Out-Null
    foreach ($n in 'adb.exe', 'AdbWinApi.dll', 'AdbWinUsbApi.dll', 'NOTICE.txt') {
        $f = Join-Path $PlatformTools $n
        if (-not (Test-Path $f)) { throw "Missing $f in the platform-tools folder" }
        Copy-Item $f $pt
    }
    Copy-Item (Join-Path $pc 'platform-tools-notice.txt') (Join-Path $pt 'READ-ME-adb-is-Googles.txt')
}

$zip = Join-Path $pc 'build\VirtualSteering-PC.zip'
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
Write-Output "Built $zip ($([math]::Round((Get-Item $zip).Length / 1KB)) KB)"

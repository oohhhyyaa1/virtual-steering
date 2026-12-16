# Builds the PC release zip: pc\build\VirtualSteering-PC.zip
# Contents: VirtualSteering.exe, VirtualSteeringScs.dll (ETS2/ATS plugin), allow-firewall.ps1, README.txt
# Run after: cmake --build pc/build --config Release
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

$zip = Join-Path $pc 'build\VirtualSteering-PC.zip'
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
Write-Output "Built $zip ($([math]::Round((Get-Item $zip).Length / 1KB)) KB)"

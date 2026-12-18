# Makes the release APK: takes the unsigned APK that GitHub built from a commit and signs it with the key on this PC.
# F-Droid builds the same commit itself and compares, so the release must come from that build, not from build.ps1.
# Usage:  .\sign-release.ps1            -> newest commit on GitHub's main branch
#         .\sign-release.ps1 <commit>   -> that commit (full hash)
# Result: build\release\VirtualSteering.apk
param([string]$Commit)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$repo = 'oohhhyyaa1/virtual-steering'
$bt = Join-Path (Split-Path -Parent $root) 'tools\android-sdk\build-tools\36.0.0'
$out = Join-Path $root 'build\release'

if (-not $Commit) { $Commit = gh api "repos/$repo/commits/main" -q .sha }
$run = gh run list -R $repo --workflow Android --commit $Commit --status success --limit 1 --json databaseId -q '.[0].databaseId'
if (-not $run) { throw "GitHub has no finished Android build for $Commit. Start one: gh workflow run Android" }
if (Test-Path $out) { Remove-Item $out -Recurse -Force }
New-Item -ItemType Directory -Force $out | Out-Null
gh run download $run -R $repo -n virtual-steering-apk-unsigned -D $out
if ($LASTEXITCODE -ne 0) { throw 'Download failed' }
$unsigned = (Get-ChildItem $out -Filter *-unsigned.apk | Select-Object -First 1).FullName

# --alignment-preserved: signing must not move anything inside the file, or it no longer matches F-Droid's build.
& "$bt\apksigner.bat" sign --ks (Join-Path $root 'debug.keystore') --ks-pass pass:android --alignment-preserved true `
    --v1-signing-enabled false --v2-signing-enabled true --v3-signing-enabled true --v4-signing-enabled false `
    --out "$out\VirtualSteering.apk" $unsigned
if ($LASTEXITCODE -ne 0) { throw 'Signing failed' }
& "$bt\aapt2.exe" dump badging "$out\VirtualSteering.apk" | Select-Object -First 1
Write-Host "Signed build of $Commit -> $out\VirtualSteering.apk"

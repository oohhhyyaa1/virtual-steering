# Builds the Android app without Gradle, using only the SDK build-tools, kotlinc and the JDK.
# Usage:  .\build.ps1            -> build\VirtualSteering.apk
#         .\build.ps1 -Install   -> also installs and starts it on the USB-connected phone
param([switch]$Install)
$ErrorActionPreference = 'Stop'

$root   = Split-Path -Parent $MyInvocation.MyCommand.Path
$tools  = Join-Path (Split-Path -Parent $root) 'tools'
$sdk    = Join-Path $tools 'android-sdk'
$bt     = Join-Path $sdk 'build-tools\36.0.0'
$jar    = Join-Path $sdk 'platforms\android-36\android.jar'
$kotlinc = Join-Path $tools 'kotlinc\bin\kotlinc.bat'
$stdlib = Join-Path $tools 'kotlinc\lib\kotlin-stdlib.jar'
$adb    = Join-Path $tools 'platform-tools\adb.exe'
$out    = Join-Path $root 'build'

function Run($exe, [string[]]$argv) {
    & $exe @argv
    if ($LASTEXITCODE -ne 0) { throw "$([IO.Path]::GetFileName($exe)) failed ($LASTEXITCODE)" }
}

Remove-Item $out -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$out\dex" | Out-Null

# App id, version and SDK numbers live in build.gradle; aapt2 wants them in the manifest.
$gradle = Get-Content (Join-Path $root 'build.gradle') -Raw
function FromGradle($key) { if ($gradle -match "(?m)^\s*$key\s+'?([\w.]+)'?\s*$") { $Matches[1] } else { throw "$key not found in build.gradle" } }
$head = '<manifest package="{0}" android:versionCode="{1}" android:versionName="{2}" ' -f (FromGradle 'applicationId'), (FromGradle 'versionCode'), (FromGradle 'versionName')
$manifest = "$out\AndroidManifest.xml"
(Get-Content "$root\AndroidManifest.xml" -Raw).Replace('<manifest ', $head) | Out-File $manifest -Encoding utf8

Write-Host '1/5 Packaging manifest and resources (icon)'
Run "$bt\aapt2.exe" @('compile', '--dir', "$root\res", '-o', "$out\res.zip")
Run "$bt\aapt2.exe" @('link', '-I', $jar, '--manifest', $manifest, '-R', "$out\res.zip", '--auto-add-overlay',
    '--min-sdk-version', (FromGradle 'minSdk'), '--target-sdk-version', (FromGradle 'targetSdk'), '-o', "$out\base.apk")

Write-Host '2/5 Compiling Kotlin'
$sources = Get-ChildItem "$root\src" -Recurse -Filter *.kt | ForEach-Object FullName
Run $kotlinc (@($sources) + @('-cp', $jar, '-jvm-target', '17', '-nowarn', '-d', "$out\classes.jar"))

Write-Host '3/5 Converting to Android bytecode (dex)'
$ErrorActionPreference = 'Continue'  # d8 writes warnings to stderr
$d8log = & "$bt\d8.bat" @('--release', '--min-api', '26', '--lib', $jar, '--output', "$out\dex", "$out\classes.jar", $stdlib) 2>&1
if ($LASTEXITCODE -ne 0) { $d8log | Write-Host; throw 'd8 failed' }  # its Kotlin-metadata warnings are harmless, so hide them
$ErrorActionPreference = 'Stop'

Write-Host '4/5 Adding code to the APK'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::Open("$out\base.apk", 'Update')
Get-ChildItem "$out\dex" -Filter *.dex | ForEach-Object {
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $_.FullName, $_.Name) | Out-Null
}
$zip.Dispose()
Run "$bt\zipalign.exe" @('-f', '-p', '4', "$out\base.apk", "$out\aligned.apk")

Write-Host '5/5 Signing'
$ks = Join-Path $root 'debug.keystore'
if (-not (Test-Path $ks)) {
    Run 'keytool' @('-genkeypair', '-keystore', $ks, '-storepass', 'android', '-keypass', 'android', '-alias', 'debug',
        '-keyalg', 'RSA', '-keysize', '2048', '-validity', '10000', '-dname', 'CN=Virtual Steering Debug')
}
Run "$bt\apksigner.bat" @('sign', '--ks', $ks, '--ks-pass', 'pass:android', '--out', "$out\VirtualSteering.apk", "$out\aligned.apk")
Remove-Item "$out\base.apk", "$out\aligned.apk", "$out\classes.jar", "$out\dex", "$out\res.zip", $manifest -Recurse
$size = (Get-Item "$out\VirtualSteering.apk").Length / 1KB
Write-Host ("Built {0} ({1:N0} KB)" -f "$out\VirtualSteering.apk", $size)

if ($Install) {
    Run $adb @('install', '-r', "$out\VirtualSteering.apk")
    Run $adb @('shell', 'am', 'start', '-n', 'com.virtualsteering/.MainActivity')
}

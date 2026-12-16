# Lets the phone reach VirtualSteering.exe over Wi-Fi (UDP 28777 data, UDP 28778 discovery).
# Removes any "Block" rules Windows created for the app (e.g. from a dismissed firewall prompt)
# and allows it on PRIVATE networks only (your home Wi-Fi). Public networks stay blocked.
# Run as administrator:  powershell -ExecutionPolicy Bypass -File pc\allow-firewall.ps1
# Works next to the .exe (release zip) or from the source tree (pc\build\Release).
$exe = Join-Path $PSScriptRoot 'VirtualSteering.exe'
if (-not (Test-Path $exe)) { $exe = Join-Path $PSScriptRoot 'build\Release\VirtualSteering.exe' }
if (-not (Test-Path $exe)) { throw "VirtualSteering.exe not found next to this script" }
Get-NetFirewallApplicationFilter -Program $exe -ErrorAction SilentlyContinue |
    Get-NetFirewallRule | Where-Object Action -eq 'Block' | Remove-NetFirewallRule
Get-NetFirewallRule -DisplayName 'Virtual Steering (phone over Wi-Fi)' -ErrorAction SilentlyContinue | Remove-NetFirewallRule
New-NetFirewallRule -DisplayName 'Virtual Steering (phone over Wi-Fi)' -Direction Inbound -Action Allow `
    -Program $exe -Protocol UDP -LocalPort 28777,28778 -Profile Private | Out-Null
Get-NetFirewallApplicationFilter -Program $exe | Get-NetFirewallRule |
    Select-Object DisplayName, Direction, Action, Enabled, Profile | Format-Table -AutoSize

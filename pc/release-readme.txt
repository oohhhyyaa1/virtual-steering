Virtual Steering Studio 1.3.8 - PC app
====================================

1. Install the ViGEmBus driver (creates the virtual Xbox controller):
   https://github.com/nefarius/ViGEmBus/releases

2. Run VirtualSteering.exe. Closing the window keeps it running in the
   system tray; right-click the tray icon > Quit to exit.

3. Install VirtualSteering.apk on your Android phone and connect:
   - Wi-Fi: phone and PC on the same network, tap "Find my PC".
     If Windows Firewall blocks it, right-click allow-firewall.ps1 >
     Run with PowerShell (as administrator). It allows the app on
     private networks only.
   - Bluetooth: pair the phone with the PC once in Windows Bluetooth
     settings, then pick the PC in the app.
   - USB: turn on USB debugging on the phone, plug it in, accept "Allow USB
     debugging" on the phone, then tap USB in the app. The app sets up the
     link by itself with adb, which is included in the platform-tools folder
     (adb is Google's software, not ours: see the note inside that folder).
     Keep the platform-tools folder next to VirtualSteering.exe.

Game telemetry: open Studio > Game Integrations for each game's setup step
(Assetto Corsa: nothing; BeamNG: enable OutGauge 127.0.0.1:4444;
Forza: Data Out 127.0.0.1:5300; ETS2 / ATS: click "Install plugin",
which copies VirtualSteeringScs.dll into the game's bin\win_x64\plugins
folder. Keep VirtualSteeringScs.dll next to VirtualSteering.exe).

Source code and full guide: https://github.com/oohhhyyaa1/virtual-steering

Screenshots: the SHOT button on the phone saves a screenshot of this PC's
screen in Pictures\Virtual Steering on both the PC and the phone.

Shooter mode: pick Shooter on the phone. Move with the left stick, swipe the
right side to aim, FIRE and AIM sit bottom-right. The game must accept a
controller (Valorant and CS2 don't). Shooter game profiles switch the phone
to Shooter mode automatically when the game starts.

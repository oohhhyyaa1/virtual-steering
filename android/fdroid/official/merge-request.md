Title: New app: Virtual Steering

## Abstract for new app inclusion

### Please introduce the functions and usage of your app in summary, and also attach some screenshots.

Virtual Steering turns an Android phone into a steering wheel, flight yoke or shooter controller for PC games. A small companion program on the PC, free and in the same repository (Windows and Linux), shows the phone to games as a normal Xbox 360 controller. It works over USB, Wi-Fi or Bluetooth.

Screenshots: https://github.com/oohhhyyaa1/virtual-steering/tree/main/android/fastlane/metadata/android/en-US/images/phoneScreenshots

### Please elaborate why you wrote this app. Please highlight the unique functions it provides over other similar apps in F-Droid.

To play racing, flight and shooter games without buying a wheel or yoke. It has a separate control screen for each kind of game instead of one generic gamepad: tilt or touch steering with pressure pedals, bank and pitch by tilting with throttle and rudder, and swipe aiming with a weapon wheel. There are editable presets for individual games, rumble from the game, and a live dashboard from game telemetry.

## Checklist

**6 months in public: not met yet, and I am not claiming an exception.** The repository has been public since 16 December 2026. I would be glad if you would consider it anyway; otherwise please tell me when to come back.

- I am the author of the app. License: MIT.
- Fastlane metadata (en-US) is in `android/fastlane`.
- It builds with plain `gradle assembleRelease` in `android/`. The only dependency is the Kotlin standard library. No trackers, no Google services.
- The app can ask GitHub once a day for a newer version number. It never downloads anything, and the check is off when F-Droid installed the app.
- 1.3.4 uses a commit after the tag, because the Gradle build was added after that release. Later versions will use their tags.
- Reproducible builds are not enabled: the APK on GitHub is made by a separate script without Gradle, so it does not match. I can switch the releases to the Gradle build if you want to use my signature.

/label ~"New App"

#pragma once
// The few things the Studio and profiles need from the operating system, for Windows and Linux.
#include <ctime>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace vs::platform {

std::filesystem::path exeDir();
// %APPDATA%\VirtualSteering on Windows, $XDG_CONFIG_HOME (or ~/.config)/VirtualSteering on Linux.
std::filesystem::path configDir();
std::string utf8(const std::filesystem::path& p);
std::tm localTime(std::time_t t);

void openUrl(const std::string& url);
void openPath(const std::filesystem::path& p);   // file or folder in the desktop's default app
void openBluetoothSettings();

// Lets the phone reach this PC over Wi-Fi (asks for admin rights).
void allowFirewall();
const char* firewallButtonLabel();

std::vector<std::filesystem::path> steamLibraries();

// Start the app when the user logs in.
bool autostart();
void setAutostart(bool on);
const char* autostartLabel();

// Lower-case file names of running programs (on Linux this includes Windows games running through Proton / Wine).
std::set<std::string> runningExes();

#ifdef _WIN32
constexpr bool kWindows = true;
#else
constexpr bool kWindows = false;
#endif

} // namespace vs::platform

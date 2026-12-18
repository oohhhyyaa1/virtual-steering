#include "Platform.h"

#include <cstdlib>
#include <fstream>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#else
#include <dirent.h>
#include <unistd.h>
#endif

namespace vs::platform {

namespace fs = std::filesystem;

namespace {
fs::path fromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string lower(std::string s) { for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }

// Adds the "path" entries of steamapps/libraryfolders.vdf to libs.
void readLibraryFolders(const fs::path& steam, std::vector<fs::path>& libs) {
    std::ifstream in(steam / "steamapps" / "libraryfolders.vdf");
    std::string line;
    while (std::getline(in, line)) {
        auto k = line.find("\"path\"");
        if (k == std::string::npos) continue;
        auto a = line.find('"', k + 6), b = line.rfind('"');
        if (a == std::string::npos || b <= a) continue;
        std::string v = line.substr(a + 1, b - a - 1), out;
        for (size_t i = 0; i < v.size(); ++i) { if (v[i] == '\\' && i + 1 < v.size() && v[i + 1] == '\\') ++i; out += v[i]; }
        fs::path p = fromUtf8(out);
        bool seen = false;
        for (auto& l : libs) if (l == p) seen = true;
        if (!seen) libs.push_back(p);
    }
}
} // namespace

std::string utf8(const fs::path& p) {
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

#ifdef _WIN32

fs::path exeDir() { wchar_t b[MAX_PATH]; GetModuleFileNameW(nullptr, b, MAX_PATH); return fs::path(b).parent_path(); }

fs::path configDir() {
    PWSTR appData = nullptr;
    fs::path base = SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData)) ? fs::path(appData) : fs::temp_directory_path();
    CoTaskMemFree(appData);
    return base / L"VirtualSteering";
}

std::tm localTime(std::time_t t) { std::tm tm{}; localtime_s(&tm, &t); return tm; }

void openUrl(const std::string& url) { ShellExecuteW(nullptr, L"open", fromUtf8(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
void openPath(const fs::path& p) { ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
void openBluetoothSettings() { ShellExecuteW(nullptr, L"open", L"ms-settings:bluetooth", nullptr, nullptr, SW_SHOWNORMAL); }

void allowFirewall() {
    fs::path script = exeDir() / L"allow-firewall.ps1";
    if (!fs::exists(script)) script = exeDir() / L".." / L".." / L"allow-firewall.ps1";
    std::wstring args = L"-NoProfile -ExecutionPolicy Bypass -File \"" + script.wstring() + L"\"";
    ShellExecuteW(nullptr, L"runas", L"powershell.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}
const char* firewallButtonLabel() { return "Allow through Windows Firewall (Wi-Fi)"; }

std::vector<fs::path> steamLibraries() {
    std::vector<fs::path> libs;
    wchar_t buf[MAX_PATH]; DWORD sz = sizeof buf;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, buf, &sz) != ERROR_SUCCESS) return libs;
    libs.push_back(buf);
    readLibraryFolders(buf, libs);
    return libs;
}

namespace { const wchar_t* kRun = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"; }
bool autostart() {
    HKEY k; bool on = false;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRun, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        on = RegQueryValueExW(k, L"VirtualSteering", nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
        RegCloseKey(k);
    }
    return on;
}
void setAutostart(bool on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRun, 0, KEY_WRITE, &k) != ERROR_SUCCESS) return;
    if (on) {
        wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring v = L"\"" + std::wstring(exe) + L"\" --tray";
        RegSetValueExW(k, L"VirtualSteering", 0, REG_SZ, reinterpret_cast<const BYTE*>(v.c_str()), static_cast<DWORD>((v.size() + 1) * 2));
    } else RegDeleteValueW(k, L"VirtualSteering");
    RegCloseKey(k);
}
const char* autostartLabel() { return "Start with Windows (in the tray)"; }

std::set<std::string> runningExes() {
    std::set<std::string> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W pe{sizeof pe};
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) out.insert(lower(utf8(fs::path(pe.szExeFile))));
    CloseHandle(snap);
    return out;
}

#else   // ---------------------------------------------------------------- Linux

fs::path exeDir() { std::error_code ec; return fs::read_symlink("/proc/self/exe", ec).parent_path(); }

namespace { fs::path home() { const char* h = std::getenv("HOME"); return h ? fs::path(h) : fs::temp_directory_path(); } }

fs::path configDir() {
    const char* x = std::getenv("XDG_CONFIG_HOME");
    return (x && *x ? fs::path(x) : home() / ".config") / "VirtualSteering";
}

std::tm localTime(std::time_t t) { std::tm tm{}; localtime_r(&t, &tm); return tm; }

namespace {
// Runs a desktop helper without a shell (no quoting problems) and without waiting for it.
void spawn(std::vector<std::string> args) {
    if (fork() != 0) return;
    if (fork() != 0) _exit(0);   // double fork: the helper is not our child, no zombie
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    execvp(argv[0], argv.data());
    _exit(127);
}
bool have(const char* tool) { return std::system((std::string("command -v ") + tool + " >/dev/null 2>&1").c_str()) == 0; }
}

void openUrl(const std::string& url) { spawn({"xdg-open", url}); }
void openPath(const fs::path& p) { spawn({"xdg-open", p.string()}); }
void openBluetoothSettings() {
    if (have("blueman-manager")) spawn({"blueman-manager"});
    else if (have("gnome-control-center")) spawn({"gnome-control-center", "bluetooth"});
    else if (have("systemsettings")) spawn({"systemsettings", "kcm_bluetooth"});
    else spawn({"xdg-open", "bluetooth://"});
}

void allowFirewall() {
    // ufw is Ubuntu's firewall; pkexec shows the desktop's password prompt.
    if (have("ufw")) spawn({"pkexec", "ufw", "allow", "28777:28778/udp"});
    else if (have("firewall-cmd")) spawn({"pkexec", "firewall-cmd", "--permanent", "--add-port=28777-28778/udp"});
}
const char* firewallButtonLabel() { return "Allow through the firewall (Wi-Fi)"; }

std::vector<fs::path> steamLibraries() {
    std::vector<fs::path> libs;
    for (auto p : {home() / ".steam/steam", home() / ".local/share/Steam", home() / ".var/app/com.valvesoftware.Steam/.local/share/Steam"}) {
        std::error_code ec;
        if (!fs::exists(p / "steamapps", ec)) continue;
        fs::path real = fs::canonical(p, ec);
        bool seen = false;
        for (auto& l : libs) if (l == real) seen = true;
        if (seen) continue;
        libs.push_back(real);
        readLibraryFolders(real, libs);
    }
    return libs;
}

namespace { fs::path desktopFile() {
    const char* x = std::getenv("XDG_CONFIG_HOME");
    return (x && *x ? fs::path(x) : home() / ".config") / "autostart" / "virtual-steering.desktop";
} }
bool autostart() { std::error_code ec; return fs::exists(desktopFile(), ec); }
void setAutostart(bool on) {
    std::error_code ec;
    if (!on) { fs::remove(desktopFile(), ec); return; }
    fs::create_directories(desktopFile().parent_path(), ec);
    std::ofstream f(desktopFile());
    f << "[Desktop Entry]\nType=Application\nName=Virtual Steering\nExec=\"" << (exeDir() / "virtual-steering-studio").string()
      << "\" --minimized\nX-GNOME-Autostart-enabled=true\n";
}
const char* autostartLabel() { return "Start when I log in"; }

std::set<std::string> runningExes() {
    std::set<std::string> out;
    DIR* d = opendir("/proc");
    if (!d) return out;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        std::ifstream f(std::string("/proc/") + e->d_name + "/cmdline", std::ios::binary);
        std::string arg0;
        std::getline(f, arg0, '\0');
        if (arg0.empty()) continue;
        // Proton / Wine games show up as "C:\...\Game.exe" or "Z:\...\Game.exe": keep the last path part either way.
        auto cut = arg0.find_last_of("/\\");
        out.insert(lower(cut == std::string::npos ? arg0 : arg0.substr(cut + 1)));
    }
    closedir(d);
    return out;
}

#endif

} // namespace vs::platform

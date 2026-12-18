// Linux: keeps `adb reverse tcp:28777 tcp:28777` set up for every USB phone, like net/Adb.cpp does on Windows.
#include "net/Servers.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <thread>

namespace vs {

namespace {

std::string findAdb() {
    namespace fs = std::filesystem;
    // Next to the app first (platform-tools folder), then the Android SDK, then PATH.
    std::error_code ec;
    fs::path self = fs::read_symlink("/proc/self/exe", ec).parent_path();
    for (auto rel : {"platform-tools/adb", "tools/platform-tools/adb"})
        if (!self.empty() && fs::exists(self / rel)) return (self / rel).string();
    if (const char* home = std::getenv("HOME")) {
        fs::path p = fs::path(home) / "Android/Sdk/platform-tools/adb";
        if (fs::exists(p)) return p.string();
    }
    if (std::system("command -v adb >/dev/null 2>&1") == 0) return "adb";
    return "";
}

std::string runCapture(const std::string& cmd) {
    std::string out;
    FILE* f = popen((cmd + " 2>/dev/null").c_str(), "r");
    if (!f) return out;
    std::array<char, 512> buf;
    while (fgets(buf.data(), static_cast<int>(buf.size()), f)) out += buf.data();
    pclose(f);
    return out;
}

} // namespace

void AdbBridge::run() {
    const std::string adb = findAdb();
    if (adb.empty()) {
        setStatus("adb not found: install android-tools / adb for USB mode", false);
        return;
    }
    const std::string q = "'" + adb + "'";
    const std::string port = "tcp:" + std::to_string(kDataPort);
    while (running()) {
        std::istringstream lines(runCapture(q + " devices"));
        std::string line, ready, waiting;
        while (std::getline(lines, line)) {
            auto tab = line.find('\t');
            if (tab == std::string::npos) continue;
            std::string serial = line.substr(0, tab), state = line.substr(tab + 1);
            if (state == "unauthorized") { waiting = "Accept 'Allow USB debugging' on the phone"; continue; }
            if (state != "device") continue;
            if (serial.find_first_of("'\"$`\\ ") != std::string::npos) continue;   // never pass odd text to the shell
            std::string dev = q + " -s " + serial;
            if (runCapture(dev + " reverse --list").find(port) == std::string::npos)
                runCapture(dev + " reverse " + port + " " + port);
            ready = runCapture(dev + " shell getprop ro.product.model");
            while (!ready.empty() && (ready.back() == '\n' || ready.back() == '\r')) ready.pop_back();
            if (ready.empty()) ready = serial;
        }
        if (!ready.empty()) setStatus("USB link ready: " + ready, true);
        else if (!waiting.empty()) setStatus(waiting, false);
        else setStatus("No phone on USB (enable USB debugging)", false);
        for (int i = 0; i < 15 && running(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
}

} // namespace vs

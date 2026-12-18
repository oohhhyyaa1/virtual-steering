#include "Update.h"
#include "Platform.h"

#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

#include <chrono>
#include <cstdio>
#include <fstream>

namespace vs {

namespace {

std::filesystem::path offFile() { return platform::configDir() / "no-update-check"; }

bool parseVersion(std::string s, int (&out)[3]) {
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
    out[0] = out[1] = out[2] = 0;
    return std::sscanf(s.c_str(), "%6d.%6d.%6d", &out[0], &out[1], &out[2]) >= 2;
}

/** The newest release as JSON, or "" when offline. */
std::string fetchLatest() {
    std::string body;
#ifdef _WIN32
    HINTERNET s = WinHttpOpen(L"VirtualSteering", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return body;
    WinHttpSetTimeouts(s, 5000, 5000, 5000, 8000);
    HINTERNET c = WinHttpConnect(s, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", L"/repos/oohhhyyaa1/virtual-steering/releases/latest", nullptr,
                                         WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    if (r && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        DWORD code = 0, size = sizeof code;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX);
        char buf[4096]; DWORD n = 0;
        while (code == 200 && body.size() < 1'000'000 && WinHttpReadData(r, buf, sizeof buf, &n) && n) body.append(buf, n);
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
#else
    // curl is on practically every distribution, so no extra library to install. Fixed command, nothing from outside in it.
    if (FILE* p = popen("curl -fsS --proto =https -m 10 -A VirtualSteering "
                        "https://api.github.com/repos/oohhhyyaa1/virtual-steering/releases/latest 2>/dev/null", "r")) {
        char buf[4096]; size_t n;
        while (body.size() < 1'000'000 && (n = fread(buf, 1, sizeof buf, p)) > 0) body.append(buf, n);
        pclose(p);
    }
#endif
    return body;
}

} // namespace

bool newerVersion(const std::string& candidate, const std::string& current) {
    int a[3], b[3];
    if (!parseVersion(candidate, a) || !parseVersion(current, b)) return false;
    for (int i = 0; i < 3; ++i) if (a[i] != b[i]) return a[i] > b[i];
    return false;
}

bool UpdateCheck::enabled() { std::error_code ec; return !std::filesystem::exists(offFile(), ec); }

void UpdateCheck::setEnabled(bool on) {
    std::error_code ec;
    if (on) { std::filesystem::remove(offFile(), ec); now_ = true; }
    else {
        std::ofstream(offFile()) << "1";
        std::lock_guard lock(mu_);
        latest_.clear(); status_.clear();
    }
}

std::string UpdateCheck::available() {
    std::lock_guard lock(mu_);
    return newerVersion(latest_, current_) ? latest_ : std::string();
}

std::string UpdateCheck::status() { std::lock_guard lock(mu_); return status_; }

void UpdateCheck::start(const std::string& currentVersion) {
    current_ = currentVersion;
    running_ = true;
    thread_ = std::thread([this] { run(); });
}

void UpdateCheck::stop() {
    running_ = false;
    if (thread_.joinable()) thread_.join();
}

void UpdateCheck::run() {
    using Clock = std::chrono::steady_clock;
    auto next = Clock::now() + std::chrono::seconds(3);   // let the app start first
    while (running_) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        if (!now_.exchange(false) && Clock::now() < next) continue;
        next = Clock::now() + std::chrono::hours(24);
        if (!enabled()) continue;
        std::string tag;
        try {
            auto j = nlohmann::json::parse(fetchLatest());
            tag = j.value("tag_name", std::string());
        } catch (...) {}
        int v[3];
        const bool ok = parseVersion(tag, v);
        if (!ok) next = Clock::now() + std::chrono::hours(1);   // offline: try again later
        std::lock_guard lock(mu_);
        if (!ok) { status_ = "Could not check for updates"; continue; }
        latest_ = std::to_string(v[0]) + "." + std::to_string(v[1]) + "." + std::to_string(v[2]);
        status_ = newerVersion(latest_, current_) ? "Version " + latest_ + " is out" : "You have the newest version";
    }
}

} // namespace vs

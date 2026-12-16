#include "profiles/Profiles.h"

#include <windows.h>
#include <tlhelp32.h>
#include <shlobj.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>

namespace fs = std::filesystem;
using nlohmann::json;

namespace vs {

namespace {

struct BuiltIn { const char* id; const char* name; std::vector<std::string> exes; int mode; };
const std::vector<BuiltIn>& builtIns() {
    static const std::vector<BuiltIn> b = {
        {"general", "General", {}, 255},
        {"assetto-corsa", "Assetto Corsa", {"acs.exe"}, 0},
        {"beamng", "BeamNG.drive", {"beamng.drive.x64.exe"}, 0},
        {"ets2", "Euro Truck Simulator 2", {"eurotrucks2.exe"}, 0},
        {"ats", "American Truck Simulator", {"amtrucks.exe"}, 0},
        {"forza-horizon", "Forza Horizon", {"forzahorizon5.exe", "forzahorizon4.exe"}, 0},
        {"msfs", "Microsoft Flight Simulator", {"flightsimulator.exe", "flightsimulator2024.exe"}, 1},
        {"slow-roads", "Slow Roads", {"slowroads.exe"}, 0},
    };
    return b;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
    return s;
}

std::string narrow(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

} // namespace

Profile ProfileManager::fromJson(const json& j, const Profile& fb) {
    Profile p = fb;
    p.raw = j;
    p.id = j.value("id", fb.id);
    p.name = j.value("name", fb.name);
    if (auto d = j.find("detect"); d != j.end() && d->is_object()) {
        p.detect = d->value("enabled", fb.detect);
        if (auto e = d->find("exe"); e != d->end() && e->is_array()) {
            p.exes.clear();
            for (auto& x : *e) if (x.is_string()) p.exes.push_back(lower(x.get<std::string>()));
        }
    }
    std::string mode = j.value("mode", std::string());
    p.mode = mode == "car" ? 0 : mode == "plane" ? 1 : mode == "keep" ? 255 : fb.mode;
    if (auto o = j.find("output"); o != j.end() && o->is_object()) {
        std::string m = o->value("mode", std::string());
        p.outputMode = m == "keyboard" ? 1 : m == "both" ? 2 : m == "controller" ? 0 : fb.outputMode;
        p.invertPitch = o->value("invertPitch", fb.invertPitch);
        p.rudderOnRightStick = o->value("rudderOnRightStick", fb.rudderOnRightStick);
    }
    return p;
}

void ProfileManager::write(const Profile& p) {
    json j = p.raw.is_object() ? p.raw : json::object();
    j["schemaVersion"] = 1;
    j["id"] = p.id;
    j["name"] = p.name;
    j["detect"]["exe"] = p.exes;
    j["detect"]["enabled"] = p.detect;
    j["mode"] = p.mode == 0 ? "car" : p.mode == 1 ? "plane" : "keep";
    j["output"]["mode"] = p.outputMode == 1 ? "keyboard" : p.outputMode == 2 ? "both" : "controller";
    j["output"]["invertPitch"] = p.invertPitch;
    j["output"]["rudderOnRightStick"] = p.rudderOnRightStick;
    // write to a temp file then swap, so a crash never leaves a half-written profile
    fs::path path = fs::path(dir_) / (p.id + ".json");
    fs::path tmp = path;
    tmp += L".tmp";
    { std::ofstream f(tmp, std::ios::binary | std::ios::trunc); f << j.dump(2); }
    MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

void ProfileManager::load(const std::wstring& legacyIni) {
    std::lock_guard lock(mu_);
    PWSTR appData = nullptr;
    fs::path base = SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData)) ? fs::path(appData) : fs::temp_directory_path();
    CoTaskMemFree(appData);
    fs::path dir = base / L"VirtualSteering" / L"profiles";
    std::error_code ec;
    fs::create_directories(dir, ec);
    dir_ = dir.wstring();

    profiles_.clear();
    problems_.clear();
    Profile general;
    for (auto& b : builtIns()) {
        Profile def;
        def.id = b.id; def.name = b.name; def.exes = b.exes; def.mode = b.mode;
        if (def.id != "general") {   // game profiles start from General's PC settings
            def.outputMode = general.outputMode;
            def.invertPitch = general.invertPitch;
            def.rudderOnRightStick = general.rudderOnRightStick;
        }
        fs::path f = dir / (def.id + ".json");
        Profile p = def;
        if (fs::exists(f)) {
            try {
                std::ifstream in(f, std::ios::binary);
                p = fromJson(json::parse(in), def);
                p.id = def.id;
            } catch (...) {
                fs::path bad = f; bad += L".bad";
                fs::rename(f, bad, ec);
                problems_.push_back(def.id + ".json could not be read; renamed to .bad and recreated");
                write(def);
            }
        } else {
            if (def.id == "general") {   // first run: carry the 1.x settings over
                def.invertPitch = GetPrivateProfileIntW(L"mapping", L"invertPitch", 0, legacyIni.c_str()) != 0;
                def.rudderOnRightStick = GetPrivateProfileIntW(L"mapping", L"rudderOnRightStick", 1, legacyIni.c_str()) != 0;
                def.outputMode = GetPrivateProfileIntW(L"output", L"mode", 0, legacyIni.c_str());
                p = def;
            }
            write(p);
        }
        if (p.id == "general") general = p;
        profiles_.push_back(p);
    }
    // User-made profiles (any other *.json)
    for (auto& e : fs::directory_iterator(dir, ec)) {
        if (e.path().extension() != L".json") continue;
        std::string id = narrow(e.path().stem().c_str());
        if (std::any_of(profiles_.begin(), profiles_.end(), [&](auto& p) { return p.id == id; })) continue;
        try {
            std::ifstream in(e.path(), std::ios::binary);
            Profile def = general;
            def.id = id; def.name = id; def.exes.clear(); def.raw = nullptr;
            Profile p = fromJson(json::parse(in), def);
            p.id = id;
            profiles_.push_back(p);
        } catch (...) {
            problems_.push_back(id + ".json could not be read");
        }
    }
}

std::vector<Profile> ProfileManager::list() { std::lock_guard lock(mu_); return profiles_; }

Profile ProfileManager::get(const std::string& id) {
    std::lock_guard lock(mu_);
    for (auto& p : profiles_) if (p.id == id) return p;
    return profiles_.empty() ? Profile{"general", "General"} : profiles_.front();
}

void ProfileManager::save(const Profile& p) {
    std::lock_guard lock(mu_);
    for (auto& q : profiles_) if (q.id == p.id) q = p;
    write(p);
}

std::vector<std::string> ProfileManager::problems() { std::lock_guard lock(mu_); return problems_; }

// ---------- GameDetector ----------
void GameDetector::start(ProfileManager& pm, Activate cb) {
    pm_ = &pm;
    cb_ = std::move(cb);
    running_ = true;
    thread_ = std::thread([this] { run(); });
}

void GameDetector::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
}

void GameDetector::pin(const std::string& id) {
    std::lock_guard lock(mu_);
    pinned_ = id;
    pinChanged_ = true;
}

std::string GameDetector::pinned() { std::lock_guard lock(mu_); return pinned_; }
std::string GameDetector::detectedExe() { std::lock_guard lock(mu_); return exe_; }

void GameDetector::run() {
    using Clock = std::chrono::steady_clock;
    Clock::time_point lostAt{};
    auto nextPoll = Clock::now();
    while (running_) {
        bool pinChanged;
        std::string pinned;
        { std::lock_guard lock(mu_); pinChanged = pinChanged_; pinChanged_ = false; pinned = pinned_; }
        if (!pinChanged && Clock::now() < nextPoll) { Sleep(100); continue; }
        nextPoll = Clock::now() + std::chrono::seconds(2);

        // Which exe names are running?
        std::set<std::string> running;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W pe{sizeof pe};
            for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) running.insert(lower(narrow(pe.szExeFile)));
            CloseHandle(snap);
        }

        std::string match, matchExe;
        bool currentStillRunning = false;
        for (auto& p : pm_->list()) {
            if (!p.detect) continue;
            for (auto& e : p.exes) {
                if (!running.count(e)) continue;
                if (p.id == current_) currentStillRunning = true;
                if (match.empty()) { match = p.id; matchExe = e; }
            }
        }
        if (currentStillRunning) match = current_;
        { std::lock_guard lock(mu_); exe_ = matchExe; }

        std::string target;
        int reason;
        if (!pinned.empty()) { target = pinned; reason = 1; }
        else if (!match.empty()) { target = match; reason = 0; lostAt = {}; }
        else {
            // No game: go back to General after a 5 s grace period, so a game restart doesn't flap.
            target = "general"; reason = 2;
            if (current_ != "general" && !pinChanged) {
                if (lostAt == Clock::time_point{}) lostAt = Clock::now();
                if (Clock::now() - lostAt < std::chrono::seconds(5)) { nextPoll = Clock::now() + std::chrono::seconds(1); continue; }
            }
            if (pinChanged) reason = 1;
        }
        if (target != current_ || pinChanged) {
            current_ = target;
            lostAt = {};
            cb_(target, reason);
        }
    }
}

} // namespace vs

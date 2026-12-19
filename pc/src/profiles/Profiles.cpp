#include "profiles/Profiles.h"

#include "Platform.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>

namespace fs = std::filesystem;
using nlohmann::json;

namespace vs {

namespace {

struct BuiltIn { const char* id; const char* name; std::vector<std::string> exes; int mode; uint8_t gameId; const char* adapter; };
const std::vector<BuiltIn>& builtIns() {
    static const std::vector<BuiltIn> b = {
        {"general", "General", {}, 255, 0, "none"},
        {"assetto-corsa", "Assetto Corsa", {"acs.exe"}, 0, 1, "ac_shm"},
        {"acc", "Assetto Corsa Competizione", {"ac2-win64-shipping.exe"}, 0, 8, "acc_shm"},
        {"iracing", "iRacing", {"iracingsim64dx11.exe", "iracingsim64.exe"}, 0, 9, "iracing"},
        {"beamng", "BeamNG.drive", {"beamng.drive.x64.exe"}, 0, 2, "outgauge"},
        {"ets2", "Euro Truck Simulator 2", {"eurotrucks2.exe"}, 0, 3, "scs"},
        {"ats", "American Truck Simulator", {"amtrucks.exe"}, 0, 4, "scs"},
        {"forza-horizon", "Forza Horizon", {"forzahorizon5.exe", "forzahorizon4.exe"}, 0, 5, "forza"},
        {"msfs", "Microsoft Flight Simulator", {"flightsimulator.exe", "flightsimulator2024.exe"}, 1, 6, "simconnect"},
        {"slow-roads", "Slow Roads", {"slowroads.exe"}, 0, 7, "none"},
        // Shooters: switch the phone to Shooter mode while the game runs (older phones ignore mode 2).
        {"call-of-duty", "Call of Duty", {"cod.exe", "cod24-cod.exe", "modernwarfare.exe", "blackops6.exe"}, 2, 0, "none"},
        {"fortnite", "Fortnite", {"fortniteclient-win64-shipping.exe"}, 2, 0, "none"},
        {"apex-legends", "Apex Legends", {"r5apex.exe", "r5apex_dx12.exe"}, 2, 0, "none"},
        {"halo-infinite", "Halo Infinite", {"haloinfinite.exe"}, 2, 0, "none"},
        {"battlefield", "Battlefield", {"bf6.exe", "bf2042.exe"}, 2, 0, "none"},
        {"overwatch", "Overwatch 2", {"overwatch.exe"}, 2, 0, "none"},
        {"pubg", "PUBG: Battlegrounds", {"tslgame.exe"}, 2, 0, "none"},
        {"destiny-2", "Destiny 2", {"destiny2.exe"}, 2, 0, "none"},
    };
    return b;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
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
    p.mode = mode == "car" ? 0 : mode == "plane" ? 1 : mode == "shooter" ? 2 : mode == "keep" ? 255 : fb.mode;
    if (auto o = j.find("output"); o != j.end() && o->is_object()) {
        std::string m = o->value("mode", std::string());
        p.outputMode = m == "keyboard" ? 1 : m == "both" ? 2 : m == "controller" ? 0 : fb.outputMode;
        p.invertPitch = o->value("invertPitch", fb.invertPitch);
        p.rudderOnRightStick = o->value("rudderOnRightStick", fb.rudderOnRightStick);
        if (auto m = o->find("mouse"); m != o->end() && m->is_object()) {
            MouseSettings ms = fb.mouse;   // a missing key keeps the fallback's value; a wrong type is ignored, never fatal
            auto num = [&](const char* k, float& dst) { if (auto x = m->find(k); x != m->end() && x->is_number()) dst = x->get<float>(); };
            if (auto x = m->find("enabled"); x != m->end() && x->is_boolean()) ms.enabled = x->get<bool>();
            if (auto x = m->find("invertY"); x != m->end() && x->is_boolean()) ms.invertY = x->get<bool>();
            num("speedX", ms.speedX); num("speedY", ms.speedY); num("deadzone", ms.deadzone); num("curve", ms.curve);
            num("accel", ms.accel); num("smoothingMs", ms.smoothingMs); num("maxRate", ms.maxRate);
            static const char* const keys[3] = {"middle", "x1", "x2"};
            if (auto e = m->find("extra"); e != m->end() && e->is_object())
                for (int i = 0; i < 3; ++i)
                    if (auto x = e->find(keys[i]); x != e->end() && x->is_string()) ms.extra[i] = xboxButtonBit(x->get<std::string>());
            p.mouse = MouseSettings::clamped(ms);
        }
    }
    if (auto a = j.find("adapter"); a != j.end() && a->is_object()) {
        p.adapterType = a->value("type", fb.adapterType);
        p.adapterPort = a->value("port", fb.adapterPort);
        p.adapterEnabled = a->value("enabled", fb.adapterEnabled);
    }
    if (auto f = j.find("feedback"); f != j.end() && f->is_object()) {
        p.ffb.master = f->value("masterStrength", fb.ffb.master);
        if (auto n = f->find("native"); n != f->end() && n->is_object()) {
            p.ffb.nativeOn = n->value("enabled", fb.ffb.nativeOn);
            p.ffb.native = n->value("strength", fb.ffb.native);
        }
        if (auto e = f->find("effects"); e != f->end() && e->is_object())
            for (int i = 0; i < FxCount; ++i)
                if (auto x = e->find(effectKey(i)); x != e->end() && x->is_object()) {
                    p.ffb.fx[i].enabled = x->value("enabled", fb.ffb.fx[i].enabled);
                    p.ffb.fx[i].strength = x->value("strength", fb.ffb.fx[i].strength);
                    p.ffb.fx[i].threshold = x->value("threshold", fb.ffb.fx[i].threshold);
                }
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
    j["mode"] = p.mode == 0 ? "car" : p.mode == 1 ? "plane" : p.mode == 2 ? "shooter" : "keep";
    j["output"]["mode"] = p.outputMode == 1 ? "keyboard" : p.outputMode == 2 ? "both" : "controller";
    j["output"]["invertPitch"] = p.invertPitch;
    j["output"]["rudderOnRightStick"] = p.rudderOnRightStick;
    {
        json& m = j["output"]["mouse"];   // unknown keys other tools added stay (j started as the whole file)
        m["enabled"] = p.mouse.enabled; m["speedX"] = p.mouse.speedX; m["speedY"] = p.mouse.speedY; m["invertY"] = p.mouse.invertY;
        m["deadzone"] = p.mouse.deadzone; m["curve"] = p.mouse.curve; m["accel"] = p.mouse.accel;
        m["smoothingMs"] = p.mouse.smoothingMs; m["maxRate"] = p.mouse.maxRate;
        m["extra"] = {{"middle", xboxButtonName(p.mouse.extra[0])}, {"x1", xboxButtonName(p.mouse.extra[1])}, {"x2", xboxButtonName(p.mouse.extra[2])}};
    }
    j["adapter"]["type"] = p.adapterType;
    j["adapter"]["port"] = p.adapterPort;
    j["adapter"]["enabled"] = p.adapterEnabled;
    j["feedback"]["masterStrength"] = p.ffb.master;
    j["feedback"]["native"] = {{"enabled", p.ffb.nativeOn}, {"strength", p.ffb.native}};
    for (int i = 0; i < FxCount; ++i)
        j["feedback"]["effects"][effectKey(i)] = {{"enabled", p.ffb.fx[i].enabled}, {"strength", p.ffb.fx[i].strength},
                                                 {"threshold", p.ffb.fx[i].threshold}};
    // write to a temp file then swap, so a crash never leaves a half-written profile
    fs::path path = fs::path(dir_) / (p.id + ".json");
    fs::path tmp = path;
    tmp += ".tmp";
    { std::ofstream f(tmp, std::ios::binary | std::ios::trunc); f << j.dump(2); }
    std::error_code ec;
    fs::rename(tmp, path, ec);   // replaces the old file in one step
}

void ProfileManager::load(const std::wstring& legacyIni) {
    std::lock_guard lock(mu_);
    fs::path dir = platform::configDir() / "profiles";
    std::error_code ec;
    fs::create_directories(dir, ec);
    dir_ = dir.wstring();

    profiles_.clear();
    problems_.clear();
    Profile general;
    for (auto& b : builtIns()) {
        Profile def;
        def.id = b.id; def.name = b.name; def.exes = b.exes; def.mode = b.mode; def.gameId = b.gameId; def.adapterType = b.adapter;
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
                p.gameId = def.gameId;
                // 2.0 had no ETS2/ATS telemetry; switch saved profiles over to the new SCS plugin adapter.
                if (def.adapterType == "scs" && p.adapterType == "none") p.adapterType = "scs";
            } catch (...) {
                fs::path bad = f; bad += ".bad";
                fs::rename(f, bad, ec);
                problems_.push_back(def.id + ".json could not be read; renamed to .bad and recreated");
                write(def);
            }
        } else {
            if (def.id == "general") {   // first run: carry the 1.x settings over
#ifdef _WIN32
                def.invertPitch = GetPrivateProfileIntW(L"mapping", L"invertPitch", 0, legacyIni.c_str()) != 0;
                def.rudderOnRightStick = GetPrivateProfileIntW(L"mapping", L"rudderOnRightStick", 1, legacyIni.c_str()) != 0;
                def.outputMode = GetPrivateProfileIntW(L"output", L"mode", 0, legacyIni.c_str());
#endif
                p = def;
            }
            write(p);
        }
        if (p.id == "general") general = p;
        profiles_.push_back(p);
    }
    // User-made profiles (any other *.json)
    for (auto& e : fs::directory_iterator(dir, ec)) {
        if (e.path().extension() != ".json") continue;
        std::string id = platform::utf8(e.path().stem());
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

bool ProfileManager::isBuiltIn(const std::string& id) {
    for (auto& b : builtIns()) if (id == b.id) return true;
    return false;
}

Profile ProfileManager::duplicate(const std::string& id, const std::string& newName) {
    Profile p = get(id);
    std::lock_guard lock(mu_);
    std::string base = "custom-";
    for (char ch : lower(newName)) base += (isalnum(static_cast<unsigned char>(ch)) ? ch : '-');
    std::string nid = base;
    for (int n = 2; std::any_of(profiles_.begin(), profiles_.end(), [&](auto& q) { return q.id == nid; }); ++n)
        nid = base + "-" + std::to_string(n);
    p.id = nid;
    p.name = newName;
    p.raw = nullptr;
    profiles_.push_back(p);
    write(p);
    return p;
}

bool ProfileManager::remove(const std::string& id) {
    if (isBuiltIn(id)) return false;
    std::lock_guard lock(mu_);
    auto it = std::find_if(profiles_.begin(), profiles_.end(), [&](auto& q) { return q.id == id; });
    if (it == profiles_.end()) return false;
    profiles_.erase(it);
    std::error_code ec;
    fs::path f = fs::path(dir_) / (id + ".json");
    fs::path bak = f; bak += ".deleted";
    fs::rename(f, bak, ec);   // keep a copy instead of destroying it
    return true;
}

void ProfileManager::restoreDefaults(const std::string& id) {
    Profile cur = get(id);
    Profile def;
    def.id = cur.id; def.name = cur.name; def.exes = cur.exes; def.mode = cur.mode;
    def.gameId = cur.gameId; def.detect = cur.detect;
    for (auto& b : builtIns()) if (id == b.id) { def.name = b.name; def.exes = b.exes; def.mode = b.mode; def.adapterType = b.adapter; }
    save(def);
}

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
        if (!pinChanged && Clock::now() < nextPoll) { std::this_thread::sleep_for(std::chrono::milliseconds(100)); continue; }
        nextPoll = Clock::now() + std::chrono::seconds(2);

        // Which exe names are running?
        std::set<std::string> running = platform::runningExes();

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

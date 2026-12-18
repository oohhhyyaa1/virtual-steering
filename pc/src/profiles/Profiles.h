#pragma once
// Game profiles (JSON files in %APPDATA%\VirtualSteering\profiles) and the game detector. See SPEC-v2.md §4-5.
#include "MouseOut.h"
#include "feedback/ForceFeedback.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vs {

struct Profile {
    std::string id, name;
    std::vector<std::string> exes;   // lower-case exe names that activate it
    bool detect = true;
    int mode = 255;                  // 0 car, 1 plane, 255 keep the phone's mode
    int outputMode = 0;              // 0 controller, 1 keyboard, 2 both
    bool invertPitch = false;
    bool rudderOnRightStick = true;
    MouseSettings mouse;             // virtual mouse for shooter mode (off unless the profile enables it)
    uint8_t gameId = 0;
    std::string adapterType = "none";   // ac_shm, outgauge, forza, none
    int adapterPort = 0;                 // 0 = adapter default
    bool adapterEnabled = true;
    FfbConfig ffb;
    nlohmann::json raw;              // the whole file, so unknown keys survive a save
};

class ProfileManager {
public:
    // Creates the folder and built-in profiles if missing; migrates the old .ini into "general" once.
    void load(const std::wstring& legacyIni);
    std::vector<Profile> list();
    Profile get(const std::string& id);   // unknown id -> general
    void save(const Profile& p);
    std::wstring folder() const { return dir_; }
    std::vector<std::string> problems();  // files that failed to parse (renamed to .bad)
    // Studio profile manager
    Profile duplicate(const std::string& id, const std::string& newName);
    bool remove(const std::string& id);   // built-ins and General cannot be removed
    void restoreDefaults(const std::string& id);
    bool isBuiltIn(const std::string& id);

private:
    Profile fromJson(const nlohmann::json& j, const Profile& fallback);
    void write(const Profile& p);
    std::mutex mu_;
    std::wstring dir_;
    std::vector<Profile> profiles_;
    std::vector<std::string> problems_;
};

// Polls running processes every 2 s and reports which profile should be active.
class GameDetector {
public:
    using Activate = std::function<void(const std::string& id, int reason)>;   // reason: 0 detected, 1 manual, 2 game closed
    void start(ProfileManager& pm, Activate cb);
    void stop();
    void pin(const std::string& id);   // manual selection; "" = back to automatic
    std::string pinned();
    std::string detectedExe();         // what the last poll matched, "" if none

private:
    void run();
    ProfileManager* pm_ = nullptr;
    Activate cb_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::mutex mu_;
    std::string pinned_, current_ = "general", exe_;
    bool pinChanged_ = false;
};

} // namespace vs

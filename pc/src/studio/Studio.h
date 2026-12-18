#pragma once
// Virtual Steering Studio: the desktop control center (Dear ImGui). Pages: Overview, Profiles, Diagnostics,
// Game Integrations, Dashboard, Force Feedback, Settings. Drawing only; it never blocks the input pipeline.
#include "InputState.h"
#include "Keyboard.h"
#include "feedback/ForceFeedback.h"
#include "net/Net.h"
#include "net/Session.h"
#include "profiles/Profiles.h"
#include "telemetry/Recorder.h"
#include "telemetry/Telemetry.h"
#include "Update.h"

#include <imgui.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace vs {

// Recent events for the Overview page. Thread-safe.
class ActivityLog {
public:
    void add(const std::string& text);
    std::vector<std::pair<std::string, std::chrono::system_clock::time_point>> items();
private:
    std::mutex mu_;
    std::deque<std::pair<std::string, std::chrono::system_clock::time_point>> items_;
};

struct NamedWorker { const char* name; Worker* worker; };

struct StudioContext {
    InputState& state;
    Hub& hub;
    ProfileManager& profiles;
    GameDetector& detector;
    TelemetryManager& telemetry;
    ForceFeedback& ffb;
    bool padOk;
    std::string padError;                 // why there is no virtual controller
    std::vector<NamedWorker> workers;
    std::atomic<bool>& invertPitch;
    std::atomic<bool>& rudderStick;
    std::atomic<int>& outputMode;
    KeyMap& keyMap;
    std::mutex& keyMapMu;
    std::wstring ini;
    std::function<void()> saveActive;     // writes the live PC settings into the active profile
    std::function<void()> reloadActive;   // re-applies the active profile after it was edited
    std::string host;
    std::vector<std::string>* ips;
    ActivityLog& log;
    UpdateCheck& update;
    ImFont* fontBig = nullptr;            // 34 px numbers
    ImFont* fontHuge = nullptr;           // 72 px speed / gear
    ImFont* fontSmall = nullptr;          // 13 px labels
    ImFont* fontTitle = nullptr;          // 21 px semibold card titles
    SessionRecorder* recorder = nullptr;  // telemetry recording; null = the Sessions page says it is unavailable
};

void applyStudioTheme();
// Opens the Studio on a page by name ("analyzer", "sessions", ...). Returns false for an unknown name. For scripting and checks.
bool studioOpenPage(const char* name);
// Asks the Analyzer page to open this recording.
void studioAnalyze(const std::string& path);
void drawStudio(StudioContext& c);
void setStudioPage(int page);   // 0 Overview .. 6 Settings, 7 Sessions

} // namespace vs

#include "studio/Studio.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace vs {

// ---------- palette (shared with the phone app) ----------
namespace col {
const ImVec4 bg(0.027f, 0.039f, 0.063f, 1);          // #070A10
const ImVec4 bg2(0.051f, 0.071f, 0.110f, 1);         // #0D121C
const ImVec4 panel(0.067f, 0.098f, 0.145f, 1);       // #111925
const ImVec4 raised(0.090f, 0.133f, 0.192f, 1);      // #172231
const ImVec4 blue(0.141f, 0.659f, 1.000f, 1);        // #24A8FF
const ImVec4 cyan(0.000f, 0.835f, 1.000f, 1);        // #00D5FF
const ImVec4 green(0.486f, 1.000f, 0.420f, 1);       // #7CFF6B
const ImVec4 orange(1.000f, 0.667f, 0.212f, 1);      // #FFAA36
const ImVec4 red(1.000f, 0.255f, 0.294f, 1);         // #FF414B
const ImVec4 text(0.949f, 0.965f, 0.988f, 1);        // #F2F6FC
const ImVec4 dim(0.510f, 0.565f, 0.643f, 1);         // #8290A4
const ImVec4 border(0.30f, 0.40f, 0.55f, 0.22f);
} // namespace col

static ImU32 u32(const ImVec4& v, float a = 1.f) { return ImGui::GetColorU32(ImVec4(v.x, v.y, v.z, v.w * a)); }

void applyStudioTheme() {
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 0; st.ChildRounding = 12; st.FrameRounding = 8; st.GrabRounding = 8; st.PopupRounding = 10;
    st.ScrollbarRounding = 8; st.TabRounding = 8;
    st.WindowPadding = ImVec2(0, 0); st.FramePadding = ImVec2(14, 8); st.ItemSpacing = ImVec2(12, 10);
    st.ItemInnerSpacing = ImVec2(8, 6); st.CellPadding = ImVec2(10, 6);
    st.ChildBorderSize = 1; st.FrameBorderSize = 0; st.ScrollbarSize = 8; st.GrabMinSize = 12;
    st.SelectableTextAlign = ImVec2(0, 0.5f);
    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg] = col::bg;
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);   // cards draw their own background
    c[ImGuiCol_PopupBg] = col::raised;
    c[ImGuiCol_Border] = col::border;
    c[ImGuiCol_Text] = col::text;
    c[ImGuiCol_TextDisabled] = col::dim;
    c[ImGuiCol_FrameBg] = col::raised;
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.12f, 0.18f, 0.26f, 1);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.14f, 0.22f, 0.32f, 1);
    c[ImGuiCol_Button] = col::raised;
    c[ImGuiCol_ButtonHovered] = ImVec4(0.13f, 0.25f, 0.39f, 1);
    c[ImGuiCol_ButtonActive] = ImVec4(0.11f, 0.45f, 0.70f, 1);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(1, 1, 1, 0.10f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1, 1, 1, 0.18f);
    c[ImGuiCol_ScrollbarGrabActive] = ImVec4(1, 1, 1, 0.25f);
    c[ImGuiCol_Header] = ImVec4(0.10f, 0.20f, 0.32f, 1);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.12f, 0.24f, 0.38f, 1);
    c[ImGuiCol_HeaderActive] = ImVec4(0.14f, 0.30f, 0.46f, 1);
    c[ImGuiCol_CheckMark] = col::cyan;
    c[ImGuiCol_SliderGrab] = col::blue;
    c[ImGuiCol_SliderGrabActive] = col::cyan;
    c[ImGuiCol_PlotHistogram] = col::blue;
    c[ImGuiCol_PlotLines] = col::cyan;
    c[ImGuiCol_Separator] = col::border;
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.025f);
    c[ImGuiCol_TableHeaderBg] = col::raised;
    c[ImGuiCol_TableBorderLight] = col::border;
    c[ImGuiCol_ScrollbarBg] = col::bg2;
}

// ---------- activity log ----------
void ActivityLog::add(const std::string& text) {
    std::lock_guard lock(mu_);
    items_.emplace_front(text, std::chrono::system_clock::now());
    if (items_.size() > 30) items_.pop_back();
}
std::vector<std::pair<std::string, std::chrono::system_clock::time_point>> ActivityLog::items() {
    std::lock_guard lock(mu_);
    return {items_.begin(), items_.end()};
}

namespace {

enum Page { POverview, PProfiles, PDiagnostics, PGames, PDashboard, PFeedback, PSettings, PCount };
const char* kPageNames[] = {"Overview", "Profiles", "Diagnostics", "Game Integrations", "Dashboard", "Force Feedback", "Settings"};
int g_page = POverview;

// History for diagnostics graphs (sampled every frame, ~60 Hz).
constexpr int kHist = 240;
float g_steer[kHist], g_thr[kHist], g_brk[kHist], g_rate[kHist], g_ffb[kHist];
int g_histPos = 0;

auto g_connectedAt = std::chrono::steady_clock::now();
bool g_wasLive = false;

ImFont* g_big = nullptr; ImFont* g_huge = nullptr; ImFont* g_small = nullptr;

// ---------- small widgets ----------
void label(const char* t) {
    if (g_small) ImGui::PushFont(g_small);
    ImGui::TextColored(col::dim, "%s", t);
    if (g_small) ImGui::PopFont();
}

void sectionTitle(const char* t) {
    if (g_small) ImGui::PushFont(g_small);
    ImGui::PushStyleColor(ImGuiCol_Text, col::dim);
    ImGui::TextUnformatted(t);
    ImGui::PopStyleColor();
    if (g_small) ImGui::PopFont();
}

// Card: soft drop shadow, rounded fill with a faint top-to-bottom sheen, hairline rim with a lit top edge.
bool beginPanel(const char* id, ImVec2 size, const char* title = nullptr) {
    ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + size.x, a.y + size.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = 12;
    for (int i = 1; i <= 4; ++i)   // shadow
        dl->AddRectFilled(ImVec2(a.x - i, a.y - i + 3), ImVec2(b.x + i, b.y + i + 3), IM_COL32(0, 0, 0, 22 - i * 4), r + i);
    dl->AddRectFilled(a, b, u32(col::panel), r);
    dl->AddRect(a, b, u32(col::border), r, 0, 1.f);
    dl->AddLine(ImVec2(a.x + r, a.y + 0.5f), ImVec2(b.x - r, a.y + 0.5f), IM_COL32(150, 190, 240, 40), 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    bool open = ImGui::BeginChild(id, size, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (title) { sectionTitle(title); ImGui::Spacing(); }
    return open;
}
void endPanel() { ImGui::EndChild(); }

void dot(const ImVec4& c, float r = 4.5f) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = ImGui::GetTextLineHeight();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + r, p.y + h / 2), r, u32(c));
    ImGui::Dummy(ImVec2(r * 2 + 4, h));
    ImGui::SameLine();
}

// Stat tile: small caption, large value.
void tile(const char* caption, const char* value, const ImVec4& color, float w) {
    ImGui::BeginGroup();
    label(caption);
    if (g_big) ImGui::PushFont(g_big);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(value);
    ImGui::PopStyleColor();
    if (g_big) ImGui::PopFont();
    ImGui::EndGroup();
    (void)w;
}

void hbar(float v, const ImVec4& c, float w, float h = 10.f, bool centered = false) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), u32(col::raised), 2);
    if (centered) {
        float mid = p.x + w / 2, x2 = mid + v * w / 2;
        dl->AddRectFilled(ImVec2(std::min(mid, x2), p.y), ImVec2(std::max(mid, x2), p.y + h), u32(c), 2);
        dl->AddLine(ImVec2(mid, p.y - 2), ImVec2(mid, p.y + h + 2), u32(col::text, 0.6f), 1.5f);
    } else {
        if (v > 0.003f) dl->AddRectFilled(p, ImVec2(p.x + w * std::clamp(v, 0.f, 1.f), p.y + h), u32(c), 2);
    }
    ImGui::Dummy(ImVec2(w, h));
}

void vbar(const char* name, float v, const ImVec4& c, float w, float h) {
    ImGui::BeginGroup();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), u32(col::raised), 3);
    float top = p.y + h * (1 - std::clamp(v, 0.f, 1.f));
    dl->AddRectFilledMultiColor(ImVec2(p.x, top), ImVec2(p.x + w, p.y + h), u32(c), u32(c), u32(c, 0.35f), u32(c, 0.35f));
    if (v > 0.005f) dl->AddLine(ImVec2(p.x, top), ImVec2(p.x + w, top), u32(col::text), 2);
    ImGui::Dummy(ImVec2(w, h));
    char b[16]; snprintf(b, sizeof b, "%d%%", static_cast<int>(v * 100 + 0.5f));
    label(name);
    ImGui::Text("%s", b);
    ImGui::EndGroup();
}

// Steering arc gauge: -1..1
void steerGauge(float v, float radius) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 c(p.x + radius + 6, p.y + radius + 6);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float a0 = 3.14159f * 0.75f, a1 = 3.14159f * 2.25f, mid = 3.14159f * 1.5f;
    dl->PathArcTo(c, radius, a0, a1, 64);
    dl->PathStroke(u32(col::raised), 0, 8);
    float a = mid + v * (a1 - mid);
    dl->PathArcTo(c, radius, std::min(mid, a), std::max(mid, a), 48);
    dl->PathStroke(u32(v >= 0 ? col::green : col::blue), 0, 8);
    dl->AddLine(ImVec2(c.x, c.y - radius - 8), ImVec2(c.x, c.y - radius + 8), u32(col::text, 0.7f), 2);
    char b[16]; snprintf(b, sizeof b, "%+d%%", static_cast<int>(std::round(v * 100)));
    if (g_big) ImGui::PushFont(g_big);
    ImVec2 ts = ImGui::CalcTextSize(b);
    dl->AddText(ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), u32(v >= 0 ? col::green : col::blue), b);
    if (g_big) ImGui::PopFont();
    ImGui::Dummy(ImVec2(radius * 2 + 12, radius * 2 + 12));
}

void buttonLamps(uint32_t buttons) {
    static const struct { const char* n; uint32_t b; } lamps[] = {
        {"A", BtnA}, {"B", BtnB}, {"X", BtnX}, {"Y", BtnY}, {"LB", BtnLB}, {"RB", BtnRB}, {"BACK", BtnBack},
        {"START", BtnStart}, {"UP", BtnDUp}, {"DOWN", BtnDDown}, {"LEFT", BtnDLeft}, {"RIGHT", BtnDRight}, {"LS", BtnLThumb}, {"RS", BtnRThumb}};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < 14; ++i) {
        if (i % 7) ImGui::SameLine();
        ImVec2 p = ImGui::GetCursorScreenPos();
        bool on = buttons & lamps[i].b;
        ImVec2 q(p.x + 50, p.y + 30);
        dl->AddRectFilled(p, q, u32(on ? col::blue : col::raised, on ? 0.9f : 1.f), 3);
        if (on) dl->AddRect(p, q, u32(col::cyan), 3, 0, 1.5f);
        ImVec2 ts = ImGui::CalcTextSize(lamps[i].n);
        dl->AddText(ImVec2(p.x + 25 - ts.x / 2, p.y + 15 - ts.y / 2), u32(on ? col::text : col::dim), lamps[i].n);
        ImGui::Dummy(ImVec2(50, 30));
    }
}

std::string fmtLap(uint32_t ms) {
    char b[32];
    snprintf(b, sizeof b, "%u:%02u.%03u", ms / 60000, (ms / 1000) % 60, ms % 1000);
    return b;
}

const char* gearText(int8_t g) {
    static char b[4];
    if (g < 0) return "R";
    if (g == 0) return "N";
    snprintf(b, sizeof b, "%d", g);
    return b;
}

struct Live {
    Snapshot s;
    PhoneInfo phone;
    ActiveProfile act;
    TelemetryFrame t;
    bool haveT = false;
    AdapterInfo ai;
};

// ---------- sidebar ----------
void sidebar(StudioContext& c, const Live& L, float h) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::bg2);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 18));
    ImGui::BeginChild("side", ImVec2(230, h), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    // wordmark
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    dl->AddRectFilled(p, ImVec2(p.x + 4, p.y + 38), u32(col::blue));
    ImGui::SetCursorScreenPos(ImVec2(p.x + 14, p.y));
    ImGui::BeginGroup();
    ImGui::TextColored(col::text, "VIRTUAL STEERING");
    label("STUDIO 2.0");
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, 18));

    // Selection pill glides to the chosen page (eased each frame).
    static float pillY = -1;
    const float rowH = 36, gap = 4;
    ImVec2 top = ImGui::GetCursorScreenPos();
    float targetY = top.y + g_page * (rowH + gap);
    if (pillY < 0) pillY = targetY;
    pillY += (targetY - pillY) * std::min(1.f, ImGui::GetIO().DeltaTime * 16.f);
    float sw = ImGui::GetContentRegionAvail().x;
    dl->AddRectFilled(ImVec2(top.x - 4, pillY), ImVec2(top.x + sw + 4, pillY + rowH), IM_COL32(36, 168, 255, 34), 9);
    dl->AddRectFilled(ImVec2(top.x - 4, pillY + 9), ImVec2(top.x - 1, pillY + rowH - 9), u32(col::cyan), 2);
    for (int i = 0; i < PCount; ++i) {
        bool sel = g_page == i;
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(1, 1, 1, 0.04f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(1, 1, 1, 0.06f));
        ImGui::PushStyleColor(ImGuiCol_Text, sel ? col::text : col::dim);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 9);
        ImGui::SetCursorScreenPos(ImVec2(top.x + 10, top.y + i * (rowH + gap)));
        if (ImGui::Selectable(kPageNames[i], sel, 0, ImVec2(sw - 10, rowH))) g_page = i;
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);
    }

    // connection footer
    ImGui::SetCursorPosY(h - 110);
    ImGui::Separator();
    ImGui::Spacing();
    if (L.s.live) {
        dot(col::green); ImGui::TextColored(col::green, "CONNECTED");
        ImGui::TextColored(col::text, "%s", L.phone.v2 && !L.phone.deviceName.empty() ? L.phone.deviceName.c_str() : "Phone");
        label((std::string(sourceName(L.s.source)) + (L.phone.pingMs >= 0 ? "  ·  " + std::to_string(L.phone.pingMs) + " ms" : "")).c_str());
    } else {
        dot(col::dim); ImGui::TextColored(col::dim, "WAITING FOR PHONE");
        label("Open the app and tap Connect");
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void pageHeader(const char* title, const char* sub = nullptr) {
    if (g_big) ImGui::PushFont(g_big);
    ImGui::TextUnformatted(title);
    if (g_big) ImGui::PopFont();
    if (sub) label(sub);
    ImGui::Dummy(ImVec2(0, 8));
}

// ---------- Overview ----------
// Runs allow-firewall.ps1 elevated (Windows asks for permission).
void allowFirewall() {
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir = exe; dir = dir.substr(0, dir.find_last_of(L'\\'));
    std::wstring script = dir + L"\\allow-firewall.ps1";
    if (GetFileAttributesW(script.c_str()) == INVALID_FILE_ATTRIBUTES) script = dir + L"\\..\\..\\allow-firewall.ps1";
    std::wstring args = L"-NoProfile -ExecutionPolicy Bypass -File \"" + script + L"\"";
    ShellExecuteW(nullptr, L"runas", L"powershell.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

// Numbered step badge: filled green check when done, blue number otherwise.
void stepBadge(int n, bool done) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float r = 13;
    ImVec2 c(p.x + r, p.y + r);
    if (done) {
        dl->AddCircleFilled(c, r, u32(col::green));
        dl->AddLine(ImVec2(c.x - 6, c.y), ImVec2(c.x - 2, c.y + 5), u32(col::bg), 2.5f);
        dl->AddLine(ImVec2(c.x - 2, c.y + 5), ImVec2(c.x + 6, c.y - 5), u32(col::bg), 2.5f);
    } else {
        dl->AddCircle(c, r, u32(col::blue), 0, 2);
        char t[4]; snprintf(t, sizeof t, "%d", n);
        ImVec2 ts = ImGui::CalcTextSize(t);
        dl->AddText(ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), u32(col::blue), t);
    }
    ImGui::Dummy(ImVec2(r * 2 + 8, r * 2));
    ImGui::SameLine();
}

// First-run guide shown on Overview until a phone connects.
void getStarted(StudioContext& c, float W, float h) {
    beginPanel("start", ImVec2(W, h), "GET STARTED  -  3 STEPS, ABOUT 2 MINUTES");
    float cw = (W - 28 - 2 * 16) / 3;
    auto column = [&](const char* id, int n, bool done, const char* title, auto body) {
        ImGui::BeginChild(id, ImVec2(cw, h - 52), 0, ImGuiWindowFlags_NoScrollbar);
        stepBadge(n, done);
        ImGui::BeginGroup();
        ImGui::TextUnformatted(title);
        if (done) ImGui::TextColored(col::green, "Done");
        ImGui::EndGroup();
        ImGui::Spacing();
        ImGui::PushTextWrapPos(cw - 6);
        body();
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
    };
    column("st1", 1, c.padOk, "Controller driver", [&] {
        if (c.padOk) label("ViGEmBus is installed. Games will see an Xbox 360 controller.");
        else {
            ImGui::TextWrapped("Games need the free ViGEmBus driver to see your phone as a controller.");
            if (ImGui::Button("Download ViGEmBus")) ShellExecuteW(nullptr, L"open", L"https://github.com/nefarius/ViGEmBus/releases", nullptr, nullptr, SW_SHOWNORMAL);
            label("Install it, then restart this app.");
        }
    });
    ImGui::SameLine(0, 16);
    column("st2", 2, false, "Get the phone app", [&] {
        ImGui::TextWrapped("Install VirtualSteering.apk on your Android phone (Android 8 or newer).");
        if (ImGui::Button("Open download page")) ShellExecuteW(nullptr, L"open", L"https://github.com/oohhhyyaa1/virtual-steering/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
        label("If Android asks, allow installing apps from your browser.");
    });
    ImGui::SameLine(0, 16);
    column("st3", 3, false, "Connect", [&] {
        ImGui::TextColored(col::blue, "Wi-Fi (easiest)"); 
        ImGui::TextWrapped("Same Wi-Fi as this PC, open the phone app and tap Find my PC. It connects by itself.");
        if (!c.ips->empty()) { label("This PC's address:"); ImGui::SameLine(); ImGui::TextColored(col::text, "%s", c.ips->front().c_str()); }
        if (ImGui::SmallButton("Not found? Allow through firewall")) allowFirewall();
        ImGui::Spacing();
        ImGui::TextColored(col::blue, "USB / Bluetooth");
        label("USB: turn on USB debugging, plug in, tap USB. Bluetooth: pair the phone in Windows first.");
        if (ImGui::SmallButton("Open Bluetooth settings")) ShellExecuteW(nullptr, L"open", L"ms-settings:bluetooth", nullptr, nullptr, SW_SHOWNORMAL);
    });
    endPanel();
}

void pageOverview(StudioContext& c, const Live& L) {
    pageHeader("Overview", "Everything about the current session at a glance");
    float W = ImGui::GetContentRegionAvail().x;
    float tw = (W - 4 * 10) / 5;

    auto statTile = [&](const char* id, const char* cap, const std::string& v, const ImVec4& color) {
        beginPanel(id, ImVec2(tw, 86));
        tile(cap, v.c_str(), color, tw);
        endPanel();
    };
    auto up = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - g_connectedAt).count();
    char upb[32]; snprintf(upb, sizeof upb, "%02lld:%02lld:%02lld", up / 3600, (up / 60) % 60, up % 60);
    statTile("t1", "DEVICE STATUS", L.s.live ? "Connected" : "Waiting", L.s.live ? col::green : col::dim);
    ImGui::SameLine(); statTile("t2", "TRANSPORT", L.s.live ? sourceName(L.s.source) : "-", col::text);
    char rate[32]; snprintf(rate, sizeof rate, "%.0f Hz", L.s.packetsPerSec);
    ImGui::SameLine(); statTile("t3", "INPUT RATE", L.s.live ? rate : "-", col::text);
    ImGui::SameLine(); statTile("t4", "LATENCY", L.s.live && L.phone.pingMs >= 0 ? std::to_string(L.phone.pingMs) + " ms" : "-",
                                L.phone.pingMs > 80 ? col::orange : col::text);
    ImGui::SameLine(); statTile("t5", "UPTIME", L.s.live ? upb : "-", col::text);

    // session strip
    beginPanel("session", ImVec2(W, 70));
    ImGui::Columns(4, nullptr, false);
    label("ACTIVE GAME"); ImGui::Text("%s", c.detector.detectedExe().empty() ? "No game detected" : L.act.name.c_str());
    ImGui::NextColumn(); label("PROFILE"); ImGui::Text("%s%s", L.act.name.c_str(), c.detector.pinned().empty() ? "  (auto)" : "  (manual)");
    ImGui::NextColumn(); label("VIRTUAL CONTROLLER");
    if (c.padOk) ImGui::TextColored(col::green, "Xbox 360 pad active");
    else {
        ImGui::TextColored(col::red, "Not available");
        if (ImGui::SmallButton("Get the ViGEmBus driver"))
            ShellExecuteW(nullptr, L"open", L"https://github.com/nefarius/ViGEmBus/releases", nullptr, nullptr, SW_SHOWNORMAL);
    }
    ImGui::NextColumn(); label("PROTOCOL"); ImGui::Text("%s", !L.s.live ? "-" : L.phone.v2 ? "v2 (app 2.0)" : "v1 (older app)");
    ImGui::Columns(1);
    endPanel();

    const Packet& p = L.s.packet;
    float h = 250;
    if (!L.s.live) { getStarted(c, W, 312); goto bottom; }
    {
    beginPanel("steer", ImVec2(230, h), p.mode == 1 ? "ROLL INPUT" : "STEERING INPUT");
    steerGauge(p.steer / 32767.f, 80);
    endPanel();
    ImGui::SameLine();
    beginPanel("pedals", ImVec2(200, h), "PEDALS");
    vbar(p.mode == 1 ? "THROTTLE" : "GAS", p.throttle / 65535.f, col::green, 50, 150);
    ImGui::SameLine(0, 30);
    vbar("BRAKE", p.brake / 65535.f, col::red, 50, 150);
    endPanel();
    ImGui::SameLine();
    beginPanel("buttons", ImVec2(W - 230 - 200 - 20, h), "BUTTONS");
    buttonLamps(p.buttons);
    ImGui::Spacing();
    label("FORCE FEEDBACK OUTPUT");
    hbar(c.ffb.mixedLevel(), col::cyan, ImGui::GetContentRegionAvail().x, 12);
    endPanel();
    }
bottom:
    float bw = (W - 20) / 3;
    beginPanel("activity", ImVec2(bw, std::max(150.f, ImGui::GetContentRegionAvail().y - 6)), "RECENT ACTIVITY");
    for (auto& [text, when] : c.log.items()) {
        std::time_t tt = std::chrono::system_clock::to_time_t(when);
        std::tm tm{}; localtime_s(&tm, &tt);
        char tb[16]; strftime(tb, sizeof tb, "%H:%M:%S", &tm);
        ImGui::TextColored(col::dim, "%s", tb); ImGui::SameLine(); ImGui::TextWrapped("%s", text.c_str());
    }
    endPanel();
    ImGui::SameLine();
    beginPanel("tstat", ImVec2(bw, std::max(150.f, ImGui::GetContentRegionAvail().y - 6)), "TELEMETRY STATUS");
    ImGui::Text("%s", adapterDisplayName(L.ai.type));
    dot(L.ai.receiving ? col::green : (L.ai.type == "none" ? col::dim : col::orange));
    ImGui::TextWrapped("%s", L.ai.state.c_str());
    if (L.ai.receiving) ImGui::TextColored(col::dim, "%.0f updates/s", L.ai.rateHz);
    endPanel();
    ImGui::SameLine();
    beginPanel("quick", ImVec2(bw, std::max(150.f, ImGui::GetContentRegionAvail().y - 6)), "QUICK ACTIONS");
    float qw = ImGui::GetContentRegionAvail().x;
    if (ImGui::Button("Test force feedback", ImVec2(qw, 0))) c.ffb.test(FxCollision);
    if (ImGui::Button("Open diagnostics", ImVec2(qw, 0))) g_page = PDiagnostics;
    if (ImGui::Button("Game integrations", ImVec2(qw, 0))) g_page = PGames;
    if (ImGui::Button("Open profiles folder", ImVec2(qw, 0)))
        ShellExecuteW(nullptr, L"open", c.profiles.folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    endPanel();
}

// ---------- Profiles ----------
char g_renameBuf[64] = "";
std::string g_selProfile = "general";
std::string g_profileMsg;

void pageProfiles(StudioContext& c, const Live& L) {
    pageHeader("Profiles", "General is always there; game profiles switch automatically when the game starts");
    float W = ImGui::GetContentRegionAvail().x;
    float H = ImGui::GetContentRegionAvail().y;
    auto list = c.profiles.list();

    beginPanel("plist", ImVec2(330, H), "YOUR PROFILES");
    std::string pin = c.detector.pinned();
    if (ImGui::RadioButton("Automatic (detect the running game)", pin.empty())) c.detector.pin("");
    ImGui::Spacing();
    for (auto& p : list) {
        bool sel = g_selProfile == p.id;
        ImVec2 q = ImGui::GetCursorScreenPos();
        ImGui::PushID(p.id.c_str());
        if (ImGui::Selectable("##p", sel, 0, ImVec2(0, 46))) g_selProfile = p.id;
        ImGui::PopID();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddText(ImVec2(q.x + 8, q.y + 5), u32(col::text), p.name.c_str());
        const char* kind = p.id == "general" ? "Universal controller" : p.mode == 1 ? "Flight" : p.id.rfind("custom-", 0) == 0 ? "Custom" : "Racing";
        if (g_small) ImGui::PushFont(g_small);
        dl->AddText(ImVec2(q.x + 8, q.y + 25), u32(col::dim), kind);
        float x = q.x + ImGui::GetContentRegionAvail().x - 6;
        auto badge = [&](const char* t, const ImVec4& cc) {
            ImVec2 ts = ImGui::CalcTextSize(t);
            x -= ts.x + 12;
            dl->AddRectFilled(ImVec2(x, q.y + 14), ImVec2(x + ts.x + 10, q.y + 32), u32(cc, 0.18f), 3);
            dl->AddText(ImVec2(x + 5, q.y + 15), u32(cc), t);
        };
        if (p.id == L.act.id) badge("ACTIVE", col::green);
        if (p.id == "general") badge("DEFAULT", col::blue);
        if (g_small) ImGui::PopFont();
    }
    endPanel();
    ImGui::SameLine();

    Profile pr = c.profiles.get(g_selProfile);
    beginPanel("pdetail", ImVec2(W - 340, H), "PROFILE DETAILS");
    if (g_big) ImGui::PushFont(g_big);
    ImGui::TextUnformatted(pr.name.c_str());
    if (g_big) ImGui::PopFont();
    label(pr.id.c_str());
    ImGui::Spacing();
    if (ImGui::Button(pin == pr.id ? "Pinned (click for automatic)" : "Use this profile now")) c.detector.pin(pin == pr.id ? "" : pr.id);
    ImGui::Separator();

    bool changed = false;
    if (pr.id != "general") {
        sectionTitle("GAME DETECTION");
        changed |= ImGui::Checkbox("Switch to this profile automatically", &pr.detect);
        std::string exes;
        for (auto& e : pr.exes) exes += (exes.empty() ? "" : ", ") + e;
        char eb[256]; snprintf(eb, sizeof eb, "%s", exes.c_str());
        ImGui::SetNextItemWidth(360);
        if (ImGui::InputText("Game executable(s)", eb, sizeof eb, ImGuiInputTextFlags_EnterReturnsTrue)) {
            pr.exes.clear();
            std::string cur;
            for (char ch : std::string(eb) + ",") {
                if (ch == ',') { while (!cur.empty() && cur.front() == ' ') cur.erase(0, 1); while (!cur.empty() && cur.back() == ' ') cur.pop_back();
                                 if (!cur.empty()) { for (auto& x : cur) x = static_cast<char>(tolower(static_cast<unsigned char>(x))); pr.exes.push_back(cur); } cur.clear(); }
                else cur += ch;
            }
            changed = true;
        }
        label("Press Enter to save. Example: acs.exe");
    }
    sectionTitle("CONTROLS");
    int mode = pr.mode == 0 ? 0 : pr.mode == 1 ? 1 : 2;
    ImGui::SetNextItemWidth(200);
    if (ImGui::Combo("Phone mode", &mode, "Car\0Plane\0Keep what the phone uses\0")) { pr.mode = mode == 2 ? 255 : mode; changed = true; }
    ImGui::SetNextItemWidth(200);
    changed |= ImGui::Combo("Output", &pr.outputMode, "Xbox controller\0Keyboard\0Both\0");
    changed |= ImGui::Checkbox("Invert pitch", &pr.invertPitch);
    ImGui::SameLine(); changed |= ImGui::Checkbox("Rudder on right stick (off = LB/RB)", &pr.rudderOnRightStick);
    sectionTitle("GAME TELEMETRY");
    int at = pr.adapterType == "ac_shm" ? 1 : pr.adapterType == "outgauge" ? 2 : pr.adapterType == "forza" ? 3 : pr.adapterType == "scs" ? 4 : 0;
    ImGui::SetNextItemWidth(260);
    if (ImGui::Combo("Adapter", &at, "None\0Assetto Corsa shared memory\0OutGauge UDP (BeamNG, LFS)\0Forza Data Out UDP\0SCS plugin (ETS2 / ATS)\0")) {
        static const char* t[] = {"none", "ac_shm", "outgauge", "forza", "scs"};
        pr.adapterType = t[at]; changed = true;
    }
    if (at == 2 || at == 3) {
        ImGui::SetNextItemWidth(120);
        if (ImGui::InputInt("UDP port (0 = default)", &pr.adapterPort)) {
            pr.adapterPort = std::clamp(pr.adapterPort, 0, 65535);
            changed = true;
        }
    }
    changed |= ImGui::Checkbox("Telemetry enabled", &pr.adapterEnabled);
    if (pr.adapterType == "ac_shm")
        label("Assetto Corsa: shared memory is read automatically while the game is running.");
    else if (pr.adapterType == "outgauge")
        label("BeamNG / LFS: enable OutGauge and set destination IP to 127.0.0.1. Default port: 4444.");
    else if (pr.adapterType == "forza")
        label("Forza Horizon: enable Data Out and set destination IP to 127.0.0.1. Default port: 5300.");
    else if (pr.adapterType == "scs")
        label("ETS2 / ATS: install the Virtual Steering plugin from Game Integrations, then start the game (untested).");
    else if (pr.id == "msfs")
        label("Telemetry is not supported yet. Controller input works; SimConnect integration is still needed.");
    else if (pr.id == "slow-roads")
        label("Controller only: this game does not publish telemetry to Virtual Steering.");
    else
        label("Choose an adapter only when its game telemetry output is enabled and configured.");
    label("Steering, layout and dashboard settings for this profile live on the phone and follow it automatically.");

    if (changed) {
        c.profiles.save(pr);
        if (pr.id == L.act.id) c.reloadActive();
    }

    ImGui::Separator();
    ImGui::SetNextItemWidth(220);
    ImGui::InputTextWithHint("##newname", "New profile name", g_renameBuf, sizeof g_renameBuf);
    ImGui::SameLine();
    if (ImGui::Button("Duplicate") && g_renameBuf[0]) {
        Profile n = c.profiles.duplicate(pr.id, g_renameBuf);
        g_selProfile = n.id; g_renameBuf[0] = 0;
        g_profileMsg = "Created " + n.name;
        c.log.add("Profile created: " + n.name);
    }
    ImGui::SameLine();
    if (ImGui::Button("Export")) {
        std::string path = std::string("profile ") + pr.id + ".json";
        if (OpenClipboard(nullptr)) {
            EmptyClipboard();
            std::string text = pr.raw.is_null() ? std::string("{}") : pr.raw.dump(2);
            Profile fresh = c.profiles.get(pr.id);
            text = fresh.raw.dump(2);
            HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
            memcpy(GlobalLock(g), text.c_str(), text.size() + 1);
            GlobalUnlock(g);
            SetClipboardData(CF_TEXT, g);
            CloseClipboard();
            g_profileMsg = "Profile JSON copied to the clipboard";
        }
        (void)path;
    }
    ImGui::SameLine();
    if (ImGui::Button("Import")) {
        g_profileMsg = "The clipboard has no profile JSON";
        if (OpenClipboard(nullptr)) {
            if (HANDLE h = GetClipboardData(CF_TEXT)) {
                std::string text(static_cast<const char*>(GlobalLock(h)));
                GlobalUnlock(h);
                try {
                    auto j = nlohmann::json::parse(text);
                    std::string name = j.value("name", std::string("Imported"));
                    Profile n = c.profiles.duplicate("general", name + " (imported)");
                    j["id"] = n.id; j["name"] = n.name;
                    std::wstring path = c.profiles.folder() + L"\\" + std::wstring(n.id.begin(), n.id.end()) + L".json";
                    FILE* f = _wfopen(path.c_str(), L"wb");
                    if (f) { std::string d = j.dump(2); fwrite(d.data(), 1, d.size(), f); fclose(f); }
                    c.profiles.load(c.ini);
                    g_selProfile = n.id;
                    g_profileMsg = "Imported " + n.name;
                } catch (...) {}
            }
            CloseClipboard();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Restore defaults")) { c.profiles.restoreDefaults(pr.id); if (pr.id == L.act.id) c.reloadActive(); g_profileMsg = "Defaults restored"; }
    if (!c.profiles.isBuiltIn(pr.id)) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.45f, 0.10f, 0.12f, 1));
        if (ImGui::Button("Delete")) {
            if (pin == pr.id) c.detector.pin("");
            c.profiles.remove(pr.id);
            c.log.add("Profile deleted: " + pr.name);
            g_selProfile = "general";
        }
        ImGui::PopStyleColor();
    }
    if (!g_profileMsg.empty()) ImGui::TextColored(col::cyan, "%s", g_profileMsg.c_str());
    for (auto& pb : c.profiles.problems()) ImGui::TextColored(col::red, "%s", pb.c_str());
    endPanel();
}

// ---------- Diagnostics ----------
void pageDiagnostics(StudioContext& c, const Live& L) {
    pageHeader("Diagnostics", "Live controller health");
    float W = ImGui::GetContentRegionAvail().x;
    float half = (W - 10) / 2;
    const Packet& p = L.s.packet;

    beginPanel("dg1", ImVec2(half, 200), "STEERING (last 4 s)");
    ImGui::PlotLines("##s", g_steer, kHist, g_histPos, nullptr, -1, 1, ImVec2(-1, 110));
    hbar(p.steer / 32767.f, col::blue, ImGui::GetContentRegionAvail().x, 10, true);
    ImGui::Text("%+.1f%%   pitch %+.1f%%   rudder %+.1f%%", p.steer / 327.67f, p.pitch / 327.67f, p.rudder / 327.67f);
    endPanel();
    ImGui::SameLine();
    beginPanel("dg2", ImVec2(half, 200), "PEDALS (last 4 s)");
    ImGui::PushStyleColor(ImGuiCol_PlotLines, col::green);
    ImGui::PlotLines("##t", g_thr, kHist, g_histPos, nullptr, 0, 1, ImVec2(-1, 60));
    ImGui::PopStyleColor();
    ImGui::PushStyleColor(ImGuiCol_PlotLines, col::red);
    ImGui::PlotLines("##b", g_brk, kHist, g_histPos, nullptr, 0, 1, ImVec2(-1, 60));
    ImGui::PopStyleColor();
    ImGui::Text("Gas %.0f%%   Brake %.0f%%", p.throttle / 655.35f, p.brake / 655.35f);
    endPanel();

    beginPanel("dg3", ImVec2(half, 230), "CONNECTION");
    float loss = c.state.lossPermille() / 10.f;
    bool unstable = L.s.live && (loss > 2 || (L.phone.v2 && !L.phone.heartbeat) || L.phone.pingMs > 80);
    if (!L.s.live) { dot(col::red); ImGui::TextColored(col::red, "Disconnected (controls held at center)"); }
    else if (unstable) { dot(col::orange); ImGui::TextColored(col::orange, "Unstable"); }
    else { dot(col::green); ImGui::TextColored(col::green, "Healthy"); }
    ImGui::Text("Transport      %s %s", sourceName(L.s.source), L.s.peer.c_str());
    ImGui::Text("Packet rate    %.0f /s", L.s.packetsPerSec);
    ImGui::Text("Packet loss    %.1f %%", loss);
    ImGui::Text("Latency        %s", L.phone.pingMs >= 0 ? (std::to_string(L.phone.pingMs) + " ms round trip").c_str() : "n/a");
    ImGui::Text("Protocol       %s", L.phone.v2 ? ("v2 · app " + L.phone.appVersion).c_str() : "v1");
    ImGui::Text("Heartbeat      %s", !L.phone.v2 ? "n/a (v1)" : L.phone.heartbeat ? "OK" : "missing");
    ImGui::Text("Phone receives %u feedback frames/s", L.phone.phoneRxRate);
    ImGui::PlotHistogram("##r", g_rate, kHist, g_histPos, "packets/s", 0, 160, ImVec2(-1, 40));
    endPanel();
    ImGui::SameLine();
    beginPanel("dg4", ImVec2(half, 230), "BUTTONS & OUTPUT");
    buttonLamps(p.buttons);
    ImGui::Spacing();
    label("FORCE FEEDBACK MIX");
    ImGui::PlotLines("##f", g_ffb, kHist, g_histPos, nullptr, 0, 1, ImVec2(-1, 50));
    label("CONNECTIONS");
    for (auto& w : c.workers) {
        dot(w.worker->ok() ? col::green : col::red, 3.5f);
        ImGui::Text("%-10s %s", w.name, w.worker->status().c_str());
    }
    endPanel();
    label("Gyroscope state and calibration are shown live on the phone: Settings > Steering Lab.");
}

// ---------- ETS2 / ATS plugin install ----------
std::string g_scsMsg;

std::string narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}

// Steam library folders: the main Steam folder plus every "path" in libraryfolders.vdf.
std::vector<std::filesystem::path> steamLibraries() {
    std::vector<std::filesystem::path> libs;
    wchar_t buf[MAX_PATH]; DWORD sz = sizeof buf;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, buf, &sz) != ERROR_SUCCESS) return libs;
    std::filesystem::path steam = buf;
    libs.push_back(steam);
    std::ifstream in(steam / L"steamapps" / L"libraryfolders.vdf");
    std::string line;
    while (std::getline(in, line)) {
        auto k = line.find("\"path\"");
        if (k == std::string::npos) continue;
        auto a = line.find('"', k + 6), b = line.rfind('"');
        if (a == std::string::npos || b <= a) continue;
        std::string v = line.substr(a + 1, b - a - 1), out;
        for (size_t i = 0; i < v.size(); ++i) { if (v[i] == '\\' && i + 1 < v.size() && v[i + 1] == '\\') ++i; out += v[i]; }
        int n = MultiByteToWideChar(CP_UTF8, 0, out.c_str(), -1, nullptr, 0);
        std::wstring w(n > 0 ? n - 1 : 0, L'\0');
        if (n > 1) MultiByteToWideChar(CP_UTF8, 0, out.c_str(), -1, w.data(), n);
        libs.push_back(w);
    }
    return libs;
}

// Copies VirtualSteeringScs.dll (next to this exe) into <game>\bin\win_x64\plugins. Returns a message for the user.
std::string installScsPlugin(const std::wstring& game) {
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::filesystem::path dll = std::filesystem::path(exe).parent_path() / L"VirtualSteeringScs.dll";
    std::error_code ec;
    if (!std::filesystem::exists(dll, ec)) return "VirtualSteeringScs.dll is missing next to VirtualSteering.exe. Download the full PC zip again.";
    for (auto& lib : steamLibraries()) {
        std::filesystem::path bin = lib / L"steamapps" / L"common" / game / L"bin" / L"win_x64";
        if (!std::filesystem::exists(bin, ec)) continue;
        std::filesystem::create_directories(bin / L"plugins", ec);
        std::filesystem::copy_file(dll, bin / L"plugins" / L"VirtualSteeringScs.dll", std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) return "Could not copy the plugin (" + ec.message() + "). Close the game and try again, or copy it by hand into " + narrow((bin / L"plugins").wstring());
        return "Plugin installed in " + narrow((bin / L"plugins").wstring()) + ". Start the game and click OK on the SDK message.";
    }
    ShellExecuteW(nullptr, L"open", std::filesystem::path(exe).parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return "Game not found in your Steam libraries. Copy VirtualSteeringScs.dll (folder just opened) into <game folder>\\bin\\win_x64\\plugins.";
}

// ---------- Game integrations ----------
void pageGames(StudioContext& c, const Live& L) {
    pageHeader("Game Integrations", "Configure the game's telemetry output, then check live fields here. Controller input works independently.");
    static const struct { const char* id; const char* how; } games[] = {
        {"assetto-corsa", "Nothing to set up. Telemetry appears once you are on track."},
        {"beamng", "In BeamNG: Options > Other > enable OutGauge, IP 127.0.0.1, port 4444."},
        {"forza-horizon", "In Forza: Settings > HUD and Gameplay > Data Out ON, IP 127.0.0.1, port 5300."},
        {"ets2", "Click Install plugin, then start the game and accept the SDK message. Untested so far."},
        {"ats", "Click Install plugin, then start the game and accept the SDK message. Untested so far."},
        {"msfs", "Controller works. Telemetry needs SimConnect: not supported yet."},
        {"slow-roads", "Controller only: the game does not publish telemetry."},
    };
    static const char* fieldNames[] = {"Speed", "RPM", "Max RPM", "Gear", "Fuel", "Fuel cap", "Engine temp", "Oil temp",
                                       "Tyre temps", "Lap", "Lap time", "Last lap", "Best lap", "Position", "ABS/TC flags", "Inputs"};
    std::string running = c.detector.detectedExe();
    if (!g_scsMsg.empty()) ImGui::TextWrapped("%s", g_scsMsg.c_str());
    if (ImGui::BeginTable("games", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Game", 0, 1.0f);
        ImGui::TableSetupColumn("Detection", 0, 0.8f);
        ImGui::TableSetupColumn("Telemetry", 0, 1.4f);
        ImGui::TableSetupColumn("Setup", 0, 2.0f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 104.f);
        ImGui::TableHeadersRow();
        for (auto& g : games) {
            Profile pr = c.profiles.get(g.id);
            bool isActive = L.act.id == pr.id;
            bool detected = isActive && !running.empty();
            ImGui::TableNextRow(0, 66);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(pr.name.c_str());
            label(pr.exes.empty() ? "" : pr.exes.front().c_str());
            ImGui::TableNextColumn();
            if (detected) { dot(col::green); ImGui::TextColored(col::green, "Running"); }
            else { dot(col::dim); ImGui::TextColored(col::dim, "Not running"); }
            ImGui::TableNextColumn();
            bool adapterAvailable = pr.adapterType == "ac_shm" || pr.adapterType == "outgauge" || pr.adapterType == "forza" || pr.adapterType == "scs";
            if (!adapterAvailable && (pr.id == "ets2" || pr.id == "ats" || pr.id == "msfs")) {
                ImGui::TextColored(col::orange, "Not available yet");
                label("Controller only");
            } else if (pr.adapterType == "none") {
                ImGui::TextColored(col::dim, "Not configured");
                label("Controller only");
            } else {
                ImGui::Text("%s", adapterDisplayName(pr.adapterType));
            }
            if (isActive && adapterAvailable && pr.adapterEnabled) {
                dot(L.ai.receiving ? col::green : col::orange, 3.5f);
                ImGui::TextWrapped("%s", L.ai.state.c_str());
                if (L.ai.validMask) {
                    std::string f;
                    for (int i = 0; i < 16; ++i) if (L.ai.validMask & (1u << i)) f += (f.empty() ? "" : ", ") + std::string(fieldNames[i]);
                    label(f.c_str());
                }
            } else if (adapterAvailable && !pr.adapterEnabled) label("Disabled in profile");
            else if (adapterAvailable) label("Starts when this game's profile is active");
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", g.how);
            ImGui::TableNextColumn();
            ImGui::PushID(g.id);
            if (ImGui::SmallButton("Configure")) { g_selProfile = g.id; g_page = PProfiles; }
            if (pr.id == "ets2" || pr.id == "ats") {
                if (ImGui::SmallButton("Install plugin"))
                    g_scsMsg = installScsPlugin(pr.id == "ets2" ? L"Euro Truck Simulator 2" : L"American Truck Simulator");
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

// ---------- Dashboard preview ----------
bool g_mph = false;
void pageDashboard(StudioContext& c, const Live& L) {
    (void)c;
    pageHeader("Dashboard", "Live preview of what the phone dashboard shows (real game data only)");
    ImGui::Checkbox("Show mph", &g_mph);
    float W = ImGui::GetContentRegionAvail().x, H = ImGui::GetContentRegionAvail().y;
    beginPanel("dash", ImVec2(W, H));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetContentRegionAvail().y;
    if (!L.haveT) {
        const char* m1 = "No game telemetry";
        const char* m2 = L.ai.type == "none" ? "The active profile has no telemetry adapter. Start a supported game (Assetto Corsa, BeamNG, Forza)."
                                             : L.ai.state.c_str();
        if (g_big) ImGui::PushFont(g_big);
        ImVec2 s1 = ImGui::CalcTextSize(m1);
        dl->AddText(ImVec2(o.x + (w - s1.x) / 2, o.y + h / 2 - 40), u32(col::dim), m1);
        if (g_big) ImGui::PopFont();
        ImVec2 s2 = ImGui::CalcTextSize(m2);
        dl->AddText(ImVec2(o.x + (w - s2.x) / 2, o.y + h / 2 + 4), u32(col::dim), m2);
        endPanel();
        return;
    }
    const TelemetryFrame& t = L.t;
    // shift lights
    float r = (t.valid & TvMaxRpm) && t.maxRpm > 0 ? t.rpm / t.maxRpm : 0;
    int lights = 15;
    float lw = std::min(36.f, (w * 0.6f) / lights);
    float lx = o.x + (w - lights * lw) / 2;
    for (int i = 0; i < lights; ++i) {
        float th = 0.60f + 0.38f * i / (lights - 1);
        ImVec4 cc = i < 5 ? col::green : i < 10 ? col::orange : col::red;
        bool lit = (t.valid & TvRpm) && r >= th;
        if (r > 0.97f) lit = (static_cast<int>(ImGui::GetTime() * 8) % 2) == 0;   // flash at the limiter
        dl->AddCircleFilled(ImVec2(lx + i * lw + lw / 2, o.y + 18), lw * 0.32f, u32(cc, lit ? 1.f : 0.12f));
    }
    // speed + gear
    float cx = o.x + w / 2, cy = o.y + h * 0.42f;
    char sp[16] = "--";
    if (t.valid & TvSpeed) snprintf(sp, sizeof sp, "%.0f", t.speedMps * (g_mph ? 2.23694f : 3.6f));
    if (g_huge) ImGui::PushFont(g_huge);
    ImVec2 ss = ImGui::CalcTextSize(sp);
    dl->AddText(ImVec2(cx - ss.x / 2, cy - ss.y), u32(col::text), sp);
    const char* gt = (t.valid & TvGear) ? gearText(t.gear) : "-";
    ImVec2 gs = ImGui::CalcTextSize(gt);
    dl->AddText(ImVec2(cx - gs.x / 2, cy + 40), u32(col::cyan), gt);
    if (g_huge) ImGui::PopFont();
    const char* unit = g_mph ? "MPH" : "KM/H";
    ImVec2 us = ImGui::CalcTextSize(unit);
    dl->AddText(ImVec2(cx - us.x / 2, cy + 4), u32(col::dim), unit);
    // rpm bar
    if (t.valid & TvRpm) {
        float bx = o.x + w * 0.2f, bw = w * 0.6f, by = cy + 150;
        dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + 10), u32(col::raised), 3);
        dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw * std::clamp(r, 0.f, 1.f), by + 10), u32(r > 0.9f ? col::red : r > 0.75f ? col::orange : col::blue), 3);
        char rb[24]; snprintf(rb, sizeof rb, "%.0f RPM", t.rpm);
        dl->AddText(ImVec2(bx, by + 14), u32(col::dim), rb);
    }
    // side widgets
    auto side = [&](float x, float y, const char* cap, const std::string& v) {
        dl->AddText(ImVec2(x, y), u32(col::dim), cap);
        if (g_big) ImGui::PushFont(g_big);
        dl->AddText(ImVec2(x, y + 18), u32(col::text), v.c_str());
        if (g_big) ImGui::PopFont();
    };
    char b[48];
    float lxp = o.x + 30, rxp = o.x + w - 200;
    if (t.valid & TvFuel) { snprintf(b, sizeof b, (t.valid & TvFuelCap) && t.fuelCapL == 100.f ? "%.0f%%" : "%.1f L", t.fuelL); side(lxp, o.y + 60, "FUEL", b); }
    if (t.valid & TvEngineTemp) { snprintf(b, sizeof b, "%.0f°C", t.engineTempC); side(lxp, o.y + 140, "WATER TEMP", b); }
    if (t.valid & TvOilTemp) { snprintf(b, sizeof b, "%.0f°C", t.oilTempC); side(rxp, o.y + 60, "OIL TEMP", b); }
    if (t.valid & TvTyreTemp) {
        snprintf(b, sizeof b, "%.0f %.0f / %.0f %.0f", t.tyreTempC[0], t.tyreTempC[1], t.tyreTempC[2], t.tyreTempC[3]);
        side(rxp, o.y + 140, "TYRES °C", b);
    }
    // lap strip
    float sy = o.y + h - 70;
    float cw = w / 4;
    if (t.valid & TvLapTime) side(o.x + 20, sy, "LAP TIME", fmtLap(t.lapMs));
    if (t.valid & TvBestLap) side(o.x + 20 + cw, sy, "BEST LAP", fmtLap(t.bestLapMs));
    if (t.valid & TvLastLap) side(o.x + 20 + cw * 2, sy, "LAST LAP", fmtLap(t.lastLapMs));
    if (t.valid & TvPosition) { snprintf(b, sizeof b, "P%u  ·  LAP %u", t.position, t.lap); side(o.x + 20 + cw * 3, sy, "POSITION", b); }
    endPanel();
}

// ---------- Force feedback ----------
void pageFeedback(StudioContext& c, const Live& L) {
    pageHeader("Force Feedback", "Phone vibration from the game's rumble plus effects made from telemetry. It's haptics, not steering torque.");
    Profile pr = c.profiles.get(L.act.id);
    FfbConfig cfg = pr.ffb;
    bool changed = false;
    float W = ImGui::GetContentRegionAvail().x;

    beginPanel("ffbm", ImVec2(W, 110), "OUTPUT");
    ImGui::SetNextItemWidth(300);
    changed |= ImGui::SliderFloat("Master intensity", &cfg.master, 0, 1.5f, "%.2f");
    ImGui::SameLine(0, 40);
    label("LIVE MIX"); ImGui::SameLine();
    hbar(c.ffb.mixedLevel(), col::cyan, 260, 14);
    changed |= ImGui::Checkbox("Game rumble (native)", &cfg.nativeOn);
    ImGui::SameLine(); ImGui::SetNextItemWidth(220);
    changed |= ImGui::SliderFloat("##nat", &cfg.native, 0, 1.5f, "strength %.2f");
    ImGui::SameLine(0, 40); hbar(c.ffb.nativeLevel(), col::blue, 260, 10);
    endPanel();

    beginPanel("ffbe", ImVec2(W, ImGui::GetContentRegionAvail().y - 30), "TELEMETRY EFFECTS");
    if (ImGui::BeginTable("fx", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Effect", 0, 1.2f);
        ImGui::TableSetupColumn("On", 0, 0.3f);
        ImGui::TableSetupColumn("Intensity", 0, 1.4f);
        ImGui::TableSetupColumn("Threshold", 0, 1.4f);
        ImGui::TableSetupColumn("Output", 0, 1.0f);
        ImGui::TableSetupColumn("", 0, 0.6f);
        ImGui::TableHeadersRow();
        for (int i = 0; i < FxCount; ++i) {
            ImGui::PushID(i);
            ImGui::TableNextRow(0, 40);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(effectName(i));
            bool avail = L.ai.type != "none" && (L.ai.validMask & effectNeeds(i)) == effectNeeds(i);
            label(avail ? "available in this game" : L.ai.type == "none" ? "needs game telemetry" : "not provided by this game");
            ImGui::TableNextColumn(); changed |= ImGui::Checkbox("##on", &cfg.fx[i].enabled);
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1); changed |= ImGui::SliderFloat("##st", &cfg.fx[i].strength, 0, 1, "%.2f");
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1);
            if (i == FxRpm) changed |= ImGui::SliderFloat("##th", &cfg.fx[i].threshold, 0.5f, 0.99f, "from %.2f of max rpm");
            else if (i == FxCollision) changed |= ImGui::SliderFloat("##th", &cfg.fx[i].threshold, 0.3f, 5.f, "%.1f g jump");
            else if (i == FxKerb || i == FxSlip) changed |= ImGui::SliderFloat("##th", &cfg.fx[i].threshold, 0.f, 0.9f, "%.2f");
            else label("on/off event");
            ImGui::TableNextColumn(); hbar(c.ffb.level(i), col::cyan, ImGui::GetContentRegionAvail().x, 10);
            ImGui::TableNextColumn(); if (ImGui::SmallButton("Test")) c.ffb.test(i);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    endPanel();
    label(L.s.live && L.phone.v2 ? "Changes apply instantly and are saved to the active profile."
                                 : "Connect the 2.0 phone app to feel effects; older apps only get the game's rumble.");
    if (changed) {
        pr.ffb = cfg;
        c.profiles.save(pr);
        c.ffb.setConfig(cfg);
    }
}

// ---------- diagnostic report ----------
// Plain-text snapshot of everything useful for troubleshooting. No personal data beyond the PC name and local IPs.
void saveReport(StudioContext& c, const Live& L) {
    std::wstring dir = c.profiles.folder();
    dir = dir.substr(0, dir.find_last_of(L'\\'));
    std::time_t now = std::time(nullptr);
    std::tm tm{}; localtime_s(&tm, &now);
    wchar_t name[64]; wcsftime(name, 64, L"\\diagnostics-%Y%m%d-%H%M%S.txt", &tm);
    std::wstring path = dir + name;
    FILE* f = _wfopen(path.c_str(), L"w");
    if (!f) return;
    char tb[32]; strftime(tb, sizeof tb, "%Y-%m-%d %H:%M:%S", &tm);
    fprintf(f, "Virtual Steering Studio 2.0 diagnostic report\n%s\n\n", tb);
    fprintf(f, "[Virtual controller]\n%s\n\n", c.padOk ? "Xbox 360 pad active" : ("NOT available: " + c.pad.error()).c_str());
    fprintf(f, "[Connections]\n");
    for (auto& w : c.workers) fprintf(f, "%-10s %s  %s\n", w.name, w.worker->ok() ? "OK " : "ERR", w.worker->status().c_str());
    fprintf(f, "PC: %s", c.host.c_str());
    for (auto& ip : *c.ips) fprintf(f, "  %s", ip.c_str());
    fprintf(f, "\n\n[Phone]\n");
    fprintf(f, "live=%d transport=%s rate=%.0f/s loss=%.1f%%\n", L.s.live, sourceName(L.s.source), L.s.packetsPerSec, c.state.lossPermille() / 10.f);
    fprintf(f, "protocol=%s app=%s device=%s heartbeat=%d ping=%d ms phoneRx=%u/s\n", L.phone.v2 ? "v2" : "v1",
            L.phone.appVersion.c_str(), L.phone.deviceName.c_str(), L.phone.heartbeat, L.phone.pingMs, L.phone.phoneRxRate);
    fprintf(f, "\n[Profile]\nactive=%s (%s) pinned=%s running=%s phoneAcked=%s\n", L.act.id.c_str(), L.act.name.c_str(),
            c.detector.pinned().c_str(), c.detector.detectedExe().c_str(), L.phone.ackedId.c_str());
    for (auto& p : c.profiles.list()) fprintf(f, "  %-20s adapter=%s detect=%d\n", p.id.c_str(), p.adapterType.c_str(), p.detect);
    for (auto& pb : c.profiles.problems()) fprintf(f, "  PROBLEM: %s\n", pb.c_str());
    fprintf(f, "\n[Telemetry]\nadapter=%s state=%s receiving=%d rate=%.0f/s fields=0x%X\n", L.ai.type.c_str(), L.ai.state.c_str(),
            L.ai.receiving, L.ai.rateHz, L.ai.validMask);
    fprintf(f, "\n[Recent activity]\n");
    for (auto& [t, w] : c.log.items()) fprintf(f, "  %s\n", t.c_str());
    fclose(f);
    c.log.add("Diagnostic report saved");
    ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ---------- Settings ----------
void pageSettings(StudioContext& c, const Live& L) {
    (void)L;
    pageHeader("Settings");
    float W = ImGui::GetContentRegionAvail().x;
    float half = (W - 10) / 2;

    beginPanel("s1", ImVec2(half, 280), "OUTPUT TO GAMES (active profile)");
    int om = c.outputMode;
    bool omChanged = ImGui::RadioButton("Xbox controller", &om, 0);
    ImGui::SameLine(); omChanged |= ImGui::RadioButton("Keyboard", &om, 1);
    ImGui::SameLine(); omChanged |= ImGui::RadioButton("Both", &om, 2);
    if (omChanged) { c.outputMode = om; c.saveActive(); }
    bool inv = c.invertPitch, rs = c.rudderStick;
    if (ImGui::Checkbox("Invert pitch", &inv)) { c.invertPitch = inv; c.saveActive(); }
    if (ImGui::Checkbox("Rudder on right stick (off = LB/RB)", &rs)) { c.rudderStick = rs; c.saveActive(); }
    label("Sticks: steer/roll = left X, pitch = left Y, rudder = right X. Gas = RT, brake = LT.");
    endPanel();
    ImGui::SameLine();
    beginPanel("s2", ImVec2(half, 280), "APPLICATION");
    // Start with Windows: HKCU Run key for this user only.
    HKEY k;
    bool autostart = false;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ | KEY_WRITE, &k) == ERROR_SUCCESS) {
        autostart = RegQueryValueExW(k, L"VirtualSteering", nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
        if (ImGui::Checkbox("Start with Windows (in the tray)", &autostart)) {
            if (autostart) {
                wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
                std::wstring v = L"\"" + std::wstring(exe) + L"\" --tray";
                RegSetValueExW(k, L"VirtualSteering", 0, REG_SZ, reinterpret_cast<const BYTE*>(v.c_str()), static_cast<DWORD>((v.size() + 1) * 2));
            } else RegDeleteValueW(k, L"VirtualSteering");
        }
        RegCloseKey(k);
    }
    label("Closing the window keeps Virtual Steering running in the tray.");
    ImGui::Spacing();
    ImGui::Text("This PC: %s", c.host.c_str());
    for (auto& ip : *c.ips) { ImGui::SameLine(); ImGui::TextColored(col::blue, "%s", ip.c_str()); }
    if (ImGui::Button("Allow through Windows Firewall (Wi-Fi)")) allowFirewall();
    if (ImGui::Button("Open profiles folder")) ShellExecuteW(nullptr, L"open", c.profiles.folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (ImGui::Button("Save diagnostic report")) saveReport(c, L);
    ImGui::Spacing();
    label("ABOUT");
    ImGui::Text("Virtual Steering Studio 2.0  ·  protocol v2 (v1 compatible)");
    endPanel();

    if (c.outputMode != 0) {
        beginPanel("s3", ImVec2(W, ImGui::GetContentRegionAvail().y), "KEYBOARD KEYS");
        static int editMode = 0, binding = -1;
        static bool waitRelease = false;
        ImGui::RadioButton("Car keys", &editMode, 0); ImGui::SameLine();
        ImGui::RadioButton("Plane keys", &editMode, 1); ImGui::SameLine(0, 30);
        if (ImGui::SmallButton("Reset to defaults")) {
            std::lock_guard lock(c.keyMapMu);
            KeyMap d; d.setDefaults();
            for (int a = 0; a < kKeyActionCount; ++a) c.keyMap.vk[editMode][a] = d.vk[editMode][a];
            c.keyMap.save(c.ini);
            binding = -1;
        }
        label("Click a key box, then press the key. Analog inputs pulse the key (40% steer = held 40% of the time).");
        if (binding >= 0) {
            bool any = false; int pressed = 0;
            for (int vk = 0x08; vk <= 0xFE; ++vk)
                if (GetAsyncKeyState(vk) & 0x8000) { any = true; if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU && !pressed) pressed = vk; }
            if (waitRelease) { if (!any) waitRelease = false; }
            else if (pressed) {
                std::lock_guard lock(c.keyMapMu);
                c.keyMap.vk[editMode][binding] = static_cast<uint16_t>(pressed);
                c.keyMap.save(c.ini);
                binding = -1;
            }
        }
        if (ImGui::BeginTable("keys", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            for (int a = 0; a < kKeyActionCount; ++a) {
                if (a % 2 == 0) ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(actionName(editMode, a));
                ImGui::TableNextColumn();
                ImGui::PushID(a);
                uint16_t vk;
                { std::lock_guard lock(c.keyMapMu); vk = c.keyMap.vk[editMode][a]; }
                std::string lbl = binding == a ? "press a key..." : keyName(vk);
                if (ImGui::Button(lbl.c_str(), ImVec2(130, 0))) { binding = a; waitRelease = true; }
                ImGui::SameLine();
                if (ImGui::SmallButton("clear")) {
                    std::lock_guard lock(c.keyMapMu);
                    c.keyMap.vk[editMode][a] = 0;
                    c.keyMap.save(c.ini);
                    if (binding == a) binding = -1;
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        endPanel();
    }
}

} // namespace

void drawStudio(StudioContext& c) {
    g_big = c.fontBig; g_huge = c.fontHuge; g_small = c.fontSmall;
    Live L;
    L.s = c.state.snapshot();
    L.phone = c.hub.phone();
    L.act = c.hub.active();
    L.haveT = c.telemetry.latest(L.t, 1000);
    L.ai = c.telemetry.info();

    if (L.s.live && !g_wasLive) {
        g_connectedAt = std::chrono::steady_clock::now();
        c.log.add(std::string("Phone connected over ") + sourceName(L.s.source));
    } else if (!L.s.live && g_wasLive) c.log.add("Phone disconnected");
    g_wasLive = L.s.live;

    g_steer[g_histPos] = L.s.packet.steer / 32767.f;
    g_thr[g_histPos] = L.s.packet.throttle / 65535.f;
    g_brk[g_histPos] = L.s.packet.brake / 65535.f;
    g_rate[g_histPos] = static_cast<float>(L.s.packetsPerSec);
    g_ffb[g_histPos] = c.ffb.mixedLevel();
    g_histPos = (g_histPos + 1) % kHist;

    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("studio", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus);
    sidebar(c, L, io.DisplaySize.y);
    ImGui::SameLine(0, 0);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::bg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24, 20));
    ImGui::BeginChild("page", ImVec2(0, io.DisplaySize.y), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();   // nested cards stay transparent
    {   // ambient glow at the top of the page
        ImVec2 a = ImGui::GetWindowPos(); float w = ImGui::GetWindowWidth();
        ImGui::GetWindowDrawList()->AddRectFilledMultiColor(a, ImVec2(a.x + w, a.y + 220),
            IM_COL32(36, 120, 255, 16), IM_COL32(0, 213, 255, 22), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0));
    }
    switch (g_page) {
    case POverview: pageOverview(c, L); break;
    case PProfiles: pageProfiles(c, L); break;
    case PDiagnostics: pageDiagnostics(c, L); break;
    case PGames: pageGames(c, L); break;
    case PDashboard: pageDashboard(c, L); break;
    case PFeedback: pageFeedback(c, L); break;
    case PSettings: pageSettings(c, L); break;
    }
    ImGui::EndChild();
    ImGui::End();
}

} // namespace vs

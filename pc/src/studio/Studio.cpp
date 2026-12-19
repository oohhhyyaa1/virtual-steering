#include "studio/Studio.h"
#include "telemetry/SimConnectFlight.h"

#include <imgui_internal.h>

#include "Platform.h"
#include "analysis/Analyzer.h"
#include "MouseOut.h"
#include "Version.h"

#ifdef _WIN32
#include <windows.h>
#else
#include "linux/VkKeys.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace vs {

// ---------- palette (shared with the phone app) ----------
namespace col {
const ImVec4 bg(0.031f, 0.039f, 0.051f, 1);          // #080A0D
const ImVec4 bg2(0.063f, 0.075f, 0.098f, 1);         // #101319
const ImVec4 panel(0.078f, 0.094f, 0.122f, 1);       // #14181F
const ImVec4 raised(0.114f, 0.133f, 0.169f, 1);      // #1D222B
const ImVec4 blue(0.141f, 0.659f, 1.000f, 1);        // #24A8FF
const ImVec4 cyan(0.000f, 0.835f, 1.000f, 1);        // #00D5FF
const ImVec4 green(0.486f, 1.000f, 0.420f, 1);       // #7CFF6B
const ImVec4 orange(1.000f, 0.667f, 0.212f, 1);      // #FFAA36
const ImVec4 red(1.000f, 0.255f, 0.294f, 1);         // #FF414B
const ImVec4 text(0.949f, 0.965f, 0.988f, 1);        // #F2F6FC
const ImVec4 dim(0.510f, 0.565f, 0.643f, 1);         // #8290A4
const ImVec4 border(1.f, 1.f, 1.f, 0.16f);
const ImVec4 accent(0.050f, 0.620f, 0.450f, 1);           // primary buttons, switches, selection
} // namespace col
static ImVec4 mix(const ImVec4& c, float k) { return ImVec4(std::min(1.f, c.x * k), std::min(1.f, c.y * k), std::min(1.f, c.z * k), c.w); }

static ImU32 u32(const ImVec4& v, float a = 1.f) { return ImGui::GetColorU32(ImVec4(v.x, v.y, v.z, v.w * a)); }

void applyStudioTheme() {
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 0; st.ChildRounding = 0; st.FrameRounding = 0; st.GrabRounding = 0; st.PopupRounding = 0;
    st.ScrollbarRounding = 0; st.TabRounding = 0;
    st.WindowPadding = ImVec2(0, 0); st.FramePadding = ImVec2(14, 8); st.ItemSpacing = ImVec2(12, 10);
    st.ItemInnerSpacing = ImVec2(8, 6); st.CellPadding = ImVec2(10, 6);
    st.ChildBorderSize = 1; st.FrameBorderSize = 1; st.ScrollbarSize = 8; st.GrabMinSize = 12;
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
    c[ImGuiCol_ButtonHovered] = ImVec4(col::raised.x + col::accent.x * 0.2f, col::raised.y + col::accent.y * 0.2f, col::raised.z + col::accent.z * 0.2f, 1);
    c[ImGuiCol_ButtonActive] = mix(col::accent, 0.9f);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(1, 1, 1, 0.10f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1, 1, 1, 0.18f);
    c[ImGuiCol_ScrollbarGrabActive] = ImVec4(1, 1, 1, 0.25f);
    c[ImGuiCol_Header] = ImVec4(col::accent.x, col::accent.y, col::accent.z, 0.28f);
    c[ImGuiCol_HeaderHovered] = ImVec4(col::accent.x, col::accent.y, col::accent.z, 0.12f);
    c[ImGuiCol_HeaderActive] = ImVec4(col::accent.x, col::accent.y, col::accent.z, 0.36f);
    c[ImGuiCol_CheckMark] = mix(col::accent, 1.16f);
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

enum Page { POverview, PProfiles, PDiagnostics, PGames, PDashboard, PFeedback, PSettings, PSessions, PAnalyzer, PCount };   // new pages go at the end: setStudioPage numbers stay stable
const char* kPageNames[] = {"Overview", "Profiles", "Diagnostics", "Game Integrations", "Dashboard", "Force Feedback", "Settings", "Sessions", "Analyzer"};
int g_page = POverview;
std::filesystem::path g_analyzeRequest;   // set by the Sessions page or studioAnalyze(): open this recording

// History for diagnostics graphs (sampled every frame, ~60 Hz).
constexpr int kHist = 240;
float g_steer[kHist], g_thr[kHist], g_brk[kHist], g_rate[kHist], g_ffb[kHist];
int g_histPos = 0;

auto g_connectedAt = std::chrono::steady_clock::now();
bool g_wasLive = false;

ImFont* g_big = nullptr; ImFont* g_huge = nullptr; ImFont* g_small = nullptr; ImFont* g_title = nullptr;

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

// Card: flat fill, square hairline border with a lit top edge.
bool beginPanel(const char* id, ImVec2 size, const char* title = nullptr) {
    ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + size.x, a.y + size.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = 0;
    dl->AddRectFilled(a, b, u32(col::panel), r);
    dl->AddRect(a, b, u32(col::border), r, 0, 1.f);
    dl->AddLine(ImVec2(a.x + r, a.y + 0.5f), ImVec2(b.x - r, a.y + 0.5f), IM_COL32(150, 190, 240, 40), 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    bool open = ImGui::BeginChild(id, size, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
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
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), u32(col::raised), 0);
    if (centered) {
        float mid = p.x + w / 2, x2 = mid + v * w / 2;
        dl->AddRectFilled(ImVec2(std::min(mid, x2), p.y), ImVec2(std::max(mid, x2), p.y + h), u32(c), 0);
        dl->AddLine(ImVec2(mid, p.y - 2), ImVec2(mid, p.y + h + 2), u32(col::text, 0.6f), 1.5f);
    } else {
        if (v > 0.003f) dl->AddRectFilled(p, ImVec2(p.x + w * std::clamp(v, 0.f, 1.f), p.y + h), u32(c), 0);
    }
    ImGui::Dummy(ImVec2(w, h));
}

void vbar(const char* name, float v, const ImVec4& c, float w, float h) {
    ImGui::BeginGroup();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), u32(col::raised), 0);
    float top = p.y + h * (1 - std::clamp(v, 0.f, 1.f));
    dl->AddRectFilledMultiColor(ImVec2(p.x, top), ImVec2(p.x + w, p.y + h), u32(c), u32(c), u32(c, 0.35f), u32(c, 0.35f));
    if (v > 0.005f) dl->AddLine(ImVec2(p.x, top), ImVec2(p.x + w, top), u32(col::text), 0);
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
    dl->AddLine(ImVec2(c.x, c.y - radius - 8), ImVec2(c.x, c.y - radius + 8), u32(col::text, 0.7f), 0);
    char b[16]; snprintf(b, sizeof b, "%+d%%", static_cast<int>(std::round(v * 100)));
    if (g_big) ImGui::PushFont(g_big);
    ImVec2 ts = ImGui::CalcTextSize(b);
    dl->AddText(ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), u32(v >= 0 ? col::green : col::blue), b);
    if (g_big) ImGui::PopFont();
    ImGui::Dummy(ImVec2(radius * 2 + 12, radius * 2 + 12));
}

void buttonLamps(uint32_t buttons, int cols = 7) {
    static const struct { const char* n; uint32_t b; } lamps[] = {
        {"A", BtnA}, {"B", BtnB}, {"X", BtnX}, {"Y", BtnY}, {"LB", BtnLB}, {"RB", BtnRB}, {"BACK", BtnBack},
        {"START", BtnStart}, {"UP", BtnDUp}, {"DOWN", BtnDDown}, {"LEFT", BtnDLeft}, {"RIGHT", BtnDRight}, {"LS", BtnLThumb}, {"RS", BtnRThumb}};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < 14; ++i) {
        if (i % cols) ImGui::SameLine();
        ImVec2 p = ImGui::GetCursorScreenPos();
        bool on = buttons & lamps[i].b;
        ImVec2 q(p.x + 50, p.y + 30);
        dl->AddRectFilled(p, q, u32(on ? col::blue : col::raised, on ? 0.9f : 1.f), 0);
        if (on) dl->AddRect(p, q, u32(col::cyan), 0, 0, 1.5f);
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

// ---------- premium widgets (dark dashboard style) ----------
// Square switch; same signature as ImGui::Checkbox.
bool toggle(const char* lbl, bool* v) {
    ImGui::PushID(lbl);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 22, w = 40;
    bool changed = ImGui::InvisibleButton("##t", ImVec2(w, h));
    if (changed) *v = !*v;
    ImGuiStorage* st = ImGui::GetStateStorage();
    ImGuiID id = ImGui::GetID("anim");
    float t = st->GetFloat(id, *v ? 1.f : 0.f);
    t += ((*v ? 1.f : 0.f) - t) * std::min(1.f, ImGui::GetIO().DeltaTime * 14.f);
    st->SetFloat(id, t);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 on = mix(col::accent, 1.16f); ImVec4 off = mix(col::raised, 1.7f);
    ImVec4 bg(off.x + (on.x - off.x) * t, off.y + (on.y - off.y) * t, off.z + (on.z - off.z) * t, 1);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), u32(bg), 0);
    float kx = p.x + h / 2 + t * (w - h);
    dl->AddRectFilled(ImVec2(kx - h / 2 + 3, p.y + 3), ImVec2(kx + h / 2 - 3, p.y + h - 3), IM_COL32(255, 255, 255, 255));
    const char* end = ImGui::FindRenderedTextEnd(lbl);
    if (end != lbl) {
        ImGui::SameLine(0, 10);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (h - ImGui::GetTextLineHeight()) / 2);
        ImGui::TextUnformatted(lbl, end);
    }
    ImGui::PopID();
    return changed;
}

// Card title in semibold, optional dim subtitle.
void cardTitle(const char* title, const char* sub = nullptr) {
    if (g_title) ImGui::PushFont(g_title);
    ImGui::TextUnformatted(title);
    if (g_title) ImGui::PopFont();
    if (sub) label(sub);
}

// Status line: colored dot + text, like "Optimal".
void statusLine(const ImVec4& c, const char* text, const char* sub = nullptr) {
    dot(c, 5);
    ImGui::BeginGroup();
    ImGui::TextColored(col::text, "%s", text);
    if (sub) label(sub);
    ImGui::EndGroup();
}

// Pill button with a chevron.
bool pillButton(const char* lbl, float w = 0) {
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16, 9));
    ImVec2 ts = ImGui::CalcTextSize(lbl, nullptr, true);
    float bw = w > 0 ? w : ts.x + 32 + 18;
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(w > 0 ? 0.5f : 0.f, 0.5f));
    bool r = ImGui::Button(lbl, ImVec2(bw, 0));
    ImGui::PopStyleVar(3);
    ImVec2 mx = ImGui::GetItemRectMax(), mn = ImGui::GetItemRectMin();
    float cx = mx.x - 18, cy = (mn.y + mx.y) / 2;
    ImGui::GetWindowDrawList()->AddPolyline(std::array<ImVec2, 3>{ImVec2(cx - 3, cy - 5), ImVec2(cx + 2, cy), ImVec2(cx - 3, cy + 5)}.data(),
                                            3, u32(col::text, 0.8f), 0, 1.6f);
    return r;
}

// Ring gauge: 270 deg track, value arc with a soft glow, centered value text.
void ringGauge(ImVec2 c, float r, float frac, const ImVec4& color, const char* value, const char* unit) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float a0 = IM_PI * 0.75f, a1 = IM_PI * 2.25f;
    dl->PathArcTo(c, r, a0, a1, 48); dl->PathStroke(IM_COL32(255, 255, 255, 22), 0, 6);
    frac = std::clamp(frac, 0.f, 1.f);
    if (frac > 0.005f) {
        float ae = a0 + (a1 - a0) * frac;
        dl->PathArcTo(c, r, a0, ae, 48); dl->PathStroke(u32(color, 0.18f), 0, 12);
        dl->PathArcTo(c, r, a0, ae, 48); dl->PathStroke(u32(color), 0, 5);
        dl->AddCircleFilled(ImVec2(c.x + std::cos(ae) * r, c.y + std::sin(ae) * r), 3.5f, IM_COL32(255, 255, 255, 230));
    }
    if (g_title) ImGui::PushFont(g_title);
    ImVec2 vs = ImGui::CalcTextSize(value);
    dl->AddText(ImVec2(c.x - vs.x / 2, c.y - vs.y / 2 - 6), u32(col::text), value);
    if (g_title) ImGui::PopFont();
    if (g_small) ImGui::PushFont(g_small);
    ImVec2 us = ImGui::CalcTextSize(unit);
    dl->AddText(ImVec2(c.x - us.x / 2, c.y + vs.y / 2 - 6), u32(col::dim), unit);
    if (g_small) ImGui::PopFont();
}

// "Utilization 87%" style bar row.
void meterRow(const char* name, float v, const ImVec4& c) {
    float w = ImGui::GetContentRegionAvail().x;
    char pct[16]; snprintf(pct, sizeof pct, "%d%%", int(std::round(std::clamp(v, 0.f, 1.f) * 100)));
    label(name); ImGui::SameLine(w - ImGui::CalcTextSize(pct).x);
    ImGui::TextColored(col::text, "%s", pct);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + 4), IM_COL32(255, 255, 255, 25), 0);
    dl->AddRectFilled(p, ImVec2(p.x + w * std::clamp(v, 0.f, 1.f), p.y + 4), u32(c), 0);
    ImGui::Dummy(ImVec2(w, 10));
}

// Decorative wireframe: nested rotated squares fading out (hero card art).
void wireArt(ImVec2 c, float size, float t) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < 14; ++i) {
        float a = t * 0.15f + i * 0.11f, s = size * (0.35f + i * 0.05f);
        ImVec2 pts[4];
        for (int k = 0; k < 4; ++k) pts[k] = ImVec2(c.x + std::cos(a + k * IM_PI / 2) * s, c.y + std::sin(a + k * IM_PI / 2) * s);
        int alpha = 10 + (14 - i) * 3;
        dl->AddPolyline(pts, 4, IM_COL32(120, 110, 255, alpha), ImDrawFlags_Closed, 1.f);
    }
}

// Slim slider: thin track, glowing fill, round knob, value text at the right. Same use as ImGui::SliderFloat.
bool slider(const char* lbl, float* v, float mn, float mx, const char* fmt = "%.2f") {
    ImGui::PushID(lbl);
    char txt[64]; snprintf(txt, sizeof txt, fmt, *v);
    float w = ImGui::CalcItemWidth();
    float tw = ImGui::CalcTextSize(txt).x + 14;
    float trackW = std::max(60.f, w - tw);
    float h = ImGui::GetFrameHeight();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##sl", ImVec2(trackW, h));
    bool changed = false;
    if (ImGui::IsItemActive()) {
        float f = std::clamp((ImGui::GetIO().MousePos.x - p.x - 8) / (trackW - 16), 0.f, 1.f);
        float nv = mn + f * (mx - mn);
        if (nv != *v) { *v = nv; changed = true; }
    }
    bool hot = ImGui::IsItemActive() || ImGui::IsItemHovered();
    float f = std::clamp((*v - mn) / (mx - mn), 0.f, 1.f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cy = p.y + h / 2, x0 = p.x + 8, x1 = p.x + trackW - 8, kx = x0 + (x1 - x0) * f;
    dl->AddRectFilled(ImVec2(x0, cy - 2), ImVec2(x1, cy + 2), IM_COL32(255, 255, 255, 28), 0);
    dl->AddRectFilledMultiColor(ImVec2(x0, cy - 2), ImVec2(kx, cy + 2), u32(col::blue), u32(col::cyan), u32(col::cyan), u32(col::blue));
    if (hot) dl->AddRectFilled(ImVec2(kx - 10, cy - 12), ImVec2(kx + 10, cy + 12), u32(col::cyan, 0.18f));
    dl->AddRectFilled(ImVec2(kx - 5, cy - 8), ImVec2(kx + 5, cy + 8), IM_COL32(255, 255, 255, 255));
    dl->AddRect(ImVec2(kx - 5, cy - 8), ImVec2(kx + 5, cy + 8), u32(col::cyan), 0, 0, 1.5f);
    ImGui::SameLine(0, 6);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(col::text, "%s", txt);
    const char* end = ImGui::FindRenderedTextEnd(lbl);
    if (end != lbl) { ImGui::SameLine(0, 12); ImGui::TextUnformatted(lbl, end); }
    ImGui::PopID();
    return changed;
}

// ---------- sidebar ----------
void sidebar(StudioContext& c, const Live& L, float h) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::bg2);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 18));
    ImGui::BeginChild("side", ImVec2(230, h), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    // wordmark
    ImDrawList* dl = ImGui::GetWindowDrawList();
    {
        if (g_title) ImGui::PushFont(g_title);
        ImGui::TextColored(col::text, "VIRTUAL STEERING");
        if (g_title) ImGui::PopFont();
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (g_small) ImGui::PushFont(g_small);
        ImVec2 ts = ImGui::CalcTextSize("STUDIO " VS_VERSION);
        dl->AddRectFilled(p, ImVec2(p.x + ts.x + 14, p.y + ts.y + 6), u32(col::cyan, 0.12f), 0);
        dl->AddText(ImVec2(p.x + 7, p.y + 3), u32(col::cyan), "STUDIO " VS_VERSION);
        if (g_small) ImGui::PopFont();
        ImGui::Dummy(ImVec2(ts.x + 14, ts.y + 6));
    }
    ImGui::Dummy(ImVec2(0, 14));
    label("MAIN");
    ImGui::Dummy(ImVec2(0, 2));

    // Selection pill glides to the chosen page (eased each frame).
    static float pillY = -1;
    const float rowH = 36, gap = 4;
    ImVec2 top = ImGui::GetCursorScreenPos();
    float targetY = top.y + g_page * (rowH + gap);
    if (pillY < 0) pillY = targetY;
    pillY += (targetY - pillY) * std::min(1.f, ImGui::GetIO().DeltaTime * 16.f);
    float sw = ImGui::GetContentRegionAvail().x;
    dl->AddRectFilled(ImVec2(top.x - 4, pillY), ImVec2(top.x + sw + 4, pillY + rowH), u32(col::accent, 0.16f), 0);
    dl->AddRect(ImVec2(top.x - 4, pillY), ImVec2(top.x + sw + 4, pillY + rowH), u32(col::accent, 0.65f), 0, 0, 1.f);
    for (int i = 0; i < PCount; ++i) {
        bool sel = g_page == i;
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, sel ? col::text : col::dim);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0);
        ImGui::SetCursorScreenPos(ImVec2(top.x + 10, top.y + i * (rowH + gap)));
        if (ImGui::Selectable(kPageNames[i], sel, 0, ImVec2(sw - 10, rowH))) g_page = i;
        if (ImGui::IsItemHovered() && !sel) {
            float y = top.y + i * (rowH + gap);
            dl->AddRectFilled(ImVec2(top.x - 4, y), ImVec2(top.x + sw + 4, y + rowH), IM_COL32(255, 255, 255, 10), 0);
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);
    }

    // connection + help card
    ImGui::SetCursorPosY(h - 232);
    if (L.s.live) {
        statusLine(col::green, "Phone connected",
                   (std::string(sourceName(L.s.source)) + (L.phone.pingMs >= 0 ? "  ·  " + std::to_string(L.phone.pingMs) + " ms" : "")).c_str());
    } else statusLine(col::dim, "Waiting for phone", "Open the app and tap Connect");
    ImGui::Dummy(ImVec2(0, 10));
    {
        ImVec2 a = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        ImVec2 b(a.x + w, a.y + 128);
        dl->AddRectFilled(a, b, u32(col::panel), 0);
        dl->AddRect(a, b, u32(col::accent, 0.4f), 0, 0, 1.f);
        ImGui::SetCursorScreenPos(ImVec2(a.x + 14, a.y + 12));
        ImGui::BeginGroup();
        ImGui::TextColored(col::text, "Need help?");
        label("Setup steps and live checks");
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::PushStyleColor(ImGuiCol_Button, col::accent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, mix(col::accent, 1.16f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, mix(col::accent, 0.84f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 9));
        if (ImGui::Button("Open diagnostics", ImVec2(w - 28, 0))) g_page = PDiagnostics;
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(3);
        ImGui::EndGroup();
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
    beginPanel("start", ImVec2(W, h));
    cardTitle("Get started", "3 steps, about 2 minutes");
    ImGui::Dummy(ImVec2(0, 8));
    float cw = (W - 32 - 2 * 16) / 3;
    auto column = [&](const char* id, int n, bool done, const char* title, auto body) {
        ImGui::BeginChild(id, ImVec2(cw, h - 90));   // scrolls on short screens
        stepBadge(n, done);
        ImGui::BeginGroup();
        ImGui::TextUnformatted(title);
        if (done) ImGui::TextColored(col::green, "Done");
        ImGui::EndGroup();
        ImGui::Spacing();
        ImGui::PushTextWrapPos(cw - 12);
        body();
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
    };
    column("st1", 1, c.padOk, platform::kWindows ? "Controller driver" : "Virtual controller", [&] {
        if (c.padOk) label(platform::kWindows ? "ViGEmBus is installed. Games will see an Xbox 360 controller." : "Games will see an Xbox 360 controller. No driver needed.");
        else if (!platform::kWindows) {
            ImGui::TextWrapped("%s", c.padError.c_str());
            label("See the Linux section of the README, then restart this app.");
        } else {
            ImGui::TextWrapped("Games need the free ViGEmBus driver to see your phone as a controller.");
            if (ImGui::Button("Download ViGEmBus")) platform::openUrl("https://github.com/nefarius/ViGEmBus/releases");
            label("Install it, then restart this app.");
        }
    });
    ImGui::SameLine(0, 16);
    column("st2", 2, false, "Get the phone app", [&] {
        ImGui::TextWrapped("Install VirtualSteering.apk on your Android phone (Android 8 or newer).");
        if (ImGui::Button("Open download page")) platform::openUrl("https://github.com/oohhhyyaa1/virtual-steering/releases/latest");
        label("If Android asks, allow installing apps from your browser.");
    });
    ImGui::SameLine(0, 16);
    column("st3", 3, false, "Connect", [&] {
        ImGui::TextColored(col::blue, "Wi-Fi (easiest)"); 
        ImGui::TextWrapped("Same Wi-Fi as this PC, open the phone app and tap Find my PC. It connects by itself.");
        if (!c.ips->empty()) { label("This PC's address:"); ImGui::TextColored(col::text, "%s", c.ips->front().c_str()); }
        if (ImGui::SmallButton("Allow through firewall")) platform::allowFirewall();
        ImGui::Spacing();
        ImGui::TextColored(col::blue, "USB / Bluetooth");
        label(platform::kWindows ? "USB: turn on USB debugging, plug in, tap USB. Bluetooth: pair the phone in Windows first."
                                 : "USB: install adb, turn on USB debugging, plug in, tap USB. Bluetooth: pair the phone with this PC first.");
        if (platform::kWindows) {
            label("USB needs Google's platform-tools (adb), which is not included: unzip it so the folder named platform-tools sits next to this app. The app notices it within a few seconds.");
            if (ImGui::SmallButton("Get adb (Google's download page)")) platform::openUrl("https://developer.android.com/tools/releases/platform-tools");
        }
        if (ImGui::SmallButton("Open Bluetooth settings")) platform::openBluetoothSettings();
    });
    endPanel();
}

// One line in the empty corner of the Home page: a new version, or else a friendly ask for a star on GitHub.
// Never a pop-up. "Later" lasts until the app restarts, an answer to the star note lasts for good.
void homeNote(StudioContext& c) {
    static const std::filesystem::path seen = platform::configDir() / "star-note-done";
    static bool star = [] { std::error_code ec; return !std::filesystem::exists(seen, ec); }();
    static bool later = false;
    const std::string version = later ? "" : c.update.available();
    if (version.empty() && !star) return;
    const bool isUpdate = !version.empty();
    const std::string text = isUpdate ? "Version " + version + " is out." : "Enjoying it? A star on GitHub would be great.";
    const char* yes = isUpdate ? "Get it" : "Star on GitHub";
    const char* no = isUpdate ? "Later" : "No thanks";
    const ImVec2 back = ImGui::GetCursorPos();
    const float bw1 = ImGui::CalcTextSize(yes).x + 24, bw2 = ImGui::CalcTextSize(no).x + 24;
    const float w = ImGui::CalcTextSize(text.c_str()).x + bw1 + bw2 + 24;
    ImGui::SetCursorPos(ImVec2(back.x + ImGui::GetContentRegionAvail().x - w, back.y + 18));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(isUpdate ? col::text : col::dim, "%s", text.c_str());
    ImGui::SameLine(0, 16);
    if (isUpdate) ImGui::PushStyleColor(ImGuiCol_Button, col::accent);
    const bool a = ImGui::Button(yes, ImVec2(bw1, 0));
    if (isUpdate) ImGui::PopStyleColor();
    ImGui::SameLine(0, 8);
    const bool b = ImGui::Button(no, ImVec2(bw2, 0));
    ImGui::SetCursorPos(back);
    if (a) platform::openUrl(isUpdate ? UpdateCheck::kReleasePage : "https://github.com/oohhhyyaa1/virtual-steering");
    if (a || b) {
        if (isUpdate) later = true;
        else { star = false; std::ofstream(seen) << "1"; }
    }
}

void pageOverview(StudioContext& c, const Live& L) {
    homeNote(c);
    label("VIRTUAL STEERING STUDIO");
    if (g_big) ImGui::PushFont(g_big);
    ImGui::TextUnformatted("Home");
    if (g_big) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 6));
    float W = ImGui::GetContentRegionAvail().x;
    const float gap = 14, rowH = 250;
    float heroW = std::floor(W * 0.36f), rest = W - heroW - gap, cw = (rest - gap) / 2, ch = (rowH - gap) / 2;
    bool live = L.s.live;
    std::string game = c.detector.detectedExe().empty() ? "" : L.act.name;

    // hero
    ImVec2 heroPos = ImGui::GetCursorScreenPos();
    beginPanel("hero", ImVec2(heroW, rowH));
    wireArt(ImVec2(heroPos.x + heroW * 0.80f, heroPos.y + rowH * 0.46f), rowH * 0.42f, (float)ImGui::GetTime());
    label(live ? "You're connected" : "Welcome back");
    if (g_big) ImGui::PushFont(g_big);
    ImGui::TextUnformatted(live ? "Ready to drive" : "Let's connect");
    if (g_big) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 6));
    statusLine(c.padOk ? col::green : col::red, platform::kWindows ? "Controller driver" : "Virtual controller",
               c.padOk ? "Xbox 360 pad active" : platform::kWindows ? "ViGEmBus missing" : "No access to uinput");
    statusLine(live ? col::green : col::orange, "Phone", live ? sourceName(L.s.source) : "Not connected yet");
    statusLine(game.empty() ? col::dim : col::green, "Game", game.empty() ? "None detected" : game.c_str());
    ImGui::SetCursorPos(ImVec2(heroW - 150, rowH - 54));
    if (pillButton(live ? "Diagnostics" : "Setup help", 0)) g_page = live ? PDiagnostics : PSettings;
    endPanel();
    ImGui::SameLine(0, gap);

    ImGui::BeginGroup();
    char buf[32];
    // latency
    ImVec2 q = ImGui::GetCursorScreenPos();
    beginPanel("lat", ImVec2(cw, ch));
    cardTitle("Latency", live ? sourceName(L.s.source) : "No phone");
    ImGui::Dummy(ImVec2(0, 2));
    bool pingOk = L.phone.pingMs >= 0 && L.phone.pingMs < 40;
    statusLine(!live ? col::dim : pingOk ? col::green : col::orange, !live ? "Idle" : pingOk ? "Optimal" : "High");
    snprintf(buf, sizeof buf, "%d", live && L.phone.pingMs >= 0 ? L.phone.pingMs : 0);
    ringGauge(ImVec2(q.x + cw - 64, q.y + ch / 2 + 4), 40, live && L.phone.pingMs >= 0 ? L.phone.pingMs / 100.f : 0, pingOk ? col::cyan : col::orange, live ? buf : "-", "ms");
    endPanel();
    ImGui::SameLine(0, gap);
    q = ImGui::GetCursorScreenPos();
    beginPanel("rate", ImVec2(cw, ch));
    cardTitle("Input rate", "Updates from the phone");
    ImGui::Dummy(ImVec2(0, 2));
    statusLine(!live ? col::dim : L.s.packetsPerSec > 60 ? col::green : col::orange, !live ? "Idle" : L.s.packetsPerSec > 60 ? "Smooth" : "Low");
    snprintf(buf, sizeof buf, "%.0f", live ? L.s.packetsPerSec : 0.0);
    ringGauge(ImVec2(q.x + cw - 64, q.y + ch / 2 + 4), 40, live ? (float)L.s.packetsPerSec / 240.f : 0, col::cyan, live ? buf : "-", "Hz");
    endPanel();

    const Packet& pk = L.s.packet;
    beginPanel("steer2", ImVec2(cw, ch));
    cardTitle(pk.mode == 1 ? "Yoke" : pk.mode == 2 ? "Move" : "Steering");
    ImGui::Dummy(ImVec2(0, 14));
    {
        float sv = live ? pk.steer / 32767.f : 0;
        char sb[16]; snprintf(sb, sizeof sb, "%+d%%", int(std::round(sv * 100)));
        float w = ImGui::GetContentRegionAvail().x;
        label("Left"); ImGui::SameLine(w / 2 - ImGui::CalcTextSize(sb).x / 2); ImGui::TextColored(col::text, "%s", sb);
        ImGui::SameLine(w - ImGui::CalcTextSize("Right").x); label("Right");
        hbar(sv, col::cyan, w, 6, true);
    }
    endPanel();
    ImGui::SameLine(0, gap);
    beginPanel("ped2", ImVec2(cw, ch));
    cardTitle(pk.mode == 2 ? "Triggers" : "Pedals");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12, 5));
    meterRow(pk.mode == 1 ? "Throttle" : pk.mode == 2 ? "Fire" : "Gas", live ? pk.throttle / 65535.f : 0, col::green);
    meterRow(pk.mode == 2 ? "Aim (ADS)" : "Brake", live ? pk.brake / 65535.f : 0, col::red);
    ImGui::PopStyleVar();
    endPanel();
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, gap - 10));

    float H = std::max(200.f, ImGui::GetContentRegionAvail().y - 4);
    float leftW = std::floor(W * 0.64f), rightW = W - leftW - gap;
    if (!live) getStarted(c, leftW, H);
    else {
        beginPanel("liveIn", ImVec2(leftW, H));
        cardTitle("Live input", "What the game receives right now");
        ImGui::Dummy(ImVec2(0, 6));
        ImGui::BeginGroup(); steerGauge(pk.steer / 32767.f, 78); ImGui::EndGroup();
        ImGui::SameLine(0, 40);
        vbar(pk.mode == 1 ? "THROTTLE" : pk.mode == 2 ? "FIRE" : "GAS", pk.throttle / 65535.f, col::green, 46, 150);
        ImGui::SameLine(0, 24);
        vbar(pk.mode == 2 ? "AIM" : "BRAKE", pk.brake / 65535.f, col::red, 46, 150);
        ImGui::SameLine(0, 32);
        ImGui::BeginGroup();
        sectionTitle("BUTTONS");
        buttonLamps(pk.buttons, 3);
        ImGui::EndGroup();
        ImGui::Dummy(ImVec2(0, 10));
        meterRow("Rumble sent to phone", c.ffb.mixedLevel(), ImVec4(0.55f, 0.45f, 1, 1));
        endPanel();
    }
    ImGui::SameLine(0, gap);
    beginPanel("session", ImVec2(rightW, H));
    cardTitle("Session", nullptr);
    ImGui::Dummy(ImVec2(0, 4));
    sectionTitle("PROFILE");
    ImGui::Text("%s", L.act.name.c_str()); ImGui::SameLine(); label(c.detector.pinned().empty() ? "auto" : "manual");
    sectionTitle("PROTOCOL");
    ImGui::Text("%s", !live ? "-" : L.phone.v2 ? ("v2 (app " + L.phone.appVersion + ")").c_str() : "v1 (older app)");
    sectionTitle("TELEMETRY");
    statusLine(L.ai.receiving ? col::green : (L.ai.type == "none" ? col::dim : col::orange), adapterDisplayName(L.ai.type), L.ai.state.c_str());
    sectionTitle("RECENT ACTIVITY");
    int n = 0;
    for (auto& [text, when] : c.log.items()) {
        if (++n > 3 || ImGui::GetCursorPosY() + ImGui::GetTextLineHeightWithSpacing() > H - 66) break;
        std::time_t tt = std::chrono::system_clock::to_time_t(when);
        std::tm tm = platform::localTime(tt);
        char tb[16]; strftime(tb, sizeof tb, "%H:%M", &tm);
        ImGui::TextColored(col::dim, "%s", tb); ImGui::SameLine(); ImGui::TextUnformatted(text.c_str());
    }
    float bw2 = (ImGui::GetContentRegionAvail().x - 10) / 2;
    ImGui::SetCursorPosY(H - 58);
    if (pillButton("Test rumble", bw2)) c.ffb.test(FxCollision);
    ImGui::SameLine(0, 10);
    if (pillButton("Games", bw2)) g_page = PGames;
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
        const char* kind = p.id == "general" ? "Universal controller" : p.mode == 1 ? "Flight" : p.mode == 2 ? "Shooter" : p.id.rfind("custom-", 0) == 0 ? "Custom" : "Racing";
        if (g_small) ImGui::PushFont(g_small);
        dl->AddText(ImVec2(q.x + 8, q.y + 25), u32(col::dim), kind);
        float x = q.x + ImGui::GetContentRegionAvail().x - 6;
        auto badge = [&](const char* t, const ImVec4& cc) {
            ImVec2 ts = ImGui::CalcTextSize(t);
            x -= ts.x + 12;
            dl->AddRectFilled(ImVec2(x, q.y + 14), ImVec2(x + ts.x + 10, q.y + 32), u32(cc, 0.18f), 0);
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
        changed |= toggle("Switch to this profile automatically", &pr.detect);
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
    int mode = pr.mode >= 0 && pr.mode <= 2 ? pr.mode : 3;
    ImGui::SetNextItemWidth(200);
    if (ImGui::Combo("Phone mode", &mode, "Car\0Plane\0Shooter\0Keep what the phone uses\0")) { pr.mode = mode == 3 ? 255 : mode; changed = true; }
    ImGui::SetNextItemWidth(200);
    changed |= ImGui::Combo("Output", &pr.outputMode, "Xbox controller\0Keyboard\0Both\0");
    changed |= toggle("Invert pitch", &pr.invertPitch);
    ImGui::SameLine(); changed |= toggle("Rudder on right stick (off = LB/RB)", &pr.rudderOnRightStick);
    sectionTitle("MOUSE (SHOOTER MODE)");
    changed |= toggle("Mouse output: aim moves the mouse, fire = left button, aim down sights = right button", &pr.mouse.enabled);
    if (pr.mouse.enabled) {
        MouseSettings& m = pr.mouse;
        ImGui::SetNextItemWidth(360); changed |= slider("Horizontal speed (pixels/s at full swipe)", &m.speedX, 100, 6000, "%.0f");
        ImGui::SetNextItemWidth(360); changed |= slider("Vertical speed (pixels/s at full swipe)", &m.speedY, 100, 6000, "%.0f");
        changed |= toggle("Invert vertical", &m.invertY);
        ImGui::SetNextItemWidth(360); changed |= slider("Dead zone", &m.deadzone, 0, 0.3f, "%.2f");
        ImGui::SetNextItemWidth(360); changed |= slider("Response curve (1 = linear, higher = finer near the centre)", &m.curve, 0.5f, 3.f, "%.2f");
        ImGui::SetNextItemWidth(360); changed |= slider("Acceleration (extra speed at full swipe)", &m.accel, 0, 3.f, "%.2f");
        ImGui::SetNextItemWidth(360); changed |= slider("Smoothing (ms, 0 = off)", &m.smoothingMs, 0, 200.f, "%.0f");
        ImGui::SetNextItemWidth(360); changed |= slider("Maximum speed (pixels/s)", &m.maxRate, 500, 20000.f, "%.0f");
        static const char* const labels[3] = {"Middle button", "Side button 1", "Side button 2"};
        for (int i = 0; i < 3; ++i) {
            int cur = 0;
            for (int b = 0; b < kXboxButtonCount; ++b) if (m.extra[i] == (1u << b)) cur = b + 1;
            ImGui::SetNextItemWidth(160);
            if (ImGui::BeginCombo(labels[i], cur ? kXboxButtonNames[cur - 1] : "none")) {
                if (ImGui::Selectable("none", cur == 0)) { m.extra[i] = 0; changed = true; }
                for (int b = 0; b < kXboxButtonCount; ++b) if (ImGui::Selectable(kXboxButtonNames[b], cur == b + 1)) { m.extra[i] = 1u << b; changed = true; }
                ImGui::EndCombo();
            }
        }
        label("Uses the phone's shooter aim as it is (its own curve and smoothing apply first). Choose Keyboard or Both above if the game should not also see a controller.");
        label("Injected mouse input does not work in every game: some ignore it, and anti-cheat may block it. A game run as administrator needs this app run as administrator too.");
    }
    sectionTitle("GAME TELEMETRY");
    int at = pr.adapterType == "ac_shm" ? 1 : pr.adapterType == "outgauge" ? 2 : pr.adapterType == "forza" ? 3 : pr.adapterType == "scs" ? 4 : pr.adapterType == "acc_shm" ? 5 : pr.adapterType == "iracing" ? 6 : pr.adapterType == "simconnect" ? 7 : 0;
    ImGui::SetNextItemWidth(260);
    if (ImGui::Combo("Adapter", &at, "None\0Assetto Corsa shared memory\0OutGauge UDP (BeamNG, LFS)\0Forza Data Out UDP\0SCS plugin (ETS2 / ATS)\0Assetto Corsa Competizione shared memory\0iRacing telemetry\0Microsoft Flight Simulator (SimConnect)\0")) {
        static const char* t[] = {"none", "ac_shm", "outgauge", "forza", "scs", "acc_shm", "iracing", "simconnect"};
        pr.adapterType = t[at]; changed = true;
    }
    if (at == 2 || at == 3) {
        ImGui::SetNextItemWidth(120);
        if (ImGui::InputInt("UDP port (0 = default)", &pr.adapterPort)) {
            pr.adapterPort = std::clamp(pr.adapterPort, 0, 65535);
            changed = true;
        }
    }
    changed |= toggle("Telemetry enabled", &pr.adapterEnabled);
    if (pr.adapterType == "ac_shm")
        label("Assetto Corsa: shared memory is read automatically while the game is running.");
    else if (pr.adapterType == "acc_shm")
        label("Assetto Corsa Competizione: shared memory is read automatically while a session runs. Read from the documented layout only; not yet tried against the running game.");
    else if (pr.adapterType == "iracing")
        label("iRacing: telemetry is read automatically while you are in the car. Each value is used only if iRacing declares the expected type and unit. Not yet tried against the running game.");
    else if (pr.adapterType == "simconnect") {
        static char dllBuf[520]; static bool dllInit = false; static std::string g_dllErr;
        if (!dllInit) { std::snprintf(dllBuf, sizeof dllBuf, "%s", simConnectPath().c_str()); dllInit = true; }
        ImGui::SetNextItemWidth(520);
        ImGui::InputTextWithHint("##dll", "Full path to SimConnect.dll (leave empty to search the usual places)", dllBuf, sizeof dllBuf);
        ImGui::SameLine();
        if (ImGui::SmallButton("Save path")) { std::string err; if (!setSimConnectPath(dllBuf, err)) g_dllErr = err; else g_dllErr.clear(); }
        if (!g_dllErr.empty()) ImGui::TextColored(col::red, "%s", g_dllErr.c_str());
        label("SimConnect.dll is Microsoft's and is not included with this app. It comes with the free MSFS SDK (install it from inside the simulator, in Developer Mode). With no path set, the app looks next to itself, in the MSFS_SDK / MSFS2024_SDK folders and in C:\\MSFS SDK and C:\\MSFS 2024 SDK.");
        label("Microsoft Flight Simulator: reads airspeed, altitude, vertical speed, heading, pitch, bank, G, flaps, gear, engine 1 rpm and fuel. Not yet tried against the real simulator; pitch and bank signs are unverified.");
    }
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
        Profile fresh = c.profiles.get(pr.id);
        ImGui::SetClipboardText(fresh.raw.dump(2).c_str());
        g_profileMsg = "Profile JSON copied to the clipboard";
    }
    ImGui::SameLine();
    if (ImGui::Button("Import")) {
        g_profileMsg = "The clipboard has no profile JSON";
        if (const char* text = ImGui::GetClipboardText()) {
            try {
                auto j = nlohmann::json::parse(text);
                std::string name = j.value("name", std::string("Imported"));
                Profile n = c.profiles.duplicate("general", name + " (imported)");
                j["id"] = n.id; j["name"] = n.name;
                { std::ofstream f(std::filesystem::path(c.profiles.folder()) / (n.id + ".json"), std::ios::binary); f << j.dump(2); }
                c.profiles.load(c.ini);
                g_selProfile = n.id;
                g_profileMsg = "Imported " + n.name;
            } catch (...) {}
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Restore")) { c.profiles.restoreDefaults(pr.id); if (pr.id == L.act.id) c.reloadActive(); g_profileMsg = "Defaults restored"; }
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

    beginPanel("dg1", ImVec2(half, 230), "STEERING (last 4 s)");
    ImGui::PlotLines("##s", g_steer, kHist, g_histPos, nullptr, -1, 1, ImVec2(-1, 110));
    hbar(p.steer / 32767.f, col::blue, ImGui::GetContentRegionAvail().x, 10, true);
    ImGui::Text("%+.1f%%   pitch %+.1f%%   rudder %+.1f%%", p.steer / 327.67f, p.pitch / 327.67f, p.rudder / 327.67f);
    endPanel();
    ImGui::SameLine();
    beginPanel("dg2", ImVec2(half, 230), "PEDALS (last 4 s)");
    ImGui::PushStyleColor(ImGuiCol_PlotLines, col::green);
    ImGui::PlotLines("##t", g_thr, kHist, g_histPos, nullptr, 0, 1, ImVec2(-1, 60));
    ImGui::PopStyleColor();
    ImGui::PushStyleColor(ImGuiCol_PlotLines, col::red);
    ImGui::PlotLines("##b", g_brk, kHist, g_histPos, nullptr, 0, 1, ImVec2(-1, 60));
    ImGui::PopStyleColor();
    ImGui::Text("Gas %.0f%%   Brake %.0f%%", p.throttle / 655.35f, p.brake / 655.35f);
    endPanel();

    beginPanel("dg3", ImVec2(half, std::max(230.f, ImGui::GetContentRegionAvail().y - 34)), "CONNECTION");
    float loss = c.state.lossPermille() / 10.f;
    bool unstable = L.s.live && (loss > 2 || (L.phone.v2 && !L.phone.heartbeat) || L.phone.pingMs > 80);
    if (!L.s.live) { dot(col::red); ImGui::TextColored(col::red, "Disconnected (controls held at center)"); }
    else if (unstable) { dot(col::orange); ImGui::TextColored(col::orange, "Unstable"); }
    else { dot(col::green); ImGui::TextColored(col::green, "Healthy"); }
    ImGui::Text("Transport      %s %s", sourceName(L.s.source), L.s.peer.c_str());
    ImGui::Text("Packet rate    %.0f /s", L.s.packetsPerSec);
    ImGui::Text("Packet loss    %.1f %%", loss);
    ImGui::Text("Latency        %s", L.phone.pingMs >= 0 ? (std::to_string(L.phone.pingMs) + " ms round trip").c_str() : "n/a");
    if (L.phone.p95Ms >= 0) ImGui::Text("  spread        median %d · 95%% %d · 99%% %d ms", L.phone.p50Ms, L.phone.p95Ms, L.phone.p99Ms);
    else if (L.phone.v2) label("  spread: needs phone app 1.4 or newer");
    {   // the thread that feeds the virtual controller: should run ~200+ times a second with tiny work per pass
        LoopStats ls = c.state.outputLoop.stats();
        if (ls.hz > 0) ImGui::Text("Output loop    %.0f Hz · gap 99%% %.1f ms (max %.1f) · work %.2f ms (max %.2f)", ls.hz, ls.periodP99Ms, ls.periodMaxMs, ls.workMeanMs, ls.workMaxMs);
    }
    InputState::Diag dg = c.state.diag();
    ImGui::Text("Jitter         %.1f ms (gap between packets, steady link is near 0)", dg.jitterMs);
    {   // feedback frames the PC sends per second, measured over the last second
        static uint64_t lastFb = 0; static auto lastT = std::chrono::steady_clock::now(); static double fbRate = 0;
        auto now = std::chrono::steady_clock::now();
        double secs = std::chrono::duration<double>(now - lastT).count();
        if (secs >= 1.0) { uint64_t n = c.hub.feedbackFrames; fbRate = (n - lastFb) / secs; lastFb = n; lastT = now; }
        ImGui::Text("Feedback sent  %.0f /s", fbRate);
    }
    if (dg.lastPacketAgeMs >= 0) ImGui::Text("Last packet    %.0f ms ago%s", dg.lastPacketAgeMs, L.s.live ? "" : " (link stale)");
    if (L.phone.heartbeatAgeMs >= 0) ImGui::Text("Last heartbeat %.1f s ago", L.phone.heartbeatAgeMs / 1000.0);
    if (L.s.live) ImGui::Text("Connected for  %d:%02d", int(dg.uptimeSec) / 60, int(dg.uptimeSec) % 60);
    if (L.phone.v2) {
        std::string caps;
        static const char* capNames[] = {"feedback2", "telemetry", "profile", "settings", "heartbeat", "screenshot", "shooter", "keys", "press-counts", "auth"};
        for (int i = 0; i < 10; ++i) if (L.phone.caps & (1u << i)) caps += (caps.empty() ? "" : ", ") + std::string(capNames[i]);
        ImGui::TextWrapped("Negotiated     %s", caps.empty() ? "none" : caps.c_str());
        ImGui::Text("Phone          %s (%s)", L.phone.deviceName.c_str(), L.phone.appVersion.c_str());
    }
    ImGui::Text("Protocol       %s", L.phone.v2 ? ("v2 · app " + L.phone.appVersion).c_str() : "v1");
    ImGui::Text("Heartbeat      %s", !L.phone.v2 ? "n/a (v1)" : L.phone.heartbeat ? "OK" : "missing");
    ImGui::Text("Phone receives %u feedback frames/s", L.phone.phoneRxRate);
    ImGui::PlotHistogram("##r", g_rate, kHist, g_histPos, "packets/s", 0, 160, ImVec2(-1, 40));
    endPanel();
    ImGui::SameLine();
    beginPanel("dg4", ImVec2(half, std::max(230.f, ImGui::GetContentRegionAvail().y - 34)), "BUTTONS & OUTPUT");
    buttonLamps(p.buttons);
    ImGui::Spacing();
    label("FORCE FEEDBACK MIX");
    ImGui::PlotLines("##f", g_ffb, kHist, g_histPos, nullptr, 0, 1, ImVec2(-1, 50));
    label("CONNECTIONS");
    for (auto& w : c.workers) {
        dot(w.worker->ok() ? col::green : col::red, 3.5f);
        ImGui::Text("%-10s %s", w.name, w.worker->status().c_str());
    }
    label("RECENT EVENTS");
    {
        auto ev = c.log.items();
        if (ev.empty()) label("Nothing yet.");
        for (size_t i = 0; i < ev.size() && i < 5; ++i) ImGui::TextWrapped("%s", ev[i].first.c_str());   // newest first
    }
    endPanel();
    label("Gyroscope state and calibration are shown live on the phone: Settings > Steering Lab.");
}

// ---------- Analyzer: graphs, laps, comparison, metrics, coach for a recorded session ----------

struct Series { const char* id; const char* label; const char* unit; uint32_t needs; float (*get)(const TelemetryFrame&); ImVec4 color; bool on; };
float gSpeed(const TelemetryFrame& f) { return f.speedMps * 3.6f; } float gRpm(const TelemetryFrame& f) { return f.rpm; }
float gThr(const TelemetryFrame& f) { return f.throttle * 100.f; } float gBrk(const TelemetryFrame& f) { return f.brake * 100.f; }
float gSteer(const TelemetryFrame& f) { return f.steer * 100.f; } float gGear(const TelemetryFrame& f) { return f.gear; }
float gFuel(const TelemetryFrame& f) { return f.fuelL; } float gEng(const TelemetryFrame& f) { return f.engineTempC; } float gOil(const TelemetryFrame& f) { return f.oilTempC; }
float gT0(const TelemetryFrame& f) { return f.tyreTempC[0]; } float gT1(const TelemetryFrame& f) { return f.tyreTempC[1]; } float gT2(const TelemetryFrame& f) { return f.tyreTempC[2]; } float gT3(const TelemetryFrame& f) { return f.tyreTempC[3]; }

void pageAnalyzer(StudioContext& c, const Live& L) {
    (void)L;
    pageHeader("Analyzer", "Look at a recorded session: graphs, laps, comparison. Everything comes from the recorded samples.");
    if (!c.recorder) { label("Recording is not available in this build."); return; }
    static Series series[] = {
        {"speed", "Speed", "km/h", TvSpeed, gSpeed, ImVec4(0.14f, 0.66f, 1.f, 1), true}, {"rpm", "RPM", "rpm", TvRpm, gRpm, ImVec4(1.f, 0.67f, 0.21f, 1), true},
        {"thr", "Throttle", "%", TvInputs, gThr, ImVec4(0.49f, 1.f, 0.42f, 1), true}, {"brk", "Brake", "%", TvInputs, gBrk, ImVec4(1.f, 0.25f, 0.29f, 1), true},
        {"steer", "Steering", "%", TvInputs, gSteer, ImVec4(0.8f, 0.6f, 1.f, 1), false}, {"gear", "Gear", "", TvGear, gGear, ImVec4(0.9f, 0.9f, 0.5f, 1), false},
        {"fuel", "Fuel", "L", TvFuel, gFuel, ImVec4(0.6f, 0.9f, 0.9f, 1), false}, {"eng", "Engine temp", "C", TvEngineTemp, gEng, ImVec4(1.f, 0.5f, 0.3f, 1), false},
        {"oil", "Oil temp", "C", TvOilTemp, gOil, ImVec4(0.9f, 0.7f, 0.3f, 1), false},
        {"t0", "Tyre FL", "C", TvTyreTemp, gT0, ImVec4(0.7f, 0.7f, 0.9f, 1), false}, {"t1", "Tyre FR", "C", TvTyreTemp, gT1, ImVec4(0.6f, 0.8f, 0.9f, 1), false},
        {"t2", "Tyre RL", "C", TvTyreTemp, gT2, ImVec4(0.5f, 0.7f, 0.8f, 1), false}, {"t3", "Tyre RR", "C", TvTyreTemp, gT3, ImVec4(0.4f, 0.6f, 0.7f, 1), false},
    };
    static SessionInfo info; static std::vector<Sample> data; static std::vector<analysis::Lap> laps; static std::string loadMsg;
    static double v0 = 0, v1 = 1; static int lapA = 0, lapB = 0; static bool haveCmp = false; static analysis::Comparison cmp;
    static std::vector<analysis::Metric> mets; static double metV0 = -1, metV1 = -1; static std::vector<analysis::Note> notes;
    static std::vector<SessionInfo> lib; static auto libAt = std::chrono::steady_clock::time_point{};
    auto now = std::chrono::steady_clock::now();
    if (libAt == std::chrono::steady_clock::time_point{} || now - libAt > std::chrono::seconds(4)) { lib = sessions::list(c.recorder->folder()); libAt = now; }
    auto open = [&](const std::filesystem::path& p) {
        data.clear(); laps.clear(); haveCmp = false; mets.clear(); notes.clear(); loadMsg.clear(); metV0 = metV1 = -1; lapA = lapB = 0;
        if (!sessions::load(p, info, data)) { loadMsg = "Could not open: " + info.error; data.clear(); return; }
        laps = analysis::findLaps(data); v0 = 0; v1 = data.empty() ? 1 : data.back().tMs + 1.0;
        notes = analysis::coach(data, laps, 0, 0);
        if (!info.complete) loadMsg = "This recording is INCOMPLETE (interrupted): the analysis covers what was saved." + (info.error.empty() ? std::string() : " " + info.error);
    };
    if (!g_analyzeRequest.empty()) { open(g_analyzeRequest); g_analyzeRequest.clear(); }

    float W = ImGui::GetContentRegionAvail().x;
    // session picker
    {
        std::string cur = data.empty() ? "Choose a recording..." : info.name;
        ImGui::SetNextItemWidth(420);
        if (ImGui::BeginCombo("##sess", cur.c_str())) {
            for (auto& s : lib) if (ImGui::Selectable((s.name + (s.complete ? "" : "  (incomplete)") + "##" + s.path.string()).c_str(), !data.empty() && s.path == info.path)) open(s.path);
            ImGui::EndCombo();
        }
        if (!loadMsg.empty()) { ImGui::SameLine(); ImGui::TextColored(col::orange, "%s", loadMsg.c_str()); }
    }
    if (data.empty()) { if (lib.empty()) label("No recordings yet. Record a session on the Sessions page first."); return; }

    // ---- graph ----
    beginPanel("graph", ImVec2(W, 330), "GRAPH");
    ImGui::BeginGroup();
    for (auto& s : series) { bool avail = (info.validMask & s.needs) == s.needs; if (!avail) ImGui::BeginDisabled(); ImGui::PushStyleColor(ImGuiCol_Text, u32(s.color)); ImGui::Checkbox(s.label, &s.on); ImGui::PopStyleColor(); if (!avail) ImGui::EndDisabled(); ImGui::SameLine(0, 14); }
    ImGui::EndGroup();
    ImVec2 pos = ImGui::GetCursorScreenPos(); ImVec2 sz(ImGui::GetContentRegionAvail().x - 4, 230);
    ImGui::InvisibleButton("##plot", sz);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + sz.x, pos.y + sz.y), u32(col::bg2));
    dl->AddRect(pos, ImVec2(pos.x + sz.x, pos.y + sz.y), u32(col::border));
    const bool hovered = ImGui::IsItemHovered();
    ImGuiIO& io = ImGui::GetIO();
    double span = v1 - v0;
    if (hovered) {
        double mx = v0 + (io.MousePos.x - pos.x) / sz.x * span;
        if (io.MouseWheel != 0) { double k = io.MouseWheel > 0 ? 0.8 : 1.25; double ns = std::clamp(span * k, 500.0, data.back().tMs + 1.0); double f = (mx - v0) / span; v0 = mx - f * ns; v1 = v0 + ns; }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.f)) { double d = -io.MouseDelta.x / sz.x * span; v0 += d; v1 += d; }
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { v0 = 0; v1 = data.back().tMs + 1.0; }
        span = v1 - v0; if (v0 < 0) { v1 -= v0; v0 = 0; } if (v1 > data.back().tMs + 1.0) { double o = v1 - (data.back().tMs + 1.0); v0 = std::max(0.0, v0 - o); v1 = data.back().tMs + 1.0; } span = v1 - v0;
    }
    auto lower = [&](double t) { return std::lower_bound(data.begin(), data.end(), t, [](const Sample& s, double x) { return s.tMs < x; }) - data.begin(); };
    size_t a0 = lower(v0), a1 = lower(v1);
    dl->PushClipRect(pos, ImVec2(pos.x + sz.x, pos.y + sz.y), true);
    for (const analysis::Lap& l : laps) { float x = pos.x + float((l.startMs - v0) / span) * sz.x; if (x > pos.x && x < pos.x + sz.x) dl->AddLine(ImVec2(x, pos.y), ImVec2(x, pos.y + sz.y), u32(col::border)); }
    for (auto& s : series) {
        if (!s.on || (info.validMask & s.needs) != s.needs) continue;
        float lo = 1e30f, hi = -1e30f;
        for (size_t i = a0; i < a1 && i < data.size(); ++i) if ((data[i].f.valid & s.needs) == s.needs) { float v = s.get(data[i].f); lo = std::min(lo, v); hi = std::max(hi, v); }
        if (lo > hi) continue; if (hi - lo < 1e-3f) { lo -= 1; hi += 1; }
        auto Y = [&](float v) { return pos.y + sz.y - 6 - (v - lo) / (hi - lo) * (sz.y - 12); };
        int cols = int(sz.x); ImVec2 prev(-1, 0); bool hasPrev = false;
        for (int x = 0; x < cols; ++x) {
            size_t i0 = lower(v0 + span * x / cols), i1 = lower(v0 + span * (x + 1) / cols); if (i1 <= i0) i1 = std::min(i0 + 1, data.size());
            float mn = 1e30f, mxv = -1e30f, first = 0, last = 0; bool any = false;
            for (size_t i = i0; i < i1 && i < data.size(); ++i) { if ((data[i].f.valid & s.needs) != s.needs) continue; float v = s.get(data[i].f); if (!any) first = v; last = v; mn = std::min(mn, v); mxv = std::max(mxv, v); any = true; }
            if (!any) { hasPrev = false; continue; }
            ImVec2 a(pos.x + x, Y(first)); if (hasPrev) dl->AddLine(prev, a, u32(s.color), 1.5f);
            if (mxv > mn) dl->AddLine(ImVec2(pos.x + x, Y(mn)), ImVec2(pos.x + x, Y(mxv)), u32(s.color), 1.5f);
            prev = ImVec2(pos.x + x, Y(last)); hasPrev = true;
        }
    }
    dl->PopClipRect();
    // time axis
    for (int k = 0; k <= 6; ++k) { double t = v0 + span * k / 6; char b[24]; std::snprintf(b, sizeof b, "%.1fs", t / 1000.0); dl->AddText(ImVec2(pos.x + sz.x * k / 6 + (k == 6 ? -40 : 2), pos.y + sz.y - 16), u32(col::dim), b); }
    // cursor and values
    if (hovered) {
        float x = io.MousePos.x; dl->AddLine(ImVec2(x, pos.y), ImVec2(x, pos.y + sz.y), u32(col::text, 0.5f));
        double t = v0 + (x - pos.x) / sz.x * span; size_t i = std::min<size_t>(lower(t), data.size() - 1);
        ImGui::BeginTooltip(); ImGui::Text("t = %.2f s  (sample %zu)", data[i].tMs / 1000.0, i);
        for (auto& s : series) if (s.on && (data[i].f.valid & s.needs) == s.needs) { ImGui::TextColored(s.color, "%s", s.label); ImGui::SameLine(110); ImGui::Text("%.1f %s", s.get(data[i].f), s.unit); }
        ImGui::EndTooltip();
    }
    label("Mouse wheel: zoom   drag: move   double-click: show everything.   Each line is scaled to its own range so shapes are easy to compare.");
    endPanel();

    // ---- metrics for the visible range ----
    if (metV0 != v0 || metV1 != v1) { mets = analysis::metrics(data, a0, a1, laps); metV0 = v0; metV1 = v1; }
    beginPanel("metrics", ImVec2(W / 2 - 6, 320), "SUMMARY OF WHAT IS SHOWN IN THE GRAPH");
    if (ImGui::BeginTable("met", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 270))) {
        for (auto& m : mets) { ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(m.name.c_str()); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", m.how.c_str());
            ImGui::TableNextColumn(); ImGui::TextColored(m.available ? col::text : col::dim, "%s", m.value.c_str()); }
        ImGui::EndTable();
    }
    endPanel(); ImGui::SameLine();

    // ---- laps ----
    beginPanel("laps", ImVec2(W / 2 - 6, 320), "LAPS");
    if (laps.empty()) label("The game did not report lap numbers in this recording, so there are no laps to list.");
    else {
        uint32_t best = 0xFFFFFFFF; for (auto& l : laps) if (l.complete) best = std::min(best, l.timeMs);
        if (ImGui::BeginTable("lp", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 200))) {
            ImGui::TableSetupColumn("Lap"); ImGui::TableSetupColumn("Time"); ImGui::TableSetupColumn("Status"); ImGui::TableSetupColumn("A"); ImGui::TableSetupColumn("B"); ImGui::TableHeadersRow();
            for (auto& l : laps) {
                ImGui::TableNextRow(); ImGui::TableNextColumn();
                if (ImGui::Selectable((std::to_string(l.number) + "##l" + std::to_string(l.startMs)).c_str(), false)) { v0 = l.startMs; v1 = l.endMs + 1.0; }
                ImGui::TableNextColumn(); ImGui::TextColored(l.complete && l.timeMs == best ? col::green : col::text, "%s%s", analysis::lapTimeText(l.timeMs).c_str(), l.timeFromGame ? "" : "*");
                ImGui::TableNextColumn(); ImGui::TextColored(l.complete ? col::dim : col::orange, "%s", l.complete ? "complete" : "partial");
                ImGui::TableNextColumn(); if (ImGui::RadioButton(("##a" + std::to_string(l.startMs)).c_str(), lapA == l.number)) { lapA = l.number; haveCmp = false; }
                ImGui::TableNextColumn(); if (ImGui::RadioButton(("##b" + std::to_string(l.startMs)).c_str(), lapB == l.number)) { lapB = l.number; haveCmp = false; }
            }
            ImGui::EndTable();
        }
        label("Click a lap number to show it in the graph. * = time measured from the samples (the game gave no lap time).");
        if (lapA && lapB && lapA != lapB) {
            if (!haveCmp) { const analysis::Lap *A = nullptr, *B = nullptr; for (auto& l : laps) { if (l.number == lapA) A = &l; if (l.number == lapB) B = &l; } if (A && B) { cmp = analysis::compareLaps(data, *A, *B); notes = analysis::coach(data, laps, lapA, lapB); haveCmp = true; } }
            if (haveCmp && !cmp.comparable) ImGui::TextColored(col::orange, "Cannot compare lap %d and lap %d: %s", lapA, lapB, cmp.reason.c_str());
            else if (haveCmp) ImGui::Text("Lap %d vs lap %d: %+.3f s (distance along the lap, aligned by distance driven)", lapB, lapA, cmp.lapDeltaMs / 1000.0);
        } else label("Pick lap A (reference) and lap B to compare them.");
    }
    endPanel();

    // ---- comparison plot ----
    if (haveCmp && cmp.comparable) {
        beginPanel("cmp", ImVec2(W, 250), "LAP COMPARISON (by distance driven; solid = lap B, dim = lap A)");
        ImVec2 p = ImGui::GetCursorScreenPos(); ImVec2 s2(ImGui::GetContentRegionAvail().x - 4, 170); ImGui::InvisibleButton("##cmp", s2);
        ImDrawList* d2 = ImGui::GetWindowDrawList(); d2->AddRectFilled(p, ImVec2(p.x + s2.x, p.y + s2.y), u32(col::bg2)); d2->AddRect(p, ImVec2(p.x + s2.x, p.y + s2.y), u32(col::border));
        auto plot = [&](const std::vector<float>& v, float lo, float hi, ImVec4 colr, float thick) { if (v.size() < 2 || hi <= lo) return; for (size_t i = 1; i < v.size(); ++i) d2->AddLine(ImVec2(p.x + s2.x * (i - 1) / (v.size() - 1), p.y + s2.y - 6 - (v[i - 1] - lo) / (hi - lo) * (s2.y - 12)), ImVec2(p.x + s2.x * i / (v.size() - 1), p.y + s2.y - 6 - (v[i] - lo) / (hi - lo) * (s2.y - 12)), u32(colr), thick); };
        float lo = 1e9f, hi = -1e9f; for (float x : cmp.speedA) { lo = std::min(lo, x); hi = std::max(hi, x); } for (float x : cmp.speedB) { lo = std::min(lo, x); hi = std::max(hi, x); }
        plot(cmp.speedA, lo, hi, ImVec4(0.14f, 0.66f, 1.f, 0.45f), 1.5f); plot(cmp.speedB, lo, hi, ImVec4(0.14f, 0.66f, 1.f, 1.f), 2.f);
        if (!cmp.brakeA.empty()) { plot(cmp.brakeA, 0, 1, ImVec4(1.f, 0.25f, 0.29f, 0.4f), 1.f); plot(cmp.brakeB, 0, 1, ImVec4(1.f, 0.25f, 0.29f, 1.f), 1.5f); plot(cmp.throttleA, 0, 1, ImVec4(0.49f, 1.f, 0.42f, 0.4f), 1.f); plot(cmp.throttleB, 0, 1, ImVec4(0.49f, 1.f, 0.42f, 1.f), 1.5f); }
        float dlo = 1e9f, dhi = -1e9f; for (float x : cmp.deltaS) { dlo = std::min(dlo, x); dhi = std::max(dhi, x); } if (dhi - dlo < 0.05f) { dlo -= 0.05f; dhi += 0.05f; }
        plot(cmp.deltaS, dlo, dhi, ImVec4(1.f, 0.8f, 0.2f, 1.f), 2.f);
        for (auto& h : cmp.hotspots) d2->AddRectFilled(ImVec2(p.x + s2.x * h.from, p.y), ImVec2(p.x + s2.x * h.to, p.y + s2.y), u32(col::orange, 0.12f));
        ImGui::TextColored(ImVec4(0.14f, 0.66f, 1.f, 1), "speed"); ImGui::SameLine(); ImGui::TextColored(ImVec4(0.49f, 1.f, 0.42f, 1), "throttle"); ImGui::SameLine(); ImGui::TextColored(ImVec4(1.f, 0.25f, 0.29f, 1), "brake"); ImGui::SameLine(); ImGui::TextColored(ImVec4(1.f, 0.8f, 0.2f, 1), "time difference (B - A): %+.2f s at the end, scale %.2f..%.2f s", cmp.deltaS.back(), dlo, dhi); ImGui::SameLine(); label("   shaded: the 3 places where the speeds differ most");
        endPanel();
    }

    // ---- coach ----
    beginPanel("coach", ImVec2(W, std::max(180.f, ImGui::GetContentRegionAvail().y - 8)), "WHAT THE DATA SHOWS (rule-based; observations first, recommendations are suggestions to review, not instructions)");
    for (auto& n : notes) { if (n.recommendation) ImGui::TextColored(col::orange, "Possible recommendation: %s", n.text.c_str()); else ImGui::TextWrapped("Observation: %s", n.text.c_str()); }
    endPanel();
}

// ---------- Sessions: telemetry recording and the session library ----------
std::string fmtDuration(uint32_t ms) { char b[24]; uint32_t s = ms / 1000; if (s >= 3600) std::snprintf(b, sizeof b, "%u:%02u:%02u", s / 3600, (s / 60) % 60, s % 60); else std::snprintf(b, sizeof b, "%u:%02u", s / 60, s % 60); return b; }
std::string fmtBytes(uint64_t n) { char b[24]; if (n >= 1048576) std::snprintf(b, sizeof b, "%.1f MB", n / 1048576.0); else std::snprintf(b, sizeof b, "%.0f KB", n / 1024.0); return b; }
int popcount32(uint32_t v) { int n = 0; for (; v; v &= v - 1) ++n; return n; }

void pageSessions(StudioContext& c, const Live& L) {
    pageHeader("Sessions", "Record the telemetry of a driving session, keep it, export it. Everything stays on this PC.");
    if (!c.recorder) { label("Recording is not available in this build."); return; }
    SessionRecorder& rec = *c.recorder;
    static std::vector<SessionInfo> lib; static auto libAt = std::chrono::steady_clock::time_point{};
    static int sel = -1; static char nameBuf[96] = ""; static std::string msg; static bool confirmDelete = false;
    auto now = std::chrono::steady_clock::now();
    auto refresh = [&] { lib = sessions::list(rec.folder()); libAt = now; if (sel >= static_cast<int>(lib.size())) sel = -1; };
    if (libAt == std::chrono::steady_clock::time_point{} || now - libAt > std::chrono::seconds(3)) refresh();

    float W = ImGui::GetContentRegionAvail().x;
    beginPanel("rec", ImVec2(W, 215), "RECORDING");   // tall enough for the status, the button, the toggle and an error line
    auto st = rec.status();
    if (st.recording) {
        dot(col::red); ImGui::TextColored(col::red, "Recording %s", st.autoStarted ? "(started automatically)" : "");
        ImGui::Text("%s · %s · %u samples%s", st.game.c_str(), fmtDuration(st.durationMs).c_str(), st.samples, st.dropped ? (" · " + std::to_string(st.dropped) + " dropped").c_str() : "");
        if (pillButton("Stop recording", 190)) { rec.stop(); msg = "Saved " + st.file; refresh(); }
    } else {
        dot(col::dim); ImGui::TextColored(col::dim, "Not recording");
        if (L.haveT && L.t.sessionState == SsDriving) label("A game is delivering telemetry: you can start now.");
        else label("Start a supported game and drive; telemetry appears in the Games page when it is connected.");
        if (pillButton("Start recording", 190)) {
            std::string err;
            if (!rec.start(L.act.name.empty() ? std::string("Session") : L.act.name, L.t.gameId, err)) msg = "Could not start: " + err; else msg = "";
        }
    }
    bool autoOn = rec.autoEnabled();
    if (toggle("Record automatically when a game starts driving (stops 10 s after you stop)", &autoOn)) rec.setAuto(autoOn);
    if (!st.error.empty()) ImGui::TextColored(col::orange, "%s", st.error.c_str());
    endPanel();

    beginPanel("lib", ImVec2(W, std::max(260.f, ImGui::GetContentRegionAvail().y - 8)), "SESSION LIBRARY");
    if (!msg.empty()) ImGui::TextColored(col::blue, "%s", msg.c_str());
    if (lib.empty()) label("No recordings yet.");
    else if (ImGui::BeginTable("sessions", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY, ImVec2(0, ImGui::GetContentRegionAvail().y - 90))) {
        ImGui::TableSetupColumn("Name", 0, 2.2f); ImGui::TableSetupColumn("Game", 0, 1.4f); ImGui::TableSetupColumn("Duration", 0, 0.8f);
        ImGui::TableSetupColumn("Samples", 0, 0.8f); ImGui::TableSetupColumn("Size", 0, 0.7f); ImGui::TableSetupColumn("Fields", 0, 0.6f); ImGui::TableSetupColumn("Status", 0, 1.2f);
        ImGui::TableSetupScrollFreeze(0, 1); ImGui::TableHeadersRow();
        for (int i = 0; i < static_cast<int>(lib.size()); ++i) {
            const SessionInfo& s = lib[i];
            ImGui::TableNextRow(); ImGui::TableNextColumn();
            if (ImGui::Selectable((s.name + "##" + std::to_string(i)).c_str(), sel == i, ImGuiSelectableFlags_SpanAllColumns)) { sel = i; confirmDelete = false; std::snprintf(nameBuf, sizeof nameBuf, "%s", s.name.c_str()); }
            ImGui::TableNextColumn(); ImGui::TextUnformatted(s.game.c_str());
            ImGui::TableNextColumn(); ImGui::TextUnformatted(fmtDuration(s.durationMs).c_str());
            ImGui::TableNextColumn(); ImGui::Text("%u", s.samples);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(fmtBytes(s.bytes).c_str());
            ImGui::TableNextColumn(); ImGui::Text("%d", popcount32(s.validMask));
            ImGui::TableNextColumn();
            if (!s.error.empty() && s.samples == 0) ImGui::TextColored(col::red, "unreadable");
            else if (!s.complete) ImGui::TextColored(col::orange, "INCOMPLETE");
            else if (s.dropped) ImGui::TextColored(col::orange, "%u dropped", s.dropped);
            else ImGui::TextColored(col::green, "complete");
        }
        ImGui::EndTable();
    }
    if (sel >= 0 && sel < static_cast<int>(lib.size())) {
        const SessionInfo& s = lib[sel];
        ImGui::SetNextItemWidth(260); ImGui::InputText("##rename", nameBuf, sizeof nameBuf); ImGui::SameLine();
        if (ImGui::Button("Rename")) { sessions::rename(s.path, nameBuf); refresh(); msg = "Renamed"; }
        ImGui::SameLine();
        if (ImGui::Button("Export CSV")) {
            std::filesystem::path out = s.path; out.replace_extension(".csv"); std::string err;
            msg = sessions::exportCsv(s.path, out, err) ? "Exported " + platform::utf8(out) : "Export failed: " + err;
        }
        ImGui::SameLine(); if (ImGui::Button("Open in Analyzer")) { g_analyzeRequest = s.path; g_page = PAnalyzer; }
        ImGui::SameLine(); if (ImGui::Button("Open folder")) platform::openPath(rec.folder());
        ImGui::SameLine();
        if (!confirmDelete) { if (ImGui::Button("Delete")) confirmDelete = true; }
        else { ImGui::TextColored(col::red, "Delete this recording for good?"); ImGui::SameLine();
               if (ImGui::Button("Yes, delete")) { sessions::remove(s.path); confirmDelete = false; sel = -1; refresh(); msg = "Deleted"; }
               ImGui::SameLine(); if (ImGui::Button("Keep")) confirmDelete = false; }
        ImGui::TextWrapped("%s · %s · started %s%s%s", s.game.c_str(), s.complete ? "complete" : "INCOMPLETE (interrupted: everything written before it stopped is kept)",
                           s.startIso.c_str(), s.dropped ? (" · " + std::to_string(s.dropped) + " samples dropped because the disk was too slow").c_str() : "", s.error.empty() ? "" : (" · " + s.error).c_str());
    }
    label("Recordings are saved in the folder below and are never uploaded.");
    label(platform::utf8(rec.folder()).c_str());
    endPanel();
}

// ---------- ETS2 / ATS plugin install ----------
std::string g_scsMsg;

// Copies VirtualSteeringScs.dll (next to this exe) into <game>\bin\win_x64\plugins. Returns a message for the user.
std::string installScsPlugin(const char* game) {
    std::filesystem::path dll = platform::exeDir() / "VirtualSteeringScs.dll";
    std::error_code ec;
    if (!std::filesystem::exists(dll, ec)) return "VirtualSteeringScs.dll is missing next to VirtualSteering.exe. Download the full PC zip again.";
    for (auto& lib : platform::steamLibraries()) {
        std::filesystem::path bin = lib / "steamapps" / "common" / game / "bin" / "win_x64";
        if (!std::filesystem::exists(bin, ec)) continue;
        std::filesystem::create_directories(bin / "plugins", ec);
        std::filesystem::copy_file(dll, bin / "plugins" / "VirtualSteeringScs.dll", std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) return "Could not copy the plugin (" + ec.message() + "). Close the game and try again, or copy it by hand into " + platform::utf8(bin / "plugins");
        return "Plugin installed in " + platform::utf8(bin / "plugins") + ". Start the game and click OK on the SDK message.";
    }
    platform::openPath(platform::exeDir());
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
            // Assetto Corsa and the truck plugin share data through Windows shared memory.
            bool windowsOnly = !platform::kWindows && (pr.adapterType == "ac_shm" || pr.adapterType == "acc_shm" || pr.adapterType == "iracing" || pr.adapterType == "simconnect" || pr.adapterType == "scs");
            bool adapterAvailable = !windowsOnly && (pr.adapterType == "ac_shm" || pr.adapterType == "acc_shm" || pr.adapterType == "iracing" || pr.adapterType == "simconnect" || pr.adapterType == "outgauge" || pr.adapterType == "forza" || pr.adapterType == "scs");
            if (windowsOnly) {
                ImGui::TextColored(col::dim, "Windows only");
                label("Controller works");
            } else if (!adapterAvailable && (pr.id == "ets2" || pr.id == "ats" || pr.id == "msfs")) {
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
            ImGui::TextWrapped("%s", windowsOnly ? "The controller works. Game data for the dashboard needs Windows." : g.how);
            ImGui::TableNextColumn();
            ImGui::PushID(g.id);
            if (ImGui::SmallButton("Configure")) { g_selProfile = g.id; g_page = PProfiles; }
            if (platform::kWindows && (pr.id == "ets2" || pr.id == "ats")) {
                if (ImGui::SmallButton("Install plugin"))
                    g_scsMsg = installScsPlugin(pr.id == "ets2" ? "Euro Truck Simulator 2" : "American Truck Simulator");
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
    toggle("Show mph", &g_mph);
    float W = ImGui::GetContentRegionAvail().x, H = ImGui::GetContentRegionAvail().y;
    beginPanel("dash", ImVec2(W, H));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetContentRegionAvail().y;
    if (!L.haveT) {
        const char* m1 = "No game telemetry";
        const char* m2 = L.ai.type == "none" ? "The active profile has no telemetry adapter. Start a supported game (Assetto Corsa, BeamNG, Forza)."
                                             : L.ai.state.c_str();
        ringGauge(ImVec2(o.x + w / 2, o.y + h / 2 - 120), 62, 0, col::cyan, "0", "km/h");
        if (g_big) ImGui::PushFont(g_big);
        ImVec2 s1 = ImGui::CalcTextSize(m1);
        dl->AddText(ImVec2(o.x + (w - s1.x) / 2, o.y + h / 2 - 40), u32(col::text), m1);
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
        dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + 10), u32(col::raised), 0);
        dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw * std::clamp(r, 0.f, 1.f), by + 10), u32(r > 0.9f ? col::red : r > 0.75f ? col::orange : col::blue), 0);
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

    beginPanel("ffbm", ImVec2(W, 132), "OUTPUT");
    ImGui::SetNextItemWidth(300);
    changed |= slider("Master intensity", &cfg.master, 0, 1.5f, "%.2f");
    ImGui::SameLine(0, 40);
    label("LIVE MIX"); ImGui::SameLine();
    hbar(c.ffb.mixedLevel(), col::cyan, 260, 14);
    changed |= toggle("Game rumble (native)", &cfg.nativeOn);
    ImGui::SameLine(); ImGui::SetNextItemWidth(220);
    changed |= slider("##nat", &cfg.native, 0, 1.5f, "strength %.2f");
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
            ImGui::TableNextColumn(); changed |= toggle("##on", &cfg.fx[i].enabled);
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1); changed |= slider("##st", &cfg.fx[i].strength, 0, 1, "%.2f");
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1);
            if (i == FxRpm) changed |= slider("##th", &cfg.fx[i].threshold, 0.5f, 0.99f, "from %.2f of max rpm");
            else if (i == FxCollision) changed |= slider("##th", &cfg.fx[i].threshold, 0.3f, 5.f, "%.1f g jump");
            else if (i == FxSlip) changed |= slider("##th", &cfg.fx[i].threshold, 0.f, 0.9f, "starts %.2f past the grip limit");
            else if (i == FxKerb) changed |= slider("##th", &cfg.fx[i].threshold, 0.f, 0.9f, "%.2f");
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
    std::tm tm = platform::localTime(std::time(nullptr));
    char name[64]; strftime(name, sizeof name, "diagnostics-%Y%m%d-%H%M%S.txt", &tm);
    std::filesystem::path path = std::filesystem::path(c.profiles.folder()).parent_path() / name;
#ifdef _WIN32
    FILE* f = _wfopen(path.c_str(), L"w");
#else
    FILE* f = fopen(path.c_str(), "w");
#endif
    if (!f) return;
    char tb[32]; strftime(tb, sizeof tb, "%Y-%m-%d %H:%M:%S", &tm);
    fprintf(f, "Virtual Steering Studio " VS_VERSION " diagnostic report\n%s\n\n", tb);
    fprintf(f, "[Virtual controller]\n%s\n\n", c.padOk ? "Xbox 360 pad active" : ("NOT available: " + c.padError).c_str());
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
    platform::openPath(path);
}

// ---------- key capture for keyboard output ----------
/** any: some key (or mouse button on Windows) is down. pressed: the first one, as a Windows virtual-key code. */
void heldKey(bool& any, int& pressed) {
#ifdef _WIN32
    for (int vk = 0x08; vk <= 0xFE; ++vk)
        if (GetAsyncKeyState(vk) & 0x8000) { any = true; if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU && !pressed) pressed = vk; }
#else
    auto check = [&](ImGuiKey k, int vk) { if (ImGui::IsKeyDown(k)) { any = true; if (!pressed) pressed = vk; } };
    for (int i = 0; i < 26; ++i) check(static_cast<ImGuiKey>(ImGuiKey_A + i), 'A' + i);
    for (int i = 0; i < 10; ++i) { check(static_cast<ImGuiKey>(ImGuiKey_0 + i), '0' + i); check(static_cast<ImGuiKey>(ImGuiKey_Keypad0 + i), VK_NUMPAD0 + i); }
    for (int i = 0; i < 12; ++i) check(static_cast<ImGuiKey>(ImGuiKey_F1 + i), VK_F1 + i);
    static const struct { ImGuiKey k; int vk; } more[] = {
        {ImGuiKey_Backspace, VK_BACK}, {ImGuiKey_Tab, VK_TAB}, {ImGuiKey_Enter, VK_RETURN}, {ImGuiKey_Escape, VK_ESCAPE},
        {ImGuiKey_Space, VK_SPACE}, {ImGuiKey_PageUp, VK_PRIOR}, {ImGuiKey_PageDown, VK_NEXT}, {ImGuiKey_End, VK_END},
        {ImGuiKey_Home, VK_HOME}, {ImGuiKey_LeftArrow, VK_LEFT}, {ImGuiKey_UpArrow, VK_UP}, {ImGuiKey_RightArrow, VK_RIGHT},
        {ImGuiKey_DownArrow, VK_DOWN}, {ImGuiKey_Insert, VK_INSERT}, {ImGuiKey_Delete, VK_DELETE},
        {ImGuiKey_LeftShift, VK_LSHIFT}, {ImGuiKey_RightShift, VK_RSHIFT}, {ImGuiKey_LeftCtrl, VK_LCONTROL},
        {ImGuiKey_RightCtrl, VK_RCONTROL}, {ImGuiKey_LeftAlt, VK_LMENU}, {ImGuiKey_RightAlt, VK_RMENU},
        {ImGuiKey_Semicolon, VK_OEM_1}, {ImGuiKey_Equal, VK_OEM_PLUS}, {ImGuiKey_Comma, VK_OEM_COMMA},
        {ImGuiKey_Minus, VK_OEM_MINUS}, {ImGuiKey_Period, VK_OEM_PERIOD}, {ImGuiKey_Slash, VK_OEM_2},
        {ImGuiKey_GraveAccent, VK_OEM_3}, {ImGuiKey_LeftBracket, VK_OEM_4}, {ImGuiKey_Backslash, VK_OEM_5},
        {ImGuiKey_RightBracket, VK_OEM_6}, {ImGuiKey_Apostrophe, VK_OEM_7}};
    for (auto& m : more) check(m.k, m.vk);
#endif
}

// ---------- Settings ----------
void pageSettings(StudioContext& c, const Live& L) {
    (void)L;
    pageHeader("Settings");
    float W = ImGui::GetContentRegionAvail().x;
    float half = (W - 10) / 2;

    beginPanel("s1", ImVec2(half, 410), "OUTPUT TO GAMES (active profile)");
    int om = c.outputMode;
    bool omChanged = ImGui::RadioButton("Xbox controller", &om, 0);
    ImGui::SameLine(); omChanged |= ImGui::RadioButton("Keyboard", &om, 1);
    ImGui::SameLine(); omChanged |= ImGui::RadioButton("Both", &om, 2);
    if (omChanged) { c.outputMode = om; c.saveActive(); }
    bool inv = c.invertPitch, rs = c.rudderStick;
    if (toggle("Invert pitch", &inv)) { c.invertPitch = inv; c.saveActive(); }
    if (toggle("Rudder on right stick (off = LB/RB)", &rs)) { c.rudderStick = rs; c.saveActive(); }
    label("Sticks: steer/roll = left X, pitch = left Y, rudder = right X. Gas = RT, brake = LT.");
    endPanel();
    ImGui::SameLine();
    beginPanel("s2", ImVec2(half, 410), "APPLICATION");
    // Asking the system every frame would mean a registry or file read 60 times a second.
    static bool autostart = platform::autostart();
    if (toggle(platform::autostartLabel(), &autostart)) { platform::setAutostart(autostart); autostart = platform::autostart(); }
    static bool updates = UpdateCheck::enabled();
    if (toggle("Tell me about new versions (asks GitHub once a day)", &updates)) c.update.setEnabled(updates);
    label(platform::kWindows ? "Closing the window keeps Virtual Steering running in the tray."
                             : "Closing the window quits. Minimize it to keep playing.");
    ImGui::Spacing();
    ImGui::Text("This PC: %s", c.host.c_str());
    for (auto& ip : *c.ips) { ImGui::SameLine(); ImGui::TextColored(col::blue, "%s", ip.c_str()); }
    if (ImGui::Button(platform::firewallButtonLabel())) platform::allowFirewall();
    if (ImGui::Button("Open profiles folder")) platform::openPath(c.profiles.folder());
    if (ImGui::Button("Save diagnostic report")) saveReport(c, L);
    ImGui::Spacing();
    label("ABOUT");
    ImGui::Text("Virtual Steering Studio " VS_VERSION "  ·  protocol v2 (v1 compatible)");
    if (std::string st = c.update.status(); !st.empty()) label(st.c_str());
    endPanel();

    if (c.hub.trust) {
        TrustStore& ts = *c.hub.trust;
        beginPanel("pair", ImVec2(W, 190), "PHONE PAIRING (Wi-Fi)");
        bool req = ts.requirePairing();
        if (toggle("Require pairing for Wi-Fi (phones that are not paired, and older app versions, are refused)", &req)) ts.setRequirePairing(req);
        label(req ? "Only paired phones can drive over Wi-Fi or ask for screenshots. USB and Bluetooth are not affected."
                  : "Off: any phone on your network can connect. Pairing still signs a paired phone's input.");
        std::string code = ts.pairingCode();
        if (!code.empty()) {
            ImGui::PushFont(c.fontTitle ? c.fontTitle : ImGui::GetFont());
            ImGui::TextColored(col::blue, "%s", code.c_str());
            ImGui::PopFont();
            label("Type these 6 digits in the phone app: Settings > Pair with PC. Valid 10 minutes, works once, cancelled after 5 wrong tries.");
            if (ImGui::SmallButton("Cancel pairing")) ts.cancelPairing();
        } else if (ImGui::Button("Pair a new phone")) ts.beginPairing();
        auto devs = ts.devices();
        if (devs.empty()) label("No paired phones yet.");
        for (size_t i = 0; i < devs.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            ImGui::Text("Paired: %s", devs[i].name.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("Remove")) ts.remove(devs[i].id);
            ImGui::PopID();
        }
        endPanel();
    }

    {
        // Several phones at once (Wi-Fi only): one explicit role each. Off by default; with it off the last phone to talk takes over, as before.
        auto devs = c.hub.devices.devices();
        bool multi = c.hub.devices.enabled();
        float h = 170.f + (multi ? 74.f * float(devs.size()) : 0.f);
        for (auto& d : devs) if (multi && d.role == DeviceRole::Panel) h += 34.f;
        beginPanel("cockpit", ImVec2(W, h), "MULTI-DEVICE COCKPIT (Wi-Fi)");
        if (toggle("Use several phones at once", &multi)) c.hub.devices.setEnabled(multi);
        label("Give every phone one role: Main controller (steering, pedals, sticks, rumble; only one at a time), Button panel (only the buttons you tick, added to the main phone), Dashboard (shows telemetry, its input is ignored) or Head tracking (to OpenTrack only). A phone with no role does nothing. USB and Bluetooth keep working with one phone.");
        if (multi && devs.empty()) label("No phone connected yet. Connect each phone over Wi-Fi; it appears here.");
        static const char* kBtn[14] = {"A", "B", "X", "Y", "LB", "RB", "Back", "Start", "Up", "Down", "Left", "Right", "L3", "R3"};
        for (size_t i = 0; multi && i < devs.size(); ++i) {
            const DeviceView& d = devs[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::Text("%s  (%s)%s", d.name.c_str(), d.ip.c_str(), d.authenticated ? "  paired" : "");
            ImGui::SameLine(0, 20);
            ImGui::TextColored(d.controlling ? col::green : d.conflict ? col::red : col::dim, "%s",
                d.conflict ? "waiting: another Main phone is driving" : d.controlling ? "driving" : d.role == DeviceRole::Unassigned ? "no role: ignored" : "connected");
            int role = static_cast<int>(d.role); ImGui::SetNextItemWidth(200);
            if (ImGui::Combo("Role", &role, "Not assigned\0Main controller\0Button panel\0Dashboard\0Head tracking\0")) c.hub.devices.assign(d.id, static_cast<DeviceRole>(role), d.panelMask);
            ImGui::SameLine(0, 20);
            if (ImGui::SmallButton("Disconnect (10 s)")) c.hub.devices.kick(d.id);
            ImGui::SameLine();
            if (ImGui::SmallButton("Forget role")) c.hub.devices.forget(d.id);
            if (d.role == DeviceRole::Panel) {
                uint32_t mask = d.panelMask; bool changed = false;
                for (int b = 0; b < 14; ++b) {
                    bool on = (mask >> b) & 1; if (b) ImGui::SameLine();
                    if (ImGui::Checkbox(kBtn[b], &on)) { mask = on ? (mask | (1u << b)) : (mask & ~(1u << b)); changed = true; }
                }
                if (changed) c.hub.devices.assign(d.id, DeviceRole::Panel, mask);
            }
            ImGui::PopID();
        }
        endPanel();
    }

    {
        beginPanel("head", ImVec2(W, 200), "HEAD TRACKING (OpenTrack)");
        HeadTrackStatus hs = c.hub.head.status();
        bool on = hs.enabled; int port = hs.port; bool changed = false;
        changed |= toggle("Forward the phone's head tracking to OpenTrack", &on);
        ImGui::SetNextItemWidth(120);
        if (ImGui::InputInt("OpenTrack UDP port", &port)) { port = std::clamp(port, 1, 65535); changed = true; }
        if (changed) c.hub.head.configure(on, port);
        if (!hs.enabled) label("Off. In OpenTrack choose Input: \"UDP over network\" and use the same port (its default is 4242), then turn this on and start head tracking in the phone app.");
        else if (hs.received == 0) label("Waiting for the phone: in the phone app turn head tracking on. Mount the phone on your head or headset; a phone on a desk cannot follow your head.");
        else ImGui::Text("Poses from the phone: %llu   sent to OpenTrack: %llu   last pose %.0f ms ago", static_cast<unsigned long long>(hs.received), static_cast<unsigned long long>(hs.sent), hs.lastRxAgeMs);
        if (!hs.error.empty()) ImGui::TextColored(col::red, "%s", hs.error.c_str());
        label("Sends yaw, pitch and roll only (the phone has no way to measure position). When tracking is lost OpenTrack keeps its last pose.");
        endPanel();
    }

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
            heldKey(any, pressed);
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

void setStudioPage(int page) { g_page = std::clamp(page, 0, PCount - 1); }

bool studioOpenPage(const char* name) {
    std::string n = name ? name : "";
    for (auto& ch : n) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    for (int i = 0; i < PCount; ++i) {
        std::string k = kPageNames[i];
        for (auto& ch : k) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (k == n) { g_page = i; return true; }
    }
    return false;
}
void studioAnalyze(const std::string& path) { g_analyzeRequest = path; g_page = PAnalyzer; }

void drawStudio(StudioContext& c) {
    g_big = c.fontBig; g_huge = c.fontHuge; g_small = c.fontSmall; g_title = c.fontTitle;
    Live L;
    L.s = c.state.snapshot();
    { std::string who; while (c.hub.takePaired(who)) c.log.add("Phone paired: " + who); }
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
    case PSessions: pageSessions(c, L); break;
    case PAnalyzer: pageAnalyzer(c, L); break;
    }
    ImGui::EndChild();
    ImGui::End();
}

} // namespace vs

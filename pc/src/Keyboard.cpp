#include "Keyboard.h"
#include "net/ProtocolV2.h"

#ifdef _WIN32
#include <windows.h>
#else
#include "linux/VkKeys.h"
#endif
#include <algorithm>
#include <chrono>
#include <cmath>

namespace vs {

namespace {

const char* kCarNames[kKeyActionCount] = {
    "Steer left", "Steer right", "(pitch fwd)", "(pitch back)", "(rudder left)", "(rudder right)", "Gas", "Brake",
    "Handbrake (A)", "B", "X", "Look back (Y)", "Gear down (LB)", "Gear up (RB)", "Back", "Pause (Start)",
    "D-pad up", "D-pad down", "D-pad left", "D-pad right", "Horn (L-stick)", "R-stick click"};
const char* kPlaneNames[kKeyActionCount] = {
    "Roll left", "Roll right", "Pitch: push (nose down)", "Pitch: pull (nose up)", "Rudder left", "Rudder right",
    "Throttle", "Wheel brakes",
    "A", "Trim down (B)", "Gear (X)", "Trim up (Y)", "LB", "RB", "Back", "Pause (Start)",
    "Flaps up (D-up)", "Flaps down (D-down)", "D-pad left", "D-pad right", "L-stick click", "Spoilers (R-stick)"};

const wchar_t* kIniKeys[kKeyActionCount] = {
    L"steerLeft", L"steerRight", L"pitchForward", L"pitchBack", L"rudderLeft", L"rudderRight", L"gas", L"brake",
    L"btnA", L"btnB", L"btnX", L"btnY", L"btnLB", L"btnRB", L"btnBack", L"btnStart",
    L"dUp", L"dDown", L"dLeft", L"dRight", L"lThumb", L"rThumb"};

// Button bit for each button action (0 for axis actions).
constexpr uint32_t kBits[kKeyActionCount] = {
    0, 0, 0, 0, 0, 0, 0, 0,
    BtnA, BtnB, BtnX, BtnY, BtnLB, BtnRB, BtnBack, BtnStart,
    BtnDUp, BtnDDown, BtnDLeft, BtnDRight, BtnLThumb, BtnRThumb};

/** Pulse-width: hold the key for `amount` of every 100 ms. Small amounts are ignored, large ones held. */
bool pulse(float amount, double phase) {
    if (amount < 0.08f) return false;
    if (amount > 0.92f) return true;
    return phase < amount;
}

} // namespace

const char* actionName(int mode, int action) {
    return (mode == 1 ? kPlaneNames : kCarNames)[action];
}

void KeyMap::setDefaults() {
    uint16_t* c = vk[0];
    std::fill(c, c + kKeyActionCount, uint16_t(0));
    c[KSteerLeft] = 'A'; c[KSteerRight] = 'D'; c[KGas] = 'W'; c[KBrake] = 'S';
    c[KBtnA] = VK_SPACE; c[KBtnY] = 'C'; c[KBtnLB] = 'Q'; c[KBtnRB] = 'E'; c[KBtnBack] = 'V';
    c[KBtnStart] = VK_ESCAPE; c[KBtnX] = 'R'; c[KBtnB] = VK_LSHIFT; c[KDUp] = 'L'; c[KLThumb] = 'H';

    uint16_t* p = vk[1];
    std::fill(p, p + kKeyActionCount, uint16_t(0));
    p[KSteerLeft] = VK_LEFT; p[KSteerRight] = VK_RIGHT; p[KPitchForward] = VK_UP; p[KPitchBack] = VK_DOWN;
    p[KRudderLeft] = 'Z'; p[KRudderRight] = 'X'; p[KGas] = 'W'; p[KBrake] = 'B';
    p[KBtnX] = 'G'; p[KBtnY] = VK_NUMPAD7; p[KBtnB] = VK_NUMPAD1; p[KDUp] = VK_F6; p[KDDown] = VK_F7;
    p[KBtnStart] = VK_ESCAPE; p[KRThumb] = VK_OEM_2;
}

#ifdef _WIN32   // Linux versions of load/save/keyName/set: linux/KeyboardLinux.cpp
void KeyMap::load(const std::wstring& ini) {
    setDefaults();
    for (int m = 0; m < 2; ++m)
        for (int a = 0; a < kKeyActionCount; ++a)
            vk[m][a] = static_cast<uint16_t>(GetPrivateProfileIntW(m ? L"keys.plane" : L"keys.car", kIniKeys[a], vk[m][a], ini.c_str()));
}

void KeyMap::save(const std::wstring& ini) const {
    for (int m = 0; m < 2; ++m)
        for (int a = 0; a < kKeyActionCount; ++a)
            WritePrivateProfileStringW(m ? L"keys.plane" : L"keys.car", kIniKeys[a], std::to_wstring(vk[m][a]).c_str(), ini.c_str());
}

std::string keyName(uint16_t vk) {
    if (!vk) return "-";
    switch (vk) {  // names GetKeyNameText gets wrong or leaves ambiguous
    case VK_LEFT: return "Left"; case VK_RIGHT: return "Right"; case VK_UP: return "Up"; case VK_DOWN: return "Down";
    case VK_LSHIFT: return "Left Shift"; case VK_RSHIFT: return "Right Shift";
    case VK_LCONTROL: return "Left Ctrl"; case VK_RCONTROL: return "Right Ctrl";
    case VK_LMENU: return "Left Alt"; case VK_RMENU: return "Right Alt";
    default: break;
    }
    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
    LONG lparam = static_cast<LONG>((sc & 0xFF) << 16);
    if ((sc & 0xFF00) == 0xE000) lparam |= 1 << 24;
    wchar_t name[64] = {};
    if (GetKeyNameTextW(lparam, name, 64) > 0) {
        char out[64] = {};
        WideCharToMultiByte(CP_UTF8, 0, name, -1, out, sizeof out, nullptr, nullptr);
        return out;
    }
    return "Key " + std::to_string(vk);
}

void KeyboardOut::set(uint16_t vk, bool down) {
    if (!vk || vk > 255 || down_[vk] == down) return;
    down_[vk] = down;
    // Scan codes, not virtual keys: many games (DirectInput / raw input) only see scan codes.
    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wScan = static_cast<WORD>(sc & 0xFF);
    in.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0 : KEYEVENTF_KEYUP);
    if ((sc & 0xFF00) == 0xE000) in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    SendInput(1, &in, sizeof in);
}
#endif

std::vector<uint8_t> keysPayload(int outputMode, const KeyMap& map) {
    v2::Writer w;
    w.u8(static_cast<uint8_t>(outputMode)).u8(kKeyActionCount);
    for (int m = 0; m < 2; ++m)
        for (int a = 0; a < kKeyActionCount; ++a) w.str(map.vk[m][a] ? keyName(map.vk[m][a]).substr(0, 16) : "");
    return w.bytes();
}

void KeyboardOut::releaseAll() {
    for (int vk = 1; vk < 256; ++vk) if (down_[vk]) set(static_cast<uint16_t>(vk), false);
}

void KeyboardOut::update(const Packet& p, const KeyMap& map, bool live) {
    if (!live) { releaseAll(); return; }
    const int mode = p.mode == 1 ? 1 : 0;
    const uint16_t* k = map.vk[mode];
    using namespace std::chrono;
    double phase = (duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count() % 100) / 100.0;

    float steer = p.steer / 32767.0f, pitch = p.pitch / 32767.0f, rudder = p.rudder / 32767.0f;
    float gas = p.throttle / 65535.0f, brake = p.brake / 65535.0f;

    // Several actions may share a key: OR them together before touching the keyboard.
    bool want[256] = {};
    auto press = [&](int action, bool on) { if (on && k[action] && k[action] < 256) want[k[action]] = true; };
    press(KSteerLeft, pulse(-steer, phase));
    press(KSteerRight, pulse(steer, phase));
    press(KPitchForward, pulse(pitch, phase));
    press(KPitchBack, pulse(-pitch, phase));
    press(KRudderLeft, pulse(-rudder, phase));
    press(KRudderRight, pulse(rudder, phase));
    if (p.mode == 2) {
        // Shooter: walk with W/S from the move stick. Fire/aim need a mouse, so the triggers aren't sent as keys.
        if (pulse(pitch, phase)) want['W'] = true;
        if (pulse(-pitch, phase)) want['S'] = true;
    } else {
        press(KGas, pulse(gas, phase));
        press(KBrake, pulse(brake, phase));
    }
    for (int a = KBtnA; a < kKeyActionCount; ++a) press(a, (p.buttons & kBits[a]) != 0);

    // Release first, then press, so a key moving between actions isn't left stuck.
    for (int vk = 1; vk < 256; ++vk) if (down_[vk] && !want[vk]) set(static_cast<uint16_t>(vk), false);
    for (int vk = 1; vk < 256; ++vk) if (want[vk] && !down_[vk]) set(static_cast<uint16_t>(vk), true);
}

} // namespace vs

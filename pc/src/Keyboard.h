#pragma once
// Keyboard output: for games that don't support controllers. Turns the phone's input into key presses.
// Analog inputs (steer 40%, gas 70%...) are "pulsed": the key is held for that share of every 100 ms,
// which is how keyboard-only racing games get partial steering.
#include "Protocol.h"
#include <cstdint>
#include <string>
#include <vector>

namespace vs {

enum class OutputMode : int { Controller = 0, Keyboard = 1, Both = 2 };

enum KeyAction : int {
    KSteerLeft, KSteerRight, KPitchForward, KPitchBack, KRudderLeft, KRudderRight, KGas, KBrake,
    KBtnA, KBtnB, KBtnX, KBtnY, KBtnLB, KBtnRB, KBtnBack, KBtnStart,
    KDUp, KDDown, KDLeft, KDRight, KLThumb, KRThumb,
    kKeyActionCount
};

/** Display name of an action for the given mode (0 car, 1 plane). */
const char* actionName(int mode, int action);

struct KeyMap {
    uint16_t vk[2][kKeyActionCount] = {};   // [mode][action] -> Windows virtual-key code, 0 = unbound
    void setDefaults();
    void load(const std::wstring& ini);
    void save(const std::wstring& ini) const;
};

/** Human-readable key name, e.g. "W", "Left", "Space". */
std::string keyName(uint16_t vk);

/** KEYS message (SPEC-v2 2.8): output mode, action count, then the key names of the car and plane maps. */
std::vector<uint8_t> keysPayload(int outputMode, const KeyMap& map);

class KeyboardOut {
public:
    ~KeyboardOut() { releaseAll(); }
    /** Call ~250x/s. live=false releases everything. */
    void update(const Packet& p, const KeyMap& map, bool live);
    void releaseAll();

private:
    void set(uint16_t vk, bool down);
    bool down_[256] = {};
};

} // namespace vs

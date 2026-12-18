#include "Gamepad.h"
#include "InputState.h"

#include <windows.h>
#include <ViGEm/Client.h>
#include <algorithm>

namespace vs {

namespace {
PVIGEM_CLIENT C(void* p) { return static_cast<PVIGEM_CLIENT>(p); }
PVIGEM_TARGET T(void* p) { return static_cast<PVIGEM_TARGET>(p); }

SHORT stick(int v) { return static_cast<SHORT>(std::clamp(v, -32767, 32767)); }
BYTE trigger(uint16_t v) { return static_cast<BYTE>(v >> 8); }

constexpr struct { uint32_t bit; USHORT xusb; } kButtons[] = {
    {BtnA, XUSB_GAMEPAD_A}, {BtnB, XUSB_GAMEPAD_B}, {BtnX, XUSB_GAMEPAD_X}, {BtnY, XUSB_GAMEPAD_Y},
    {BtnLB, XUSB_GAMEPAD_LEFT_SHOULDER}, {BtnRB, XUSB_GAMEPAD_RIGHT_SHOULDER},
    {BtnBack, XUSB_GAMEPAD_BACK}, {BtnStart, XUSB_GAMEPAD_START},
    {BtnDUp, XUSB_GAMEPAD_DPAD_UP}, {BtnDDown, XUSB_GAMEPAD_DPAD_DOWN},
    {BtnDLeft, XUSB_GAMEPAD_DPAD_LEFT}, {BtnDRight, XUSB_GAMEPAD_DPAD_RIGHT},
    {BtnLThumb, XUSB_GAMEPAD_LEFT_THUMB}, {BtnRThumb, XUSB_GAMEPAD_RIGHT_THUMB},
};
} // namespace

// ViGEm calls this whenever the game changes the controller's vibration.
VOID CALLBACK onRumble(PVIGEM_CLIENT, PVIGEM_TARGET, UCHAR large, UCHAR small, UCHAR /*led*/, LPVOID user) {
    if (user) static_cast<InputState*>(user)->setRumble(large, small);
}

Gamepad::~Gamepad() {
    if (pad_) {
        vigem_target_x360_unregister_notification(T(pad_));
        vigem_target_remove(C(client_), T(pad_));
        vigem_target_free(T(pad_));
    }
    if (client_) {
        vigem_disconnect(C(client_));
        vigem_free(C(client_));
    }
}

bool Gamepad::connect(InputState* rumbleSink) {
    sink_ = rumbleSink;
    client_ = vigem_alloc();
    if (!client_) { error_ = "Out of memory"; return false; }
    VIGEM_ERROR err = vigem_connect(C(client_));
    if (!VIGEM_SUCCESS(err)) {
        error_ = "ViGEmBus driver not found. Install it from github.com/nefarius/ViGEmBus/releases";
        vigem_free(C(client_));
        client_ = nullptr;
        return false;
    }
    PVIGEM_TARGET pad = vigem_target_x360_alloc();
    err = vigem_target_add(C(client_), pad);
    if (!VIGEM_SUCCESS(err)) {
        error_ = "Could not create the virtual Xbox 360 controller";
        vigem_target_free(pad);
        return false;
    }
    pad_ = pad;
    if (sink_) vigem_target_x360_register_notification(C(client_), pad, &onRumble, sink_);
    // A new virtual pad delivers nothing to Windows until its report *changes*. Until then games read
    // leftover garbage (on this PC: left stick slightly down-left, which Slow Roads took as "reverse").
    // An all-zero "centered" report doesn't count as a change, so nudge one value and then center it.
    for (int i = 0; i < 3; ++i) {
        XUSB_REPORT nudge;
        XUSB_REPORT_INIT(&nudge);
        nudge.sThumbLX = 1;
        vigem_target_x360_update(C(client_), pad, nudge);
        Sleep(30);
        update(neutralPacket(), {});
        Sleep(30);
    }
    return true;
}

void Gamepad::update(const Packet& p, const Mapping& m) {
    if (!pad_) return;
    XUSB_REPORT r;
    XUSB_REPORT_INIT(&r);
    if (p.mode == static_cast<uint8_t>(Mode::Shooter)) {
        // Shooter: left stick moves, right stick aims, RT fires, LT aims down sights. Profile pitch/rudder options don't apply.
        r.sThumbLX = stick(p.steer);
        r.sThumbLY = stick(p.pitch);
        r.sThumbRX = stick(p.rudder);
        r.sThumbRY = stick(p.aimY);
        r.bRightTrigger = trigger(p.throttle);
        r.bLeftTrigger = trigger(p.brake);
        for (auto& b : kButtons)
            if (p.buttons & b.bit) r.wButtons |= b.xusb;
        vigem_target_x360_update(C(client_), T(pad_), r);
        return;
    }
    r.sThumbLX = stick(p.steer);
    // Positive pitch = phone top tilted away (yoke pushed forward) = stick up = nose down, like a real plane.
    r.sThumbLY = stick(m.invertPitch ? -p.pitch : p.pitch);
    r.bRightTrigger = trigger(p.throttle);
    r.bLeftTrigger = trigger(p.brake);
    for (auto& b : kButtons)
        if (p.buttons & b.bit) r.wButtons |= b.xusb;
    if (m.rudderOnRightStick) {
        r.sThumbRX = stick(p.rudder);
    } else {
        if (p.rudder < -16000) r.wButtons |= XUSB_GAMEPAD_LEFT_SHOULDER;
        if (p.rudder > 16000) r.wButtons |= XUSB_GAMEPAD_RIGHT_SHOULDER;
    }
    vigem_target_x360_update(C(client_), T(pad_), r);
}

} // namespace vs

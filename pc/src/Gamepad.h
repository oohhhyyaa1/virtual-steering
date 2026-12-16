#pragma once
// Virtual Xbox 360 controller through the ViGEmBus driver.
#include "Protocol.h"
#include <string>

namespace vs {

class InputState;

struct Mapping {
    bool invertPitch = false;
    bool rudderOnRightStick = true;  // otherwise rudder drives LB/RB digitally
};

class Gamepad {
public:
    Gamepad() = default;
    ~Gamepad();
    Gamepad(const Gamepad&) = delete;
    Gamepad& operator=(const Gamepad&) = delete;

    // false + error() if the ViGEmBus driver is missing. Game rumble is forwarded to rumbleSink.
    bool connect(InputState* rumbleSink = nullptr);
    void update(const Packet& p, const Mapping& m);
    bool connected() const { return pad_ != nullptr; }
    const std::string& error() const { return error_; }

private:
    void* client_ = nullptr;  // PVIGEM_CLIENT
    InputState* sink_ = nullptr;
    void* pad_ = nullptr;     // PVIGEM_TARGET
    std::string error_;
};

} // namespace vs

#pragma once
// Linux: virtual Xbox 360 controller through /dev/uinput (no driver to install). It reports the same
// name and USB ids as a real pad, so Steam, SDL and Proton games treat it as an Xbox 360 controller.
// Game rumble (force feedback) is read back and forwarded to the phone through InputState.
#include "Gamepad.h"   // Mapping
#include "Protocol.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace vs {

class InputState;

class UinputPad {
public:
    ~UinputPad();
    bool connect(InputState* rumbleSink);
    void update(const Packet& p, const Mapping& m);
    const std::string& error() const { return error_; }

private:
    void rumbleLoop();
    int fd_ = -1;
    InputState* sink_ = nullptr;
    std::string error_;
    std::thread ff_;
    std::atomic<bool> running_{false};
    std::mutex writeMu_;
    std::atomic<bool> writeFailedLogged_{false};
    // last report, so only changes are written
    int last_[32] = {};
    bool first_ = true;
};

} // namespace vs

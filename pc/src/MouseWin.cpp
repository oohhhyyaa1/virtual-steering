// Windows: the virtual mouse through SendInput. Injected input reaches games that read the normal Windows mouse messages or Raw Input; some
// games and anti-cheat systems ignore or block injected input, and a game running as administrator ignores it unless this app does too.
#include "MouseOut.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace vs {

namespace {
class WinMouse : public MouseSink {
public:
    void move(int dx, int dy) override {
        INPUT in{};
        in.type = INPUT_MOUSE;
        in.mi.dx = dx; in.mi.dy = dy;
        in.mi.dwFlags = MOUSEEVENTF_MOVE;   // relative
        SendInput(1, &in, sizeof in);
    }
    void button(int id, bool down) override {
        INPUT in{};
        in.type = INPUT_MOUSE;
        switch (id) {
            case MbLeft: in.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP; break;
            case MbRight: in.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP; break;
            case MbMiddle: in.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP; break;
            case MbX1: in.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP; in.mi.mouseData = XBUTTON1; break;
            case MbX2: in.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP; in.mi.mouseData = XBUTTON2; break;
            default: return;
        }
        SendInput(1, &in, sizeof in);
    }
};
} // namespace

std::unique_ptr<MouseSink> makeSystemMouse(std::string*) { return std::make_unique<WinMouse>(); }

} // namespace vs

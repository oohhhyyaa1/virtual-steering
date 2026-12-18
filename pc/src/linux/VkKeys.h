#pragma once
// Windows virtual-key codes (how key bindings are stored, so profiles work on both systems) and their
// Linux input key codes and names.
#include <linux/input-event-codes.h>
#include <cstdint>

#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_NUMPAD0 0x60
#define VK_NUMPAD1 0x61
#define VK_NUMPAD7 0x67
#define VK_F1 0x70
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE

namespace vs {

struct VkKey { uint16_t vk; uint16_t code; const char* name; };

inline const VkKey* vkTable(int& count) {
    static const VkKey t[] = {
        {'A', KEY_A, "A"}, {'B', KEY_B, "B"}, {'C', KEY_C, "C"}, {'D', KEY_D, "D"}, {'E', KEY_E, "E"}, {'F', KEY_F, "F"},
        {'G', KEY_G, "G"}, {'H', KEY_H, "H"}, {'I', KEY_I, "I"}, {'J', KEY_J, "J"}, {'K', KEY_K, "K"}, {'L', KEY_L, "L"},
        {'M', KEY_M, "M"}, {'N', KEY_N, "N"}, {'O', KEY_O, "O"}, {'P', KEY_P, "P"}, {'Q', KEY_Q, "Q"}, {'R', KEY_R, "R"},
        {'S', KEY_S, "S"}, {'T', KEY_T, "T"}, {'U', KEY_U, "U"}, {'V', KEY_V, "V"}, {'W', KEY_W, "W"}, {'X', KEY_X, "X"},
        {'Y', KEY_Y, "Y"}, {'Z', KEY_Z, "Z"},
        {'0', KEY_0, "0"}, {'1', KEY_1, "1"}, {'2', KEY_2, "2"}, {'3', KEY_3, "3"}, {'4', KEY_4, "4"}, {'5', KEY_5, "5"},
        {'6', KEY_6, "6"}, {'7', KEY_7, "7"}, {'8', KEY_8, "8"}, {'9', KEY_9, "9"},
        {VK_BACK, KEY_BACKSPACE, "Backspace"}, {VK_TAB, KEY_TAB, "Tab"}, {VK_RETURN, KEY_ENTER, "Enter"},
        {VK_ESCAPE, KEY_ESC, "Esc"}, {VK_SPACE, KEY_SPACE, "Space"},
        {VK_PRIOR, KEY_PAGEUP, "Page Up"}, {VK_NEXT, KEY_PAGEDOWN, "Page Down"}, {VK_END, KEY_END, "End"}, {VK_HOME, KEY_HOME, "Home"},
        {VK_LEFT, KEY_LEFT, "Left"}, {VK_UP, KEY_UP, "Up"}, {VK_RIGHT, KEY_RIGHT, "Right"}, {VK_DOWN, KEY_DOWN, "Down"},
        {VK_INSERT, KEY_INSERT, "Insert"}, {VK_DELETE, KEY_DELETE, "Delete"},
        {VK_SHIFT, KEY_LEFTSHIFT, "Shift"}, {VK_CONTROL, KEY_LEFTCTRL, "Ctrl"}, {VK_MENU, KEY_LEFTALT, "Alt"},
        {VK_LSHIFT, KEY_LEFTSHIFT, "Left Shift"}, {VK_RSHIFT, KEY_RIGHTSHIFT, "Right Shift"},
        {VK_LCONTROL, KEY_LEFTCTRL, "Left Ctrl"}, {VK_RCONTROL, KEY_RIGHTCTRL, "Right Ctrl"},
        {VK_LMENU, KEY_LEFTALT, "Left Alt"}, {VK_RMENU, KEY_RIGHTALT, "Right Alt"},
        {VK_NUMPAD0, KEY_KP0, "Num 0"}, {VK_NUMPAD0 + 1, KEY_KP1, "Num 1"}, {VK_NUMPAD0 + 2, KEY_KP2, "Num 2"},
        {VK_NUMPAD0 + 3, KEY_KP3, "Num 3"}, {VK_NUMPAD0 + 4, KEY_KP4, "Num 4"}, {VK_NUMPAD0 + 5, KEY_KP5, "Num 5"},
        {VK_NUMPAD0 + 6, KEY_KP6, "Num 6"}, {VK_NUMPAD0 + 7, KEY_KP7, "Num 7"}, {VK_NUMPAD0 + 8, KEY_KP8, "Num 8"},
        {VK_NUMPAD0 + 9, KEY_KP9, "Num 9"},
        {VK_F1, KEY_F1, "F1"}, {VK_F1 + 1, KEY_F2, "F2"}, {VK_F1 + 2, KEY_F3, "F3"}, {VK_F1 + 3, KEY_F4, "F4"},
        {VK_F1 + 4, KEY_F5, "F5"}, {VK_F1 + 5, KEY_F6, "F6"}, {VK_F1 + 6, KEY_F7, "F7"}, {VK_F1 + 7, KEY_F8, "F8"},
        {VK_F1 + 8, KEY_F9, "F9"}, {VK_F1 + 9, KEY_F10, "F10"}, {VK_F1 + 10, KEY_F11, "F11"}, {VK_F1 + 11, KEY_F12, "F12"},
        {VK_OEM_1, KEY_SEMICOLON, ";"}, {VK_OEM_PLUS, KEY_EQUAL, "="}, {VK_OEM_COMMA, KEY_COMMA, ","},
        {VK_OEM_MINUS, KEY_MINUS, "-"}, {VK_OEM_PERIOD, KEY_DOT, "."}, {VK_OEM_2, KEY_SLASH, "/"}, {VK_OEM_3, KEY_GRAVE, "`"},
        {VK_OEM_4, KEY_LEFTBRACE, "["}, {VK_OEM_5, KEY_BACKSLASH, "\\"}, {VK_OEM_6, KEY_RIGHTBRACE, "]"}, {VK_OEM_7, KEY_APOSTROPHE, "'"},
    };
    count = static_cast<int>(sizeof t / sizeof t[0]);
    return t;
}

inline const VkKey* vkFind(uint16_t vk) {
    int n; const VkKey* t = vkTable(n);
    for (int i = 0; i < n; ++i) if (t[i].vk == vk) return &t[i];
    return nullptr;
}

} // namespace vs

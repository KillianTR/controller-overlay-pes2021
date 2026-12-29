// Controller Overlay - created by Vznum
// Reads the controller on its own thread: DualSense / DualShock 4 over HID, anything else over XInput.
// Passive only: nothing is ever written to the controller, and the game keeps its own copy of every report.
#pragma once
#include <windows.h>
#include <stdint.h>

enum Button { B_CROSS, B_CIRCLE, B_SQUARE, B_TRIANGLE, B_L1, B_R1, B_CREATE, B_OPTIONS, B_L3, B_R3,
              B_UP, B_DOWN, B_LEFT, B_RIGHT, B_PS, B_TOUCHPAD, B_COUNT };

struct Pad {
    uint32_t buttons;           // one bit per Button
    float lx, ly, rx, ry;       // -1..1, y down
    float l2, r2;               // 0..1
    struct { bool on; float x, y; } touch[2];
};

enum PadSource { SRC_NONE, SRC_DUALSENSE, SRC_DUALSHOCK4, SRC_XINPUT };

// Decodes one HID report; false when it is not an input report we know.
bool pad_decode(uint16_t pid, const uint8_t* r, unsigned len, Pad* out);

void pad_start();                                          // first call starts the thread
// Latest state. Buttons tapped since the previous call are included, so short taps are never lost.
// With 0 it only tells which controller is in use.
PadSource pad_read(Pad* out);
void pad_watch_key(int vkey);                              // on/off hotkey
unsigned pad_key_presses();                                // hotkey presses since the last call

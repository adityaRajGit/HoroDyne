#pragma once
// The watch as a Bluetooth mouse (docs/bluetooth-mouse.md). Bluetooth is on only while the Mouse app
// is open: the main loop calls mouseStart() and mouseStop(), and mouseUpdate() on every pass.
// Call everything here from the loop task.
#include <Arduino.h>

enum MouseState : uint8_t {
    MOUSE_OFF,
    MOUSE_FAILED,      // Bluetooth or the gyroscope didn't start; mouseStop() clears it
    MOUSE_STARTING,
    MOUSE_UNPAIRED,    // no computer saved, and nobody asked to pair
    MOUSE_PAIRING,     // visible to new computers
    MOUSE_CODE,        // show mouseCode(): the user types it on the computer
    MOUSE_SEARCHING,   // waiting for a saved computer
    MOUSE_LINKING,     // connected, not encrypted yet
    MOUSE_READY
};

enum MouseHint : uint8_t {
    MHINT_NONE,
    MHINT_TAP_PAIR,    // a new computer was refused: PAIR wasn't tapped
    MHINT_REMOVE,      // the computer still has an old pairing the watch has forgotten
    MHINT_BAD_CODE     // pairing failed or ran out of time
};

enum MouseButton : uint8_t { MB_LEFT = 1, MB_RIGHT = 2 };

bool       mouseStart();              // blocks for a moment while the radio starts
void       mouseStop();               // releases held buttons, then switches Bluetooth and the gyroscope off
bool       mouseOn();                 // between the two: Wi-Fi has to stay off
void       mouseUpdate(bool move);    // reads the motion and sends it; move = false holds the pointer still
MouseState mouseState();
MouseHint  mouseHint();
uint32_t   mouseCode();               // 0..999999, for MOUSE_CODE
uint8_t    mousePaired();             // computers saved, up to 3
bool       mouseSteady();             // the gyroscope's drift is known; until then ask to hold still
uint32_t   mouseLastMoveMs();         // millis() of the last pointer movement sent
void       mouseButton(MouseButton b, bool down);
void       mousePair();               // let a new computer in for MOUSE_PAIR_MS
void       mouseForgetAll();
void       mouseDebugPrint();         // "mouse" over serial
void       mouseDebugCycle(int n);    // "mcycle": on and off n times, printing free memory

#pragma once
// Turns the watch's motion into pointer movement. Plain maths, no hardware: test/test_mouse_motion.cpp.
// All vectors are in the motion chip's own axes.
#include <stdint.h>

// Where the watch is, which decides what counts as pointing up. The case sits along the arm, so on a
// wrist the hand is beside the screen's right (left wrist) or left edge (right wrist); held like a
// remote control, the top edge points at the computer.
enum MouseHold : uint8_t { HOLD_LEFT_WRIST, HOLD_RIGHT_WRIST, HOLD_IN_HAND, HOLD_COUNT };

void mmReset(MouseHold hold);                                // forgets movement, keeps the drift it has learned
void mmFeed(const float dps[3], const float g[3], float dt); // one reading, dt seconds after the last
void mmFreeze(float seconds);                                // hold the pointer still from now on: a press jolts the watch
bool mmTake(int16_t &dx, int16_t &dy);                       // whole pixels since the last mmTake; false = none
void mmPutBack(int16_t dx, int16_t dy);                      // they couldn't be sent: keep them for the next try
bool mmSteady();                                             // the drift is known

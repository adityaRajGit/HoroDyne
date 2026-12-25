#pragma once
// Motion: one-shot animations, stepped loops and touch feedback, inside the motion budget of
// docs/superpowers/specs/2026-11-12-animations-design.md (§3). UI layer only.
#include <lvgl.h>

// M6/M8: false in Low Power Mode, on battery at or below BAT_WARN_PCT, and while the screen is dimmed.
// Every helper below checks it and jumps to the end value when it is false.
bool motionOn();
void motionSetDimmed(bool dimmed);   // uiDim() calls this

// M3: true only while a builder runs for real navigation or a wake after >= BACK_TO_FACE_MS asleep,
// never for uiRefresh() rebuilds. Defined in ui.cpp.
bool uiEntering();

// A one-shot animation of obj, bound to it (deleting obj deletes the animation).
// Without motion it calls exec(obj, to) at once.
void motionValue(lv_obj_t *obj, lv_anim_exec_xcb_t exec, int32_t from, int32_t to, uint32_t ms,
                 uint32_t delay = 0, lv_anim_path_cb_t path = lv_anim_path_ease_out);

// For builders and RefreshFns that set a value every second: animates from `from` while the screen
// is entering (uiEntering() and motionOn()), otherwise sets `to` directly, unless an animation of
// the same exec on obj is still running (so the refresh doesn't fight it).
void motionEnter(lv_obj_t *obj, lv_anim_exec_xcb_t exec, int32_t from, int32_t to, uint32_t ms,
                 uint32_t delay = 0, lv_anim_path_cb_t path = lv_anim_path_ease_out);

// Common execs, usable with the two helpers above.
void motionExecArc(void *arc, int32_t v);      // lv_arc_set_value (a uiRing: 0..1000)
void motionExecCount(void *label, int32_t v);  // fmtThousands through uiSetText
void motionExecOpa(void *obj, int32_t v);      // style opa
void motionExecWidth(void *obj, int32_t v);
void motionExecScale(void *obj, int32_t v);    // transform scale about the centre, 256 = 100 %

// Shorthands
void motionArc(lv_obj_t *ring, int32_t permille);   // motionEnter 0 -> permille, MOTION_SLOW_MS
void motionCount(lv_obj_t *label, uint32_t to);      // motionEnter 0 -> to, MOTION_SLOW_MS
// Bars standing on their bottom edge rise from 2 px to heights[i], `stagger` ms apart (A1).
void motionBars(lv_obj_t **bars, const int *heights, int n, uint32_t stagger);

// M4: stepped loops for something really ongoing, at <= fps frames a second, bound to obj.
// Calling motionLoop again for a running (or capped) loop does nothing, so RefreshFns may call it
// every second. On battery a loop ends itself after MOTION_LOOP_MAX_MS and stays ended until
// motionLoopStop(obj) or obj is deleted.
enum MotionLoop : uint8_t { LOOP_SPIN, LOOP_BREATHE, LOOP_FLASH };
void motionLoop(lv_obj_t *obj, MotionLoop kind, uint8_t fps);
void motionLoopStop(lv_obj_t *obj);   // ends it and puts the object back as it was
void motionStopAll();                 // every loop: on dim and when leaving a screen

// U1: press feedback for a uiButton (dim to 70 %, and shrink 4 % when small), eased over
// MOTION_FAST_MS when motion is on.
void motionPressStyle(lv_obj_t *btn, bool small);

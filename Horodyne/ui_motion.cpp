// Motion helpers: the animation budget of docs/superpowers/specs/2026-11-12-animations-design.md.
#include "ui_motion.h"
#include "ui_internal.h"
#include "svc_settings.h"
#include "hal_battery.h"

static bool dimmed = false;

static bool onBattery() { return battery.present && !battery.charging; }

bool motionOn() {
    if (dimmed || settings.lowPower) return false;
    return !(onBattery() && battery.percent <= BAT_WARN_PCT);   // the charger turns everything back on
}

void motionSetDimmed(bool d) {
    dimmed = d;
    if (d) motionStopAll();
}

// ----- one-shots -------------------------------------------------------------------------
void motionValue(lv_obj_t *obj, lv_anim_exec_xcb_t exec, int32_t from, int32_t to, uint32_t ms,
                 uint32_t delay, lv_anim_path_cb_t path) {
    if (!obj) return;
    if (!motionOn() || from == to) { lv_anim_delete(obj, exec); exec(obj, to); return; }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_path_cb(&a, path);
    lv_anim_start(&a);   // early apply: `from` is shown at once, even during the delay
}

void motionEnter(lv_obj_t *obj, lv_anim_exec_xcb_t exec, int32_t from, int32_t to, uint32_t ms,
                 uint32_t delay, lv_anim_path_cb_t path) {
    if (!obj) return;
    if (uiEntering() && motionOn()) motionValue(obj, exec, from, to, ms, delay, path);
    else if (!lv_anim_get(obj, exec)) exec(obj, to);
}

void motionExecArc(void *o, int32_t v) { lv_arc_set_value((lv_obj_t *)o, v); }

void motionExecCount(void *o, int32_t v) {
    char b[16];
    fmtThousands(b, sizeof(b), (uint32_t)(v < 0 ? 0 : v));
    uiSetText((lv_obj_t *)o, b);
}

void motionExecOpa(void *o, int32_t v) { lv_obj_set_style_opa((lv_obj_t *)o, (lv_opa_t)LV_CLAMP(0, v, 255), 0); }

void motionExecWidth(void *o, int32_t v) { lv_obj_set_width((lv_obj_t *)o, v); }

void motionExecScale(void *o, int32_t v) {
    lv_obj_t *obj = (lv_obj_t *)o;
    lv_obj_set_style_transform_pivot_x(obj, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(obj, LV_PCT(50), 0);
    lv_obj_set_style_transform_scale(obj, v, 0);
}

// A bar standing on its bottom edge: keeps y + height fixed.
static void execBarHeight(void *o, int32_t v) {
    lv_obj_t *obj = (lv_obj_t *)o;
    int32_t bottom = lv_obj_get_style_y(obj, LV_PART_MAIN) + lv_obj_get_style_height(obj, LV_PART_MAIN);
    lv_obj_set_height(obj, v);
    lv_obj_set_y(obj, bottom - v);
}

void motionArc(lv_obj_t *ring, int32_t permille) {
    motionEnter(ring, motionExecArc, 0, LV_CLAMP(0, permille, 1000), MOTION_SLOW_MS);
}

void motionCount(lv_obj_t *label, uint32_t to) {
    motionEnter(label, motionExecCount, 0, (int32_t)to, MOTION_SLOW_MS);
}

void motionBars(lv_obj_t **bars, const int *heights, int n, uint32_t stagger) {
    // The whole set fits in MOTION_SLOW_MS: each bar rises over what is left after its delay.
    uint32_t span = stagger * (n > 1 ? n - 1 : 0);
    uint32_t ms = MOTION_SLOW_MS > span + 120 ? MOTION_SLOW_MS - span : 120;
    for (int i = 0; i < n; i++) motionEnter(bars[i], execBarHeight, 2, heights[i], ms, stagger * i);
}

// ----- stepped loops ----------------------------------------------------------------------
struct LoopSlot {
    lv_obj_t   *obj;      // nullptr = free
    lv_timer_t *timer;    // nullptr once capped
    uint32_t    start;
    MotionLoop  kind;
};
static LoopSlot slots[8];

static LoopSlot *findSlot(lv_obj_t *obj) {
    for (auto &s : slots) if (s.obj == obj) return &s;
    return nullptr;
}

static void restoreLook(LoopSlot &s) {
    if (s.kind == LOOP_SPIN) lv_obj_remove_local_style_prop(s.obj, LV_STYLE_TRANSFORM_ROTATION, 0);
    else                     lv_obj_remove_local_style_prop(s.obj, LV_STYLE_OPA, 0);
}

static void stopTimer(LoopSlot &s) {
    if (s.timer) { lv_timer_delete(s.timer); s.timer = nullptr; }
}

static void onLoopObjDeleted(lv_event_t *e) {
    LoopSlot *s = findSlot((lv_obj_t *)lv_event_get_current_target(e));
    if (!s) return;
    stopTimer(*s);
    s->obj = nullptr;
}

static void freeSlot(LoopSlot &s) {
    stopTimer(s);
    restoreLook(s);
    lv_obj_remove_event_cb(s.obj, onLoopObjDeleted);
    s.obj = nullptr;
}

static void loopTick(lv_timer_t *t) {
    LoopSlot &s = *(LoopSlot *)lv_timer_get_user_data(t);
    if (!motionOn()) { freeSlot(s); return; }   // Low Power Mode, low battery or dim: back to static
    uint32_t el = lv_tick_elaps(s.start);
    if (onBattery() && el > MOTION_LOOP_MAX_MS) {   // M4: capped, and stays so until the object goes
        stopTimer(s);
        restoreLook(s);
        return;
    }
    switch (s.kind) {
        case LOOP_SPIN:
            lv_obj_set_style_transform_rotation(s.obj, (int32_t)(el % 1000) * 3600 / 1000, 0);
            break;
        case LOOP_BREATHE: {   // 40 % .. 100 % and back, every 1.5 s
            uint32_t ph = el % 1500, tri = ph < 750 ? ph : 1500 - ph;
            lv_obj_set_style_opa(s.obj, (lv_opa_t)(102 + 153 * tri / 750), 0);
            break;
        }
        case LOOP_FLASH:       // on, off, twice a second
            lv_obj_set_style_opa(s.obj, el % 500 < 250 ? LV_OPA_COVER : LV_OPA_30, 0);
            break;
    }
}

void motionLoop(lv_obj_t *obj, MotionLoop kind, uint8_t fps) {
    if (!obj || !motionOn() || findSlot(obj)) return;
    LoopSlot *s = findSlot(nullptr);
    if (!s) return;   // ponytail: 8 loops at once never happens on one screen; a 9th just stays still
    if (fps == 0) fps = 1;
    if (fps > MOTION_LOOP_FPS) fps = MOTION_LOOP_FPS;
    s->obj = obj;
    s->kind = kind;
    s->start = lv_tick_get();
    s->timer = lv_timer_create(loopTick, 1000 / fps, s);
    if (kind == LOOP_SPIN) {
        lv_obj_set_style_transform_pivot_x(obj, LV_PCT(50), 0);
        lv_obj_set_style_transform_pivot_y(obj, LV_PCT(50), 0);
    }
    lv_obj_add_event_cb(obj, onLoopObjDeleted, LV_EVENT_DELETE, NULL);
}

void motionLoopStop(lv_obj_t *obj) {
    LoopSlot *s = obj ? findSlot(obj) : nullptr;
    if (s) freeSlot(*s);
}

void motionStopAll() {
    for (auto &s : slots) if (s.obj) freeSlot(s);
}

// ----- touch feedback (U1) --------------------------------------------------------------------
void motionPressStyle(lv_obj_t *btn, bool small) {
    static lv_style_t pressed, shrink, trans;
    static lv_style_transition_dsc_t dsc;
    static bool ready = false;
    if (!ready) {
        ready = true;
        static const lv_style_prop_t props[] = { LV_STYLE_OPA, LV_STYLE_TRANSFORM_SCALE_X, LV_STYLE_TRANSFORM_SCALE_Y, LV_STYLE_PROP_INV };
        lv_style_transition_dsc_init(&dsc, props, lv_anim_path_ease_out, MOTION_FAST_MS, 0, NULL);
        lv_style_init(&trans);
        lv_style_set_transition(&trans, &dsc);
        lv_style_init(&pressed);
        lv_style_set_opa(&pressed, LV_OPA_70);
        lv_style_init(&shrink);
        lv_style_set_transform_scale_x(&shrink, 246);   // 96 %
        lv_style_set_transform_scale_y(&shrink, 246);
        lv_style_set_transform_pivot_x(&shrink, LV_PCT(50));
        lv_style_set_transform_pivot_y(&shrink, LV_PCT(50));
    }
    lv_obj_add_style(btn, &pressed, LV_STATE_PRESSED);
    if (!motionOn()) return;   // Low Power Mode: an instant dim, as before
    if (small) lv_obj_add_style(btn, &shrink, LV_STATE_PRESSED);
    lv_obj_add_style(btn, &trans, LV_STATE_DEFAULT);   // easing back on release
    lv_obj_add_style(btn, &trans, LV_STATE_PRESSED);   // easing in on press
}

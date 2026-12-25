// The Mouse app: two buttons once a computer is connected, pairing before that, and its options.
#include "ui_internal.h"
#include "svc_mouse.h"
#include "svc_settings.h"
#include "mouse_motion.h"
#include "hal_battery.h"

static lv_obj_t *mBar = nullptr, *mTitle = nullptr, *mNote = nullptr, *mForget = nullptr;
static bool forgetSure = false;

static void backTap(lv_event_t *)    { uiBack(); }
static void optionsTap(lv_event_t *) { uiGoLater(SCR_MOUSE_SET, LV_SCR_LOAD_ANIM_FADE_IN); }

static void pairTap(lv_event_t *) {
    mousePair();
    uiGoLater(SCR_MOUSE, uiCurrent() == SCR_MOUSE ? LV_SCR_LOAD_ANIM_NONE : LV_SCR_LOAD_ANIM_MOVE_RIGHT);
}

// ----- LEFT and RIGHT ------------------------------------------------------------------
static void clickEvent(lv_event_t *e) {
    MouseButton b = (MouseButton)(uintptr_t)lv_event_get_user_data(e);
    switch (lv_event_get_code(e)) {
        case LV_EVENT_PRESSED:    mouseButton(b, true); break;
        case LV_EVENT_RELEASED:
        case LV_EVENT_PRESS_LOST: mouseButton(b, false); break;
        default: break;
    }
}

// Not a uiButton: that clicks on release, eases its colour (redraws that would stall the pointer) and
// passes swipes on, so a finger sliding during a drag would close the app.
static void clickButton(lv_obj_t *s, int x, MouseButton b, const char *name) {
    lv_obj_t *o = uiRect(s, x, 46, 130, 186, COL_FILL, 30);
    lv_obj_set_style_bg_color(o, lv_color_hex(COL_MOUSE), LV_STATE_PRESSED);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(o, LV_OBJ_FLAG_PRESS_LOCK);         // stays pressed when the finger slides off
    lv_obj_remove_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(o, clickEvent, LV_EVENT_ALL, (void *)(uintptr_t)b);
    lv_obj_center(uiLabel(o, &font_label, COL_TEXT, 0, 0, name));
}

// ----- before a computer is connected ----------------------------------------------------
static lv_obj_t *middle(lv_obj_t *s, const lv_font_t *f, uint32_t c, int y, const char *t) {
    lv_obj_t *l = uiLabel(s, f, c, 20, y, t);
    lv_obj_set_width(l, 240);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}

static const char *hintText() {
    switch (mouseHint()) {
        case MHINT_TAP_PAIR: return "A NEW COMPUTER WAS REFUSED. TAP PAIR TO LET IT IN";
        case MHINT_REMOVE:   return "REMOVE HORODYNE IN THE COMPUTER'S BLUETOOTH SETTINGS, THEN PAIR AGAIN";
        case MHINT_BAD_CODE: return "PAIRING DID NOT FINISH. TRY AGAIN ON THE COMPUTER";
        default:             return nullptr;
    }
}

static void waitingText(const char *&title, const char *&note) {
    switch (mouseState()) {
        case MOUSE_OFF:
            title = batteryRadioOk() ? "STARTING" : "BATTERY TOO LOW";
            note = !batteryRadioOk() ? "CHARGE THE WATCH TO USE THE MOUSE" : uiSyncing() ? "WAITING FOR WI-FI TO FINISH" : "";
            break;
        case MOUSE_STARTING:  title = "STARTING"; note = ""; break;
        case MOUSE_FAILED:    title = "DID NOT START"; note = "GO BACK AND OPEN MOUSE AGAIN"; break;
        case MOUSE_UNPAIRED:  title = "NO COMPUTER YET"; note = "TAP PAIR, THEN ADD A BLUETOOTH DEVICE ON THE COMPUTER"; break;
        case MOUSE_PAIRING:
            title = "READY TO PAIR";
            note = mousePaired() ? "ADD A BLUETOOTH DEVICE AND CHOOSE HORODYNE. TURN BLUETOOTH OFF ON YOUR OTHER COMPUTERS"
                                 : "ON THE COMPUTER, ADD A BLUETOOTH DEVICE AND CHOOSE HORODYNE";
            break;
        case MOUSE_SEARCHING: title = "SEARCHING"; note = "TURN ON BLUETOOTH ON THE COMPUTER YOU PAIRED"; break;
        default:              title = "CONNECTING"; note = ""; break;
    }
}

static void barText() {
    const char *t = "OPTIONS >";
    uint32_t c = COL_GREY;
    if (mouseState() == MOUSE_READY) {
        t = mouseSteady() ? "CONNECTED >" : "HOLD STILL >";   // the drift is learned in half a second at rest
        c = mouseSteady() ? COL_ACTIVITY : COL_LEVEL;
    }
    uiSetText(mBar, t);
    lv_obj_set_style_text_color(mBar, lv_color_hex(c), 0);
}

static void mouseRefresh() {
    barText();
    if (!mTitle) return;
    const char *title, *note;
    waitingText(title, note);
    uiSetText(mTitle, title);
    const char *hint = hintText();
    uiSetText(mNote, hint ? hint : note);
    lv_obj_set_style_text_color(mNote, lv_color_hex(hint ? COL_WARN : COL_GREY), 0);
}

// The main loop rebuilds this screen whenever the connection changes.
RefreshFn buildMouse(lv_obj_t *s) {
    mouseButton(MB_LEFT, false);    // a finger on the old screen's button will never report its release
    mouseButton(MB_RIGHT, false);
    uiLabel(uiButton(s, 0, 0, 140, 44, backTap, NULL), &font_small, COL_MOUSE, 24, 14, "< MOUSE");
    lv_obj_t *r = uiButton(s, 140, 0, 140, 44, optionsTap, NULL);
    mBar = uiLabel(r, &font_small, COL_GREY, 0, 0, "");
    lv_obj_align(mBar, LV_ALIGN_TOP_RIGHT, -24, 14);
    mTitle = mNote = nullptr;

    MouseState st = mouseState();
    if (st == MOUSE_READY) {
        clickButton(s, 7, MB_LEFT, "LEFT");
        clickButton(s, 143, MB_RIGHT, "RIGHT");
        return mouseRefresh;
    }
    if (st == MOUSE_CODE) {
        char b[4];
        snprintf(b, sizeof(b), "%03u", (unsigned)(mouseCode() / 1000 % 1000));
        uiLabel(s, &font_hero, COL_TEXT, 21, 66, b);    // two groups: easier to read, and the font has no space
        snprintf(b, sizeof(b), "%03u", (unsigned)(mouseCode() % 1000));
        uiLabel(s, &font_hero, COL_TEXT, 149, 66, b);
        middle(s, &font_small, COL_GREY, 158, "TYPE THIS CODE ON THE COMPUTER, THEN PRESS ENTER");
        return mouseRefresh;
    }
    mTitle = middle(s, &font_label, COL_TEXT, 62, "");
    mNote = middle(s, &font_small, COL_GREY, 98, "");
    if (st == MOUSE_UNPAIRED)       pill(s, 75, 130, "PAIR", COL_MOUSE, pairTap, NULL);
    else if (st == MOUSE_SEARCHING) pill(s, 60, 160, "PAIR NEW", COL_FILL, pairTap, NULL);
    return mouseRefresh;
}

// ----- options ---------------------------------------------------------------------------
static const char *wornText() {
    return settings.mouseHold == HOLD_IN_HAND ? "IN HAND >" : settings.mouseHold == HOLD_RIGHT_WRIST ? "RIGHT WRIST >" : "LEFT WRIST >";
}

static lv_obj_t *option(lv_obj_t *s, int y, const char *name, const char *value, lv_event_cb_t cb) {
    lv_obj_t *b = uiButton(s, 14, y, 252, 54, cb, NULL);
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 16, 0);
    lv_obj_align(uiLabel(b, &font_label, COL_TEXT, 0, 0, name), LV_ALIGN_LEFT_MID, 14, 0);
    lv_obj_t *v = uiLabel(b, &font_small, COL_GREY, 0, 0, value);
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, -14, 0);
    return v;
}

static void wornTap(lv_event_t *e) {
    settings.mouseHold = (settings.mouseHold + 1) % HOLD_COUNT;
    settingsSave();
    mmReset((MouseHold)settings.mouseHold);
    uiSetText(lv_obj_get_child((lv_obj_t *)lv_event_get_current_target(e), 1), wornText());
}

static void forgetTap(lv_event_t *) {
    if (!mousePaired()) return;
    if (!forgetSure) {
        forgetSure = true;
        uiSetText(mForget, "SURE?");
        lv_obj_set_style_text_color(mForget, lv_color_hex(COL_WARN), 0);
        return;
    }
    mouseForgetAll();
    uiGoLater(SCR_MOUSE, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
}

static void noRefresh() {}

RefreshFn buildMouseSet(lv_obj_t *s) {
    uiHeader(s, "MOUSE", COL_MOUSE);
    forgetSure = false;
    char b[12];
    snprintf(b, sizeof(b), "%u SAVED", mousePaired());
    option(s, 44, "WORN ON", wornText(), wornTap);
    option(s, 106, "PAIR NEW", ">", pairTap);
    mForget = option(s, 168, "FORGET ALL", b, forgetTap);
    return noRefresh;
}

// Navigation, the clock face, Smart Stack, Control Center, app grid and overlays.
#include "ui_internal.h"
#include "ui_motion.h"
#include "svc_clock.h"
#include "svc_settings.h"
#include "svc_activity.h"
#include "svc_net.h"
#include "svc_github.h"
#include "hal_battery.h"
#include "hal_display.h"

static ScreenId  cur = SCR_FACE;
static ScreenId  backTarget = SCR_GRID;
static ScreenId  lastApp = SCR_FACE;      // SCR_FACE = no app used yet
static ScreenId  wifiFrom = SCR_SETTINGS; // where Wi-Fi setup was opened: swipe right goes back there
static ScreenId  wifiListFrom = SCR_SETTINGS; // the same for the network list
uint8_t          uiStackIndex = 0;
static UiRequest pending = REQ_NONE;
static bool      syncing = false;
static RefreshFn curRefresh = nullptr;
static lv_obj_t *hdrTime = nullptr;
static lv_obj_t *sheet = nullptr;
static lv_obj_t *notice = nullptr;
static bool      entering = false;    // M3: a builder is running for real navigation or a long wake
static bool      enterNext = false;   // the next uiGo() counts as an arrival even on the same screen

static bool isApp(ScreenId id) { return id >= SCR_ACTIVITY && id <= SCR_ABOUT; }

ScreenId  uiCurrent() { return cur; }
void      uiRequest(UiRequest r) { pending = r; }
UiRequest uiTakeRequest() { UiRequest r = pending; pending = REQ_NONE; return r; }
bool      uiSyncing() { return syncing; }
bool      uiPowerSheetOpen() { return sheet != nullptr; }
bool      uiEntering() { return entering; }
void      uiDim(bool on) { motionSetDimmed(on); }   // M8: loops stop the moment the screen dims

uint8_t uiBrightnessPercent() {
    uint8_t b = settings.brightness;
    return (settings.lowPower && b > 40) ? 40 : b;
}

// ----- shared pieces ------------------------------------------------------------
static void onGesture(lv_event_t *e);

lv_obj_t *uiScreen() {
    lv_obj_t *s = lv_obj_create(NULL);
    lv_obj_remove_style_all(s);
    lv_obj_set_style_bg_color(s, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s, onGesture, LV_EVENT_GESTURE, NULL);
    return s;
}

void uiHeader(lv_obj_t *scr, const char *title, uint32_t color) {
    lv_obj_t *t = uiLabel(scr, &font_small, color, 24, 12, title);
    uiDots(t, 170);
    char b[8];
    clockTimeText(b, sizeof(b));
    hdrTime = uiLabel(scr, &font_small, COL_TEXT, 0, 0, b);
    lv_obj_align(hdrTime, LV_ALIGN_TOP_RIGHT, -24, 12);
}

// ----- navigation ---------------------------------------------------------------
static RefreshFn buildFace(lv_obj_t *s);
static RefreshFn buildStack(lv_obj_t *s);
static RefreshFn buildControl(lv_obj_t *s);
static RefreshFn buildGrid(lv_obj_t *s);

static bool isGhSub(ScreenId id) { return id >= SCR_GH_PRS && id <= SCR_GH_COMMITS; }

void uiGo(ScreenId id, lv_screen_load_anim_t anim) {
    appsLeaving();
    motionStopAll();   // the old screen's loops end with it
    hdrTime = nullptr;
    curRefresh = nullptr;
    lv_obj_t *s = uiScreen();
    if (id == SCR_WIFI && cur != SCR_WIFI) wifiFrom = cur;
    if (id == SCR_WIFI_LIST && cur != SCR_WIFI_LIST && cur != SCR_WIFI_NET && cur != SCR_WIFI) wifiListFrom = cur;
    // An arrival plays entry animations; a rebuild of the same screen in place (uiRefresh, a redraw
    // after a tap) doesn't. Stack cards are the same screen id but arrive with a slide.
    entering = enterNext || id != cur || anim != LV_SCR_LOAD_ANIM_NONE;
    enterNext = false;
    cur = id;
    switch (id) {
        case SCR_FACE:     curRefresh = buildFace(s); break;
        case SCR_STACK:    curRefresh = buildStack(s); break;
        case SCR_CONTROL:  curRefresh = buildControl(s); break;
        case SCR_GRID:     curRefresh = buildGrid(s); break;
        case SCR_ACTIVITY: curRefresh = buildActivity(s); break;
        case SCR_WEATHER:  curRefresh = buildWeather(s); break;
        case SCR_BATTERY:  curRefresh = buildBattery(s); break;
        case SCR_LEVEL:    curRefresh = buildLevel(s); break;
        case SCR_TIMER:    curRefresh = buildTimer(s); break;
        case SCR_STOPWATCH: curRefresh = buildStopwatch(s); break;
        case SCR_GITHUB:   curRefresh = buildGithub(s); break;
        case SCR_GH_PRS:   curRefresh = buildGhPrs(s); break;
        case SCR_GH_PR:    curRefresh = buildGhPr(s); break;
        case SCR_GH_RUNS:  curRefresh = buildGhRuns(s); break;
        case SCR_GH_RUN:   curRefresh = buildGhRun(s); break;
        case SCR_GH_COMMITS: curRefresh = buildGhCommits(s); break;
        case SCR_SETTINGS: curRefresh = buildSettings(s); break;
        case SCR_ABOUT:    curRefresh = buildAbout(s); break;
        case SCR_WIFI:     curRefresh = buildWifi(s); break;
        case SCR_WIFI_LIST: curRefresh = buildWifiList(s); break;
        case SCR_WIFI_NET: curRefresh = buildWifiNet(s); break;
        case SCR_MOUSE:    curRefresh = buildMouse(s); break;
        case SCR_MOUSE_SET: curRefresh = buildMouseSet(s); break;
    }
    if (curRefresh) curRefresh();
    entering = false;
    bool animate = anim != LV_SCR_LOAD_ANIM_NONE && !settings.lowPower;
    uint32_t ms = anim == LV_SCR_LOAD_ANIM_FADE_IN ? MOTION_FADE_MS : MOTION_BASE_MS;
    lv_screen_load_anim(s, animate ? anim : LV_SCR_LOAD_ANIM_NONE, animate ? ms : 0, 0, true);
}

static ScreenId              laterId;
static lv_screen_load_anim_t laterAnim;
static bool                  laterPending = false;
static void laterCb(void *) { laterPending = false; uiGo(laterId, laterAnim); }

void uiGoLater(ScreenId id, lv_screen_load_anim_t anim) {
    laterId = id;
    laterAnim = anim;
    if (!laterPending) { laterPending = true; lv_async_call(laterCb, NULL); }
}

void uiOpenApp(ScreenId app, ScreenId backTo) {
    backTarget = backTo;
    lastApp = app;
    uiGoLater(app, LV_SCR_LOAD_ANIM_FADE_IN);
}

static void swipe(lv_dir_t d) {
    switch (cur) {
        case SCR_FACE:
            if (d == LV_DIR_TOP)         { uiStackIndex = 0; uiGoLater(SCR_STACK, LV_SCR_LOAD_ANIM_MOVE_TOP); }
            else if (d == LV_DIR_BOTTOM) uiGoLater(SCR_CONTROL, LV_SCR_LOAD_ANIM_MOVE_BOTTOM);
            break;
        case SCR_STACK:
            if (d == LV_DIR_TOP && uiStackIndex < 3) { uiStackIndex++; uiGoLater(SCR_STACK, LV_SCR_LOAD_ANIM_MOVE_TOP); }
            else if (d == LV_DIR_BOTTOM) {
                if (uiStackIndex > 0) { uiStackIndex--; uiGoLater(SCR_STACK, LV_SCR_LOAD_ANIM_MOVE_BOTTOM); }
                else uiGoLater(SCR_FACE, LV_SCR_LOAD_ANIM_MOVE_BOTTOM);
            }
            break;
        case SCR_CONTROL:
            if (d == LV_DIR_TOP) uiGoLater(SCR_FACE, LV_SCR_LOAD_ANIM_MOVE_TOP);
            break;
        case SCR_GRID:
            if (d == LV_DIR_RIGHT) uiGoLater(SCR_FACE, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
            break;
        case SCR_WIFI:   // swipe right cancels setup, like back anywhere else
            if (d == LV_DIR_RIGHT) { uiRequest(REQ_PORTAL_CANCEL); uiGoLater(wifiFrom, LV_SCR_LOAD_ANIM_MOVE_RIGHT); }
            break;
        case SCR_WIFI_LIST:
            if (d == LV_DIR_RIGHT) uiGoLater(wifiListFrom, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
            break;
        case SCR_WIFI_NET:
            if (d == LV_DIR_RIGHT) uiGoLater(SCR_WIFI_LIST, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
            break;
        case SCR_MOUSE_SET:
            if (d == LV_DIR_RIGHT) uiGoLater(SCR_MOUSE, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
            break;
        default:
            if (isApp(cur) && d == LV_DIR_RIGHT) uiGoLater(backTarget, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
            else if (isGhSub(cur) && d == LV_DIR_RIGHT) {
                ScreenId up = cur == SCR_GH_PR ? SCR_GH_PRS : cur == SCR_GH_RUN ? SCR_GH_RUNS : SCR_GITHUB;
                uiGoLater(up, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
            }
            break;
    }
}

void uiBack() { swipe(LV_DIR_RIGHT); }

static void onGesture(lv_event_t *) {
    lv_indev_t *in = lv_indev_active();
    if (!in) return;
    lv_dir_t d = lv_indev_get_gesture_dir(in);
    lv_indev_wait_release(in);   // the swipe shouldn't also count as a tap
    swipe(d);
}

// ----- clock face ------------------------------------------------------------------
// "Modular": battery pill on top, a ring of ticks for today's steps (orange up to the goal),
// the hour in orange over the minutes in Valorax, weather pill at the bottom.
static const int DIAL = 112, TICKS = 40;   // 9 degrees per tick
static lv_obj_t *fHour, *fMin, *fAmPm, *fNoTime, *fSteps, *fBatt, *fWx, *fCiGlyph, *fCi, *fPrGlyph, *fPrs, *fRefresh;
static lv_obj_t *fDone;   // orange ticks: as many as the share of the goal walked

// The orange ticks for `v` of TICKS (0 hides them; a scale needs at least 2).
static void execTicks(void *o, int32_t v) {
    lv_obj_t *sc = (lv_obj_t *)o;
    if (v <= 0) { lv_obj_add_flag(sc, LV_OBJ_FLAG_HIDDEN); return; }
    if (v < 2) v = 2;
    lv_obj_remove_flag(sc, LV_OBJ_FLAG_HIDDEN);
    if ((int32_t)lv_scale_get_total_tick_count(sc) == v) return;   // set every second: no redraw when unchanged
    lv_scale_set_total_tick_count(sc, v);
    lv_scale_set_angle_range(sc, (v - 1) * 360 / TICKS);
}

// F2: a time label in its own clipped box. When the digits change on screen, the old ones slide up
// and out while the new ones slide in. The first fill ("--" to a time) just sets the text.
static void execRoll(void *o, int32_t v) { lv_obj_set_style_translate_y((lv_obj_t *)o, v, 0); }
// The anim is already off LVGL's list here, so deleting its object at once is safe (an async delete
// could outlive a screen rebuild in the same pass).
static void rollOutDone(lv_anim_t *a) { lv_obj_delete((lv_obj_t *)a->var); }

static void faceDigits(lv_obj_t *&label, const char *text) {
    const char *was = lv_label_get_text(label);
    if (!strcmp(was, text)) return;
    if (!motionOn() || !strcmp(was, "--") || !strcmp(text, "--")) { lv_label_set_text(label, text); return; }
    lv_obj_t *box = lv_obj_get_parent(label), *old = label;
    int32_t h = lv_obj_get_style_height(box, LV_PART_MAIN);
    label = uiLabel(box, lv_obj_get_style_text_font(old, LV_PART_MAIN), 0, 0, 0, text);
    lv_obj_set_style_text_color(label, lv_obj_get_style_text_color(old, LV_PART_MAIN), 0);
    lv_obj_align(label, LV_ALIGN_TOP_RIGHT, 0, 0);
    motionValue(label, execRoll, h, 0, MOTION_ROLL_MS);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, old);
    lv_anim_set_exec_cb(&a, execRoll);
    lv_anim_set_values(&a, 0, -h);
    lv_anim_set_duration(&a, MOTION_ROLL_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, rollOutDone);
    lv_anim_start(&a);
}

static lv_obj_t *faceTimeLabel(lv_obj_t *s, int y, uint32_t color) {
    int h = lv_font_get_line_height(&font_vx_time);
    lv_obj_t *box = uiBox(s, 140, y, SCREEN_W - 18 - 140, h);   // children are clipped to it
    lv_obj_t *l = uiLabel(box, &font_vx_time, color, 0, 0, "--");
    lv_obj_align(l, LV_ALIGN_TOP_RIGHT, 0, 0);
    return l;
}

static void openFromFace(lv_event_t *e) {
    uiOpenApp((ScreenId)(uintptr_t)lv_event_get_user_data(e), SCR_FACE);
}

// A pill: rounded outline (or fill) around one centered label; the box around it is the tap area.
static lv_obj_t *facePill(lv_obj_t *s, int y, ScreenId app) {
    lv_obj_t *box = uiButton(s, 58, y, 164, 32, openFromFace, (void *)(uintptr_t)app);   // clear of the tools button
    lv_obj_t *l = uiLabel(box, &font_sm_small, COL_TEXT, 0, 0, "");
    lv_obj_set_style_radius(l, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(l, 1, 0);
    lv_obj_set_style_border_color(l, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_pad_hor(l, 12, 0);
    lv_obj_set_style_pad_ver(l, 5, 0);
    lv_obj_center(l);
    return l;
}

static lv_obj_t *faceTicks(lv_obj_t *p, uint32_t color) {
    lv_obj_t *sc = lv_scale_create(p);
    lv_obj_remove_flag(sc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(sc, DIAL, DIAL);
    lv_obj_center(sc);
    lv_scale_set_mode(sc, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_rotation(sc, 270);   // start at 12 o'clock
    lv_scale_set_major_tick_every(sc, 0);
    lv_scale_set_label_show(sc, false);
    lv_obj_set_style_arc_opa(sc, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_line_color(sc, lv_color_hex(color), LV_PART_ITEMS);
    lv_obj_set_style_line_width(sc, 2, LV_PART_ITEMS);
    lv_obj_set_style_length(sc, 9, LV_PART_ITEMS);
    return sc;
}

static void faceRefreshTap(lv_event_t *) {
    if (syncing) return;
    if (!settings.ghToken[0]) { uiOpenApp(SCR_GITHUB, SCR_FACE); return; }   // shows how to connect
    uiRequest(REQ_GH_SYNC);
}

static void faceRefresh() {
    char b[32];
    bool valid = clockValid();
    struct tm t = {};
    if (valid) { time_t now = time(nullptr); localtime_r(&now, &t); }
    int hour12 = t.tm_hour % 12 ? t.tm_hour % 12 : 12;
    if (valid) snprintf(b, sizeof(b), "%02d", settings.h24 ? t.tm_hour : hour12); else strlcpy(b, "--", sizeof(b));
    faceDigits(fHour, b);
    uiSetText(fAmPm, !valid || settings.h24 ? "" : t.tm_hour < 12 ? "AM" : "PM");
    uiSetText(fNoTime, valid ? "" : netHasCredentials() ? "NO TIME YET" : "SET UP WI-FI");
    if (valid) snprintf(b, sizeof(b), "%02d", t.tm_min); else strlcpy(b, "--", sizeof(b));
    faceDigits(fMin, b);

    // F1: on an arrival the ticks fill and the count counts up; otherwise both are just set.
    uint32_t goal = settings.stepGoal ? settings.stepGoal : 1;
    int done = (int)LV_MIN(activity.steps * TICKS / goal, (uint32_t)TICKS);
    if (activity.steps && done < 2) done = 2;   // show the walk has started (and keep the scale >= 2 ticks)
    motionCount(fSteps, activity.steps);
    motionEnter(fDone, execTicks, 0, done, MOTION_SLOW_MS);

    if (weather.valid) snprintf(b, sizeof(b), "%d°C", weather.temp); else strlcpy(b, "--°C", sizeof(b));
    uiSetText(fWx, b);

    // GitHub half of the pill: grey once the data is over an hour old, dashes before the first fetch.
    const GhRun *run = gh.fetchedAt ? ghHeadRun(gh) : nullptr;
    bool old = gh.fetchedAt && time(nullptr) - gh.fetchedAt > 3600;
    Glyph g = G_WAIT;
    uint32_t c = COL_GREY;
    if (run) { ghStateGlyph(run->state, g, c); if (old) c = COL_GREY; }
    uiSetGlyph(fCiGlyph, g, c);
    if (run && run->jobCount) snprintf(b, sizeof(b), "%u/%u", run->jobsDone(), run->jobCount);
    else                      strlcpy(b, "--", sizeof(b));
    uiSetText(fCi, b);
    lv_obj_set_style_text_color(fCi, lv_color_hex(old ? COL_GREY : COL_TEXT), 0);
    uiSetGlyph(fPrGlyph, G_PR, old || !gh.fetchedAt ? COL_GREY : COL_ACTIVITY);
    if (gh.fetchedAt) snprintf(b, sizeof(b), "%u", gh.openCount); else strlcpy(b, "-", sizeof(b));
    uiSetText(fPrs, b);
    lv_obj_set_style_text_color(fPrs, lv_color_hex(old ? COL_GREY : COL_TEXT), 0);
    // F3: the refresh glyph spins while a sync or fetch runs (static G_RUN without motion).
    uiSetGlyph(fRefresh, syncing && !motionOn() ? G_RUN : G_REFRESH, syncing ? COL_BATTERY : COL_SOFT);
    if (syncing) motionLoop(fRefresh, LOOP_SPIN, MOTION_LOOP_FPS); else motionLoopStop(fRefresh);
    // F5: the CI glyph breathes while the head run is in progress.
    if (run && run->state == GH_RUN && !old) motionLoop(fCiGlyph, LOOP_BREATHE, 6); else motionLoopStop(fCiGlyph);

    // Charging: an orange pill like the reference; low: red text.
    if (!battery.present)      strlcpy(b, "USB", sizeof(b));
    else if (battery.charging) snprintf(b, sizeof(b), "+%u%%", battery.percent);
    else                       snprintf(b, sizeof(b), "%u%%", battery.percent);
    uiSetText(fBatt, b);
    bool chg = battery.charging;
    bool low = battery.present && !chg && battery.percent <= BAT_WARN_PCT;
    lv_obj_set_style_bg_color(fBatt, lv_color_hex(COL_FACE), 0);
    lv_obj_set_style_bg_opa(fBatt, chg ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(fBatt, chg ? 0 : 1, 0);
    lv_obj_set_style_text_color(fBatt, lv_color_hex(chg ? COL_BG : low ? COL_WARN : COL_TEXT), 0);
    if (chg) motionLoop(fBatt, LOOP_BREATHE, 4); else motionLoopStop(fBatt);   // F4, on USB power
}

static void faceToolsTap(lv_event_t *) { uiGoLater(SCR_GRID, LV_SCR_LOAD_ANIM_FADE_IN); }   // same as PWR

static RefreshFn buildFace(lv_obj_t *s) {
    fBatt = facePill(s, 4, SCR_BATTERY);

    // Tools: top left, above the steps dial, styled like the refresh button. Opens the app grid.
    lv_obj_t *tb = uiButton(s, 10, 8, 44, 44, faceToolsTap, NULL);
    uiGlyph(tb, G_TILE, 5, 5, 34, COL_LINE);
    uiGlyph(tb, G_TOOLS, 13, 13, 18, COL_SOFT);

    // Steps dial: grey ticks all round, orange ones over them for the share of the goal.
    lv_obj_t *dial = uiButton(s, 16, 60, DIAL, DIAL, openFromFace, (void *)(uintptr_t)SCR_ACTIVITY);
    lv_obj_t *all = faceTicks(dial, COL_LINE);
    lv_scale_set_total_tick_count(all, TICKS);
    lv_scale_set_angle_range(all, 360 - 360 / TICKS);
    fDone = faceTicks(dial, COL_FACE);
    fSteps = uiLabel(dial, &font_vx_num, COL_TEXT, 0, 0, "");
    lv_obj_align(fSteps, LV_ALIGN_CENTER, 0, -6);
    lv_obj_t *u = uiLabel(dial, &font_sm_small, COL_GREY, 0, 0, "steps");
    lv_obj_align(u, LV_ALIGN_CENTER, 0, 14);

    // Time: hour over minutes, right-aligned in the right half.
    fHour = faceTimeLabel(s, 62, COL_FACE);
    fAmPm = uiLabel(s, &font_vx_num, COL_FACE, 0, 0, "");   // on top of the hour, same right edge, in either font
    lv_obj_align(fAmPm, LV_ALIGN_TOP_RIGHT, -18, 62 - font_vx_num.line_height + font_vx_num.base_line);
    fNoTime = uiLabel(s, &font_sm_small, COL_GREY, 0, 0, "");   // where AM/PM goes, which is empty then
    lv_obj_align(fNoTime, LV_ALIGN_TOP_RIGHT, -18, 42);
    fMin = faceTimeLabel(s, 124, COL_TEXT);

    // Bottom pill: weather | CI + open PRs, each half its own tap target, refresh button beside it.
    uiRect(s, 36, 204, 196, 28, COL_LINE, 14);
    uiRect(s, 37, 205, 194, 26, COL_BG, 13);
    uiRect(s, 98, 210, 1, 16, COL_LINE, 0);
    lv_obj_t *wx = uiButton(s, 36, 200, 62, 36, openFromFace, (void *)(uintptr_t)SCR_WEATHER);
    fWx = uiLabel(wx, &font_sm_small, COL_TEXT, 14, 9, "");
    lv_obj_t *ghb = uiButton(s, 99, 200, 133, 36, openFromFace, (void *)(uintptr_t)SCR_GITHUB);
    fCiGlyph = uiGlyph(ghb, G_WAIT, 9, 10, 16, COL_GREY);
    fCi = uiLabel(ghb, &font_sm_small, COL_TEXT, 28, 9, "");
    fPrGlyph = uiGlyph(ghb, G_PR, 69, 11, 14, COL_GREY);
    fPrs = uiLabel(ghb, &font_sm_small, COL_TEXT, 87, 9, "");
    lv_obj_t *rb = uiButton(s, 233, 196, 44, 44, faceRefreshTap, NULL);
    uiGlyph(rb, G_TILE, 5, 5, 34, COL_LINE);
    fRefresh = uiGlyph(rb, G_REFRESH, 13, 13, 18, COL_SOFT);
    return faceRefresh;
}

// ----- Smart Stack -------------------------------------------------------------
static const ScreenId STACK_APPS[4] = { SCR_ACTIVITY, SCR_WEATHER, SCR_BATTERY, SCR_GITHUB };

static void openFromStack(lv_event_t *) { uiOpenApp(STACK_APPS[uiStackIndex], SCR_STACK); }

static lv_obj_t *cardText(lv_obj_t *card, int x, int y, const lv_font_t *f, uint32_t c, const char *t, int w) {
    lv_obj_t *l = uiLabel(card, f, c, x, y, t);
    if (w) uiDots(l, w);
    return l;
}

static void fillCard(lv_obj_t *card, uint8_t idx, bool full) {
    char b[32];
    if (idx == 0) {
        if (full) motionArc(uiRing(card, 16, 26, 96, 13, COL_ACTIVITY, 0), settings.stepGoal ? (int)(activity.steps * 1000UL / settings.stepGoal) : 0);
        cardText(card, full ? 128 : 20, 28, &font_small, COL_ACTIVITY, "ACTIVITY", 0);
        if (!full) return;
        fmtThousands(b, sizeof(b), activity.steps);
        cardText(card, 128, 50, &font_value, COL_TEXT, b, 0);
        char g[12]; fmtThousands(g, sizeof(g), settings.stepGoal);
        snprintf(b, sizeof(b), "OF %s STEPS", g);
        lv_obj_set_width(cardText(card, 128, 96, &font_small, COL_GREY, b, 0), 104);   // two lines on purpose
    } else if (idx == 1) {
        if (full) {
            lv_obj_t *ib = uiBox(card, 18, 42, 64, 64);
            iconWeather(ib, 0, 0, 64, weather.valid ? weather.code : 0, weather.valid ? weather.isDay : true, COL_WEATHER, COL_CARD);
        }
        cardText(card, full ? 100 : 20, 28, &font_small, COL_WEATHER, settings.city[0] ? settings.city : "WEATHER", 128);
        if (!full) return;
        if (weather.valid) snprintf(b, sizeof(b), "%d°", weather.temp); else strlcpy(b, "--°", sizeof(b));
        cardText(card, 100, 50, &font_value, COL_TEXT, b, 0);
        if (weather.valid) snprintf(b, sizeof(b), "%s  H%d L%d", weatherCondition(weather.code), weather.hi, weather.lo);
        else               strlcpy(b, settings.city[0] ? "NO DATA YET" : "SET A CITY", sizeof(b));
        cardText(card, 100, 96, &font_small, COL_GREY, b, 128);
    } else if (idx == 3) {
        const GhRun *run = gh.fetchedAt ? ghHeadRun(gh) : nullptr;
        Glyph g = G_WAIT; uint32_t c = COL_GREY;
        if (run) ghStateGlyph(run->state, g, c);
        if (full) {
            motionArc(uiRing(card, 16, 26, 96, 13, c, 0), run && run->jobCount ? run->jobsDone() * 1000 / run->jobCount : 0);
            if (run && run->jobCount) snprintf(b, sizeof(b), "%u/%u", run->jobsDone(), run->jobCount);
            else                      strlcpy(b, "--", sizeof(b));
            lv_obj_t *v = cardText(card, 16, 62, &font_label, COL_TEXT, b, 0);
            lv_obj_set_width(v, 96);
            lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_CENTER, 0);
        }
        cardText(card, full ? 128 : 20, 28, &font_small, COL_TEXT, "GITHUB", 0);
        if (!full) return;
        if (gh.fetchedAt) snprintf(b, sizeof(b), "%u", gh.openCount); else strlcpy(b, "-", sizeof(b));
        cardText(card, 128, 50, &font_value, COL_TEXT, b, 0);
        cardText(card, 154, 72, &font_small, COL_GREY, "OPEN PRS", 0);
        strlcpy(b, !run ? "NO CI DATA" : run->state == GH_RUN ? "CI RUNNING" : run->state == GH_FAIL ? "CI FAILED" : "CI PASSED", sizeof(b));
        cardText(card, 128, 104, &font_small, c, b, 100);
    } else {
        cardText(card, 20, 28, &font_small, COL_BATTERY, "BATTERY", 0);
        if (!full) return;
        if (battery.present) snprintf(b, sizeof(b), "%u%%", battery.percent); else strlcpy(b, "USB", sizeof(b));
        cardText(card, 20, 50, &font_value, COL_TEXT, b, 0);
        if (battery.charging)          strlcpy(b, "CHARGING", sizeof(b));
        else if (battery.daysLeft > 0) snprintf(b, sizeof(b), "ABOUT %d DAYS LEFT", (int)roundf(battery.daysLeft));
        else                           strlcpy(b, "ESTIMATING TIME LEFT", sizeof(b));
        cardText(card, 20, 96, &font_small, COL_GREY, b, 200);
        uiRect(card, 20, 122, 140, 10, 0x3A3315, 5);
        uiRect(card, 20, 122, LV_MAX(2, 140 * (battery.present ? battery.percent : 100) / 100), 10, COL_BATTERY, 5);
    }
}

static void stackRefresh() {}

static RefreshFn buildStack(lv_obj_t *s) {
    uiHeader(s, "", COL_TEXT);
    lv_obj_t *card = uiButton(s, 18, 40, 238, 148, openFromStack, NULL);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, 26, 0);
    fillCard(card, uiStackIndex, true);

    if (uiStackIndex < 3) {
        lv_obj_t *peek = uiRect(s, 30, 200, 214, 148, COL_CARD, 26);
        lv_obj_set_style_opa(peek, LV_OPA_50, 0);
        fillCard(peek, uiStackIndex + 1, false);
    }
    for (uint8_t i = 0; i < 4; i++) {
        bool on = i == uiStackIndex;
        uiRect(s, 266, 108 + i * 10 - (on ? 0 : 0), 5, on ? 12 : 5, on ? COL_TEXT : 0x48484A, 3);
    }
    return stackRefresh;
}

// ----- Control Center ------------------------------------------------------------------
enum CcId : uint8_t { CC_BRIGHT, CC_SYNC, CC_TIMEOUT, CC_RAISE, CC_LOW, CC_WIFI };

static void ccTap(lv_event_t *e) {
    switch ((CcId)(uintptr_t)lv_event_get_user_data(e)) {
        case CC_BRIGHT:  settingsNextBrightness(); displaySetBacklight(uiBrightnessPercent()); break;
        case CC_SYNC:    if (!syncing && netHasCredentials()) { syncing = true; uiRequest(REQ_SYNC); } break;
        case CC_TIMEOUT: settingsNextTimeout(); break;
        case CC_RAISE:   settings.raiseToWake = !settings.raiseToWake; settingsSave(); break;
        case CC_LOW:     settings.lowPower = !settings.lowPower; settingsSave(); displaySetBacklight(uiBrightnessPercent()); break;
        case CC_WIFI:    uiGoLater(SCR_WIFI_LIST, LV_SCR_LOAD_ANIM_FADE_IN); return;
    }
    uiGoLater(SCR_CONTROL, LV_SCR_LOAD_ANIM_NONE);   // redraw with the new state
}

static void ccButton(lv_obj_t *s, int cx, int top, CcId id, const char *label, bool on, uint32_t onColor) {
    lv_obj_t *b = uiButton(s, cx - 40, top, 80, 90, ccTap, (void *)(uintptr_t)id);
    uiCircle(b, 40, 31, 62, on ? onColor : COL_FILL, 0);
    uint32_t ic = on ? 0x000000 : COL_TEXT;
    lv_obj_t *ib = uiBox(b, 27, 18, 26, 26);
    switch (id) {
        case CC_BRIGHT:  iconSun(ib, 0, 0, 26, ic); break;
        case CC_SYNC:    iconSync(ib, 0, 0, 26, ic); if (on) motionLoop(ib, LOOP_SPIN, MOTION_LOOP_FPS); break;   // U4
        case CC_TIMEOUT: iconTimer(ib, 0, 0, 26, ic); break;
        case CC_RAISE:   iconRaise26(ib, 0, 0, ic); break;
        case CC_LOW:     iconBolt26(ib, 0, 0, ic); break;
        case CC_WIFI:    iconWifi(ib, 0, 0, 26, ic); break;
    }
    lv_obj_t *l = uiLabel(b, &font_small, COL_SOFT, 0, 0, label);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 68);
}

static void controlRefresh() {}

static RefreshFn buildControl(lv_obj_t *s) {
    char b[16];
    snprintf(b, sizeof(b), "%u%%", settings.brightness);
    ccButton(s, 54, 24, CC_BRIGHT, b, true, COL_TEXT);
    ccButton(s, 140, 24, CC_SYNC, syncing ? "SYNCING" : (netHasCredentials() ? "SYNC" : "NO WI-FI"), syncing, COL_WEATHER);
    snprintf(b, sizeof(b), "%u S", settings.timeoutS);
    ccButton(s, 226, 24, CC_TIMEOUT, b, false, 0);
    ccButton(s, 54, 120, CC_RAISE, "RAISE", settings.raiseToWake, COL_ACTIVITY);
    ccButton(s, 140, 120, CC_LOW, "LOW PWR", settings.lowPower, COL_BATTERY);
    if (netLastSyncMs() == 0) strlcpy(b, netHasCredentials() ? "WI-FI" : "SET UP", sizeof(b));
    else                      strlcpy(b, netLastSyncOk() ? "WI-FI OK" : "WI-FI ERR", sizeof(b));
    ccButton(s, 226, 120, CC_WIFI, b, false, 0);
    uiRect(s, 122, 226, 36, 4, 0x48484A, 2);   // grab handle: swipe up to close
    return controlRefresh;
}

// ----- app grid -----------------------------------------------------------------------
static void openFromGrid(lv_event_t *e) {
    uiOpenApp((ScreenId)(uintptr_t)lv_event_get_user_data(e), SCR_GRID);
}

static void gridIcon(lv_obj_t *s, int cx, int top, ScreenId app, uint32_t color, const char *name) {
    lv_obj_t *b = uiButton(s, cx - 35, top, 70, 88, openFromGrid, (void *)(uintptr_t)app);
    uiCircle(b, 35, 28, 56, color, 0);
    lv_obj_t *ib = uiBox(b, 19, 12, 32, 32);
    switch (app) {
        case SCR_ACTIVITY: uiRing(ib, -2, -2, 36, 6, 0x000000, 780); break;
        case SCR_WEATHER:  iconSun(ib, 0, 0, 32, 0x000000); break;
        case SCR_LEVEL:    iconLevel(ib, 0, 0, 32, 0x000000); break;
        case SCR_TIMER:    uiRing(ib, 0, 0, 32, 5, 0x000000, 700); uiRect(ib, 15, 5, 3, 12, 0x000000, 1); break;
        case SCR_STOPWATCH: iconTimer(ib, 0, 0, 32, 0x000000); break;
        case SCR_GITHUB:   uiGlyph(ib, G_GH, 2, 2, 28, 0x000000); break;
        case SCR_MOUSE:    iconMouse(ib, 0, 0, 32, 0x000000); break;
        default:           iconGear(ib, 0, 0, 32, 0x000000); break;
    }
    lv_obj_t *l = uiLabel(b, &font_small, COL_TEXT, 0, 0, name);
    lv_obj_set_style_text_letter_space(l, 0, 0);   // "STOPWATCH" only fits the 70 px column without it
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 62);
}

static void gridRefresh() {}

// Two rows of four, all in view. Battery has no icon: it opens from the face and the Smart Stack.
static RefreshFn buildGrid(lv_obj_t *s) {
    gridIcon(s, 35, 24, SCR_ACTIVITY, COL_ACTIVITY, "ACTIVITY");
    gridIcon(s, 105, 24, SCR_WEATHER, COL_WEATHER, "WEATHER");
    gridIcon(s, 175, 24, SCR_MOUSE, COL_MOUSE, "MOUSE");
    gridIcon(s, 245, 24, SCR_LEVEL, COL_LEVEL, "LEVEL");
    gridIcon(s, 35, 128, SCR_TIMER, COL_TIMER, "TIMER");
    gridIcon(s, 105, 128, SCR_STOPWATCH, COL_STOPWATCH, "STOPWATCH");
    gridIcon(s, 175, 128, SCR_SETTINGS, COL_GREY, "SETTINGS");
    gridIcon(s, 245, 128, SCR_GITHUB, COL_TEXT, "GITHUB");
    return gridRefresh;
}

// ----- overlays -----------------------------------------------------------------------
static void sheetReleased(lv_event_t *e) {
    lv_obj_t *sl = (lv_obj_t *)lv_event_get_target(e);
    if (lv_slider_get_value(sl) >= 90) uiRequest(REQ_POWEROFF);
    else lv_slider_set_value(sl, 0, LV_ANIM_ON);
}

static void showSheet() {
    if (sheet) return;
    sheet = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(sheet);
    lv_obj_set_size(sheet, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(sheet, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(sheet, 225, 0);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);   // nothing underneath can be pressed
    lv_obj_remove_flag(sheet, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *sl = lv_slider_create(sheet);
    lv_obj_set_size(sl, 226, 56);
    lv_obj_align(sl, LV_ALIGN_CENTER, 0, -12);
    lv_slider_set_range(sl, 0, 100);
    lv_obj_set_style_bg_color(sl, lv_color_hex(COL_FILL), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(sl, 28, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(sl, 28, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sl, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, lv_color_hex(COL_WARN), LV_PART_KNOB);
    lv_obj_set_style_radius(sl, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(sl, -4, LV_PART_KNOB);
    lv_obj_add_event_cb(sl, sheetReleased, LV_EVENT_RELEASED, NULL);
    lv_obj_t *l = uiLabel(sl, &font_small, COL_SOFT, 0, 0, "SLIDE TO POWER OFF");
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 36, 0);

    lv_obj_t *c = uiLabel(sheet, &font_small, COL_GREY, 0, 0, "PRESS PWR TO CANCEL");
    lv_obj_align(c, LV_ALIGN_CENTER, 0, 40);
}

static void hideSheet() {
    if (sheet) { lv_obj_delete(sheet); sheet = nullptr; }
}

static lv_timer_t *noticeT = nullptr;

static void removeNotice(bool fromItsOwnEvent) {
    if (noticeT) { lv_timer_delete(noticeT); noticeT = nullptr; }
    if (!notice) return;
    if (fromItsOwnEvent) lv_obj_delete_async(notice);
    else                 lv_obj_delete(notice);
    notice = nullptr;
}

static void noticeTap(lv_event_t *) { removeNotice(true); }

static void noticeTimer(lv_timer_t *) {
    noticeT = nullptr;   // a one-shot timer deletes itself after this callback
    removeNotice(false);
}

static void showNotice(const char *big, const char *line1, const char *line2, uint32_t color, uint32_t ms) {
    removeNotice(false);
    notice = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(notice);
    lv_obj_set_size(notice, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(notice, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(notice, LV_OPA_COVER, 0);
    lv_obj_add_flag(notice, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(notice, noticeTap, LV_EVENT_CLICKED, NULL);

    lv_obj_t *ib = uiBox(notice, 0, 0, 44, 44);
    lv_obj_align(ib, LV_ALIGN_TOP_MID, 0, 28);
    iconBattery(ib, 0, 0, 44, color, 10);
    lv_obj_t *l = uiLabel(notice, &font_hero, color, 0, 0, big);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 76);
    l = uiLabel(notice, &font_label, COL_TEXT, 0, 0, line1);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 146);
    l = uiLabel(notice, &font_small, COL_GREY, 0, 0, line2);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 178);

    noticeT = lv_timer_create(noticeTimer, ms, NULL);
    lv_timer_set_repeat_count(noticeT, 1);
}

void uiShowLowBattery() {
    char b[8];
    snprintf(b, sizeof(b), "%u%%", battery.percent);
    showNotice(b, "LOW POWER MODE IS ON", "CHARGE SOON", COL_WARN, 4000);
}

void uiShowChargeMe() {
    char b[8];
    snprintf(b, sizeof(b), "%u%%", battery.percent);
    showNotice(b, "CHARGE ME", "SWITCHING OFF", COL_WARN, 60000);
}

// ----- events from the main loop -------------------------------------------------------
void uiOnPwr(PwrEvent e) {
    if (cur == SCR_WIFI) return;   // touch only: swipe right cancels (see "Touch first" in the spec)
    switch (e) {
        case PWR_CLICK:
            if (sheet)  { hideSheet(); return; }
            if (notice) { removeNotice(false); return; }
            uiGo(cur == SCR_FACE ? SCR_GRID : SCR_FACE, LV_SCR_LOAD_ANIM_FADE_IN);
            break;
        case PWR_DOUBLE:
            if (isApp(lastApp)) { backTarget = SCR_FACE; uiGo(lastApp, LV_SCR_LOAD_ANIM_FADE_IN); }
            break;
        case PWR_LONG:
            showSheet();
            break;
        default: break;
    }
}

void uiOnWake(bool backToFace) {
    enterNext = backToFace;   // M3: a long sleep replays the face's entry; a short one doesn't
    if (backToFace && cur != SCR_FACE && cur != SCR_WIFI) {
        hideSheet();
        uiGo(SCR_FACE, LV_SCR_LOAD_ANIM_NONE);
    } else {
        uiRefresh();
    }
}

void uiRefresh() {
    if (cur == SCR_LEVEL || cur == SCR_WIFI) { enterNext = false; if (curRefresh) curRefresh(); return; }
    uiGo(cur, LV_SCR_LOAD_ANIM_NONE);
}

void uiTick() {
    if (hdrTime) {
        char b[8];
        clockTimeText(b, sizeof(b));
        uiSetText(hdrTime, b);
    }
    if (curRefresh) curRefresh();
}

void uiSetSyncing(bool on) { syncing = on; }

void uiPortalDone(bool ok) {
    uiGo(ok ? SCR_FACE : wifiFrom, LV_SCR_LOAD_ANIM_FADE_IN);
}

// ----- startup (B1) ----------------------------------------------------------------------
// The hours turn, then settle into the face: 40 ticks appear round a ring the size of the face's
// step dial, "HoroDyne" rises in letter by letter, and on uiBootOutro() the ring slides to the
// dial's place while its ticks turn grey. The face then appears around it and fills (F1).
static const int BOOT_X = (SCREEN_W - DIAL) / 2, BOOT_Y = 36;   // ring at the top
static const int DIAL_X = 16, DIAL_Y = 60;                      // where buildFace puts the dial
static lv_obj_t *bootRing = nullptr, *bootTicks[TICKS], *bootWords[10];
static uint8_t   bootWordCount = 0;
static lv_point_precise_t bootPts[TICKS][2];   // lv_line keeps a pointer to its points
static bool      bootFinished = true;

static void execBootReveal(void *, int32_t v) {
    for (int i = 0; i < TICKS && i < v; i++)
        if (lv_obj_has_flag(bootTicks[i], LV_OBJ_FLAG_HIDDEN)) lv_obj_remove_flag(bootTicks[i], LV_OBJ_FLAG_HIDDEN);
}

static void execBootLetter(void *o, int32_t v) {   // v 0..256: fades in while rising 10 px
    lv_obj_set_style_opa((lv_obj_t *)o, (lv_opa_t)(v * 255 / 256), 0);
    lv_obj_set_style_translate_y((lv_obj_t *)o, 10 - v * 10 / 256, 0);
}

static void execBootOutro(void *o, int32_t v) {    // v 0..256
    lv_obj_set_pos((lv_obj_t *)o, BOOT_X + (DIAL_X - BOOT_X) * v / 256, BOOT_Y + (DIAL_Y - BOOT_Y) * v / 256);
    lv_color_t c = lv_color_mix(lv_color_hex(COL_LINE), lv_color_hex(COL_FACE), (uint8_t)(v * 255 / 256));
    for (auto t : bootTicks) lv_obj_set_style_line_color(t, c, 0);
    for (uint8_t i = 0; i < bootWordCount; i++) lv_obj_set_style_opa(bootWords[i], (lv_opa_t)(255 - v * 255 / 256), 0);
}

static void bootOutroDone(lv_anim_t *) { bootFinished = true; }

static lv_obj_t *bootFade(lv_obj_t *o, uint32_t delay) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, motionExecOpa);
    lv_anim_set_values(&a, 0, 255);
    lv_anim_set_duration(&a, 200);
    lv_anim_set_delay(&a, delay);
    lv_anim_start(&a);
    return o;
}

void uiBoot(bool animate) {
    lv_obj_t *s = lv_obj_create(NULL);   // not uiScreen(): no swipes while booting
    lv_obj_remove_style_all(s);
    lv_obj_set_style_bg_color(s, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    bootRing = nullptr;
    bootWordCount = 0;
    bootFinished = true;

    if (!animate) {   // Low Power Mode or a low battery: today's static splash
        lv_obj_t *l = uiLabel(s, &font_title, COL_TEXT, 0, 0, "HoroDyne");
        lv_obj_align(l, LV_ALIGN_CENTER, 0, -12);
        l = uiLabel(s, &font_small, COL_GREY, 0, 0, VERSION_TEXT);
        lv_obj_align(l, LV_ALIGN_CENTER, 0, 30);
        l = uiLabel(s, &font_small, COL_SOFT, 0, 0, "SENJU");
        lv_obj_align(l, LV_ALIGN_BOTTOM_RIGHT, -22, -16);
        lv_screen_load(s);   // the first uiGo() deletes it
        return;
    }

    // Ring: each tick its own small lv_line, so revealing one repaints only that tick. Same
    // geometry as the face's lv_scale (ROUND_INNER, 9 px ticks inside a 2 px arc width).
    bootRing = uiBox(s, BOOT_X, BOOT_Y, DIAL, DIAL);
    const float c = DIAL / 2.0f, rOut = c - 2, rIn = rOut - 9;
    for (int i = 0; i < TICKS; i++) {
        float a = i * 2 * (float)M_PI / TICKS, sx = sinf(a), cy = -cosf(a);
        int x1 = (int)lroundf(c + rOut * sx), y1 = (int)lroundf(c + rOut * cy);
        int x2 = (int)lroundf(c + rIn * sx),  y2 = (int)lroundf(c + rIn * cy);
        int ox = LV_MIN(x1, x2) - 1, oy = LV_MIN(y1, y2) - 1;
        bootPts[i][0] = { x1 - ox, y1 - oy };
        bootPts[i][1] = { x2 - ox, y2 - oy };
        lv_obj_t *t = lv_line_create(bootRing);
        lv_line_set_points(t, bootPts[i], 2);
        lv_obj_set_pos(t, ox, oy);
        lv_obj_set_style_line_width(t, 2, 0);
        lv_obj_set_style_line_color(t, lv_color_hex(COL_FACE), 0);
        lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(t, LV_OBJ_FLAG_HIDDEN);
        bootTicks[i] = t;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, bootRing);
    lv_anim_set_exec_cb(&a, execBootReveal);
    lv_anim_set_values(&a, 0, TICKS);
    lv_anim_set_duration(&a, 600);   // one tick every 15 ms, clockwise
    lv_anim_set_path_cb(&a, lv_anim_path_linear);
    lv_anim_start(&a);

    // "HoroDyne" as 8 labels (font_title has exactly these letters), centred below the ring.
    static const char NAME[] = "HoroDyne";
    int w = 0;
    for (int i = 0; NAME[i]; i++) w += lv_font_get_glyph_width(&font_title, NAME[i], NAME[i + 1]);
    int x = (SCREEN_W - w) / 2, y = BOOT_Y + DIAL - 4;
    for (int i = 0; NAME[i]; i++) {
        char ch[2] = { NAME[i], 0 };
        lv_obj_t *l = uiLabel(s, &font_title, COL_TEXT, x, y, ch);
        x += lv_font_get_glyph_width(&font_title, NAME[i], NAME[i + 1]);
        lv_anim_init(&a);
        lv_anim_set_var(&a, l);
        lv_anim_set_exec_cb(&a, execBootLetter);
        lv_anim_set_values(&a, 0, 256);
        lv_anim_set_duration(&a, 200);
        lv_anim_set_delay(&a, 200 + i * 40);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);   // early apply: hidden and 10 px low until its turn
        bootWords[bootWordCount++] = l;
    }
    int vy = LV_MIN(y + lv_font_get_line_height(&font_title), SCREEN_H - 34);
    lv_obj_t *v = uiLabel(s, &font_small, COL_GREY, 0, 0, VERSION_TEXT);
    lv_obj_align(v, LV_ALIGN_TOP_MID, 0, vy);
    bootWords[bootWordCount++] = bootFade(v, 600);
    lv_obj_t *dev = uiLabel(s, &font_small, COL_SOFT, 0, 0, "SENJU");
    lv_obj_align(dev, LV_ALIGN_BOTTOM_RIGHT, -22, -16);
    bootWords[bootWordCount++] = bootFade(dev, 600);
    lv_screen_load(s);   // the first uiGo() deletes it
}

void uiBootOutro() {
    if (!bootRing) return;   // static splash: nothing to play
    // Whatever the intro hadn't drawn yet (a long IMU start-up) is finished at once.
    lv_anim_delete(bootRing, execBootReveal);
    execBootReveal(nullptr, TICKS);
    for (uint8_t i = 0; i < bootWordCount; i++) {
        lv_anim_delete(bootWords[i], NULL);
        lv_obj_set_style_translate_y(bootWords[i], 0, 0);
    }
    bootFinished = false;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, bootRing);
    lv_anim_set_exec_cb(&a, execBootOutro);
    lv_anim_set_values(&a, 0, 256);
    lv_anim_set_duration(&a, 300);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, bootOutroDone);
    lv_anim_start(&a);
}

bool uiBootDone() { return bootFinished; }

void uiBegin() {
    enterNext = true;   // the boot hands over to the face's dial fill (F1)
    bootRing = nullptr;   // uiGo deletes the boot screen
    uiGo(SCR_FACE, LV_SCR_LOAD_ANIM_NONE);
}

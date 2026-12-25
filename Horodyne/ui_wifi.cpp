// The Wi-Fi screens: saved and nearby networks, and one network. The phone setup page is in ui_apps.cpp.
#include "ui_internal.h"
#include "svc_net.h"
#include "svc_wifi_store.h"
#include "hal_battery.h"

static const uint32_t RESCAN_MS = 60000;   // reopening the list within a minute reuses the last scan
static lv_obj_t *wList;
static char      pick[33];                 // the network the second screen is about
static lv_obj_t *nStatus, *nForget;
static bool      forgetSure;

// Names are UTF-8 and the fonts only have ASCII: anything else shows as one "?" per character.
static void shownName(char *out, size_t n, const char *ssid) {
    size_t k = 0;
    for (; *ssid && k + 1 < n; ssid++) {
        uint8_t c = *ssid;
        if ((c & 0xC0) == 0x80) continue;
        out[k++] = c >= 0x20 && c < 0x7F ? c : '?';
    }
    out[k] = 0;
}

static const char *strength(int rssi) { return rssi >= -60 ? "STRONG" : rssi >= -75 ? "FAIR" : "WEAK"; }

static void noRefresh() {}

// ----- list -------------------------------------------------------------------------------
static void section(const char *title) {
    lv_obj_t *b = uiBox(wList, 0, 0, SCREEN_W, 30);
    lv_obj_add_flag(b, LV_OBJ_FLAG_GESTURE_BUBBLE);
    uiLabel(b, &font_small, COL_GREY, 24, 9, title);
}

static lv_obj_t *row(int h, lv_event_cb_t cb, void *data) {
    lv_obj_t *r = uiButton(wList, 0, 0, SCREEN_W, h, cb, data);
    uiRect(r, 24, h - 1, 232, 1, COL_CARD, 0);
    return r;
}

static void netRow(const char *ssid, const char *meta, uint32_t color, lv_event_cb_t cb, uint8_t i) {
    lv_obj_t *r = row(58, cb, (void *)(uintptr_t)i);
    uiGlyph(r, G_WIFI, 24, 18, 20, color);
    char name[33];
    shownName(name, sizeof(name), ssid);
    uiDots(uiLabel(r, &font_label, COL_TEXT, 56, 6, name), 200);
    uiDots(uiLabel(r, &font_small, COL_GREY, 56, 34, meta), 200);
}

static void openNet(const char *ssid) {
    strlcpy(pick, ssid, sizeof(pick));
    netJoinClear();
    uiGoLater(SCR_WIFI_NET, LV_SCR_LOAD_ANIM_FADE_IN);
}

static void openPortal() {
    uiGoLater(SCR_WIFI, LV_SCR_LOAD_ANIM_FADE_IN);
    uiRequest(REQ_PORTAL_START);
}

// The screen is rebuilt whenever either list changes, so an index stays good until the tap.
static void savedTap(lv_event_t *e) {
    uint8_t i = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    if (i < wifiStoreCount()) openNet(wifiStoreAt(i).ssid);
}

static void nearTap(lv_event_t *e) {
    uint8_t i = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= netNearCount()) return;
    if (netNearAt(i).open) openNet(netNearAt(i).ssid);
    else                   openPortal();   // its password is typed on the phone
}

static void phoneTap(lv_event_t *) { openPortal(); }
static void scanTap(lv_event_t *)  { uiRequest(REQ_WIFI_SCAN); }

static void autoScan(lv_timer_t *) { if (uiCurrent() == SCR_WIFI_LIST) uiRequest(REQ_WIFI_SCAN); }

RefreshFn buildWifiList(lv_obj_t *s) {
    // A rebuild in place (a scan finished) keeps the scroll position; the old list still exists here.
    int32_t y = uiEntering() || !wList ? 0 : lv_obj_get_scroll_y(wList);
    uiHeader(s, "WI-FI", COL_GREY);
    wList = lv_obj_create(s);
    lv_obj_remove_style_all(wList);
    lv_obj_set_pos(wList, 0, 36);
    lv_obj_set_size(wList, SCREEN_W, SCREEN_H - 36);
    lv_obj_set_flex_flow(wList, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(wList, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(wList, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(wList, LV_OBJ_FLAG_GESTURE_BUBBLE);

    ScanState st = netScanState();
    bool radio = batteryRadioOk();
    char b[40];

    if (wifiStoreCount()) section("SAVED");
    for (uint8_t i = 0; i < wifiStoreCount(); i++) {
        const SavedWifi &n = wifiStoreAt(i);
        const NearWifi *near = netNearFind(n.ssid);
        const char *range = near ? "IN RANGE" : st == SCAN_OK ? "NOT IN RANGE" : "";
        snprintf(b, sizeof(b), "%s%s%s", i == 0 ? "LAST USED" : "", i == 0 && range[0] ? " - " : "", range);
        netRow(n.ssid, b[0] ? b : "SAVED", near ? COL_ACTIVITY : COL_GREY, savedTap, i);
    }

    section(!radio ? "BATTERY TOO LOW FOR WI-FI" : st == SCAN_BUSY ? "AVAILABLE - SCANNING" :
            st == SCAN_FAILED ? "AVAILABLE - SCAN FAILED" : "AVAILABLE");
    uint8_t others = 0;
    for (uint8_t i = 0; i < netNearCount(); i++) {
        const NearWifi &n = netNearAt(i);
        if (wifiStoreFind(n.ssid) >= 0) continue;
        others++;
        snprintf(b, sizeof(b), "%s - %s", strength(n.rssi), n.open ? "OPEN" : "PASSWORD");
        netRow(n.ssid, b, COL_WEATHER, nearTap, i);
    }
    if (!others && st == SCAN_OK) section("NO OTHER NETWORKS FOUND");
    if (radio && st != SCAN_BUSY) uiLabel(row(52, scanTap, NULL), &font_label, COL_TEXT, 24, 13, "SCAN AGAIN");
    uiLabel(row(52, phoneTap, NULL), &font_label, COL_TEXT, 24, 13, "ADD WITH PHONE");

    if (y > 0) { lv_obj_update_layout(wList); lv_obj_scroll_to_y(wList, y, LV_ANIM_OFF); }
    if (uiEntering() && radio && st != SCAN_BUSY && (st != SCAN_OK || netScanAgeMs() > RESCAN_MS)) {
        lv_timer_t *t = lv_timer_create(autoScan, 300, NULL);   // after the fade
        lv_timer_set_repeat_count(t, 1);
    }
    return noRefresh;
}

// ----- one network --------------------------------------------------------------------------
static void say(const char *text, uint32_t color) {
    uiSetText(nStatus, text);
    lv_obj_set_style_text_color(nStatus, lv_color_hex(color), 0);
}

static void connectTap(lv_event_t *) {
    if (!batteryRadioOk()) { say("BATTERY TOO LOW FOR WI-FI", COL_WARN); return; }
    netJoinPrepare(pick);
    uiRequest(REQ_WIFI_JOIN);
    uiGoLater(SCR_WIFI_NET, LV_SCR_LOAD_ANIM_NONE);   // redraw as connecting
}

static void forgetTap(lv_event_t *) {
    if (uiSyncing()) { say("BUSY, TRY AGAIN IN A MOMENT", COL_WARN); return; }   // the worker is reading the list
    if (!forgetSure) { forgetSure = true; uiSetText(nForget, "SURE?"); return; }
    wifiStoreForget(pick);
    uiGoLater(SCR_WIFI_LIST, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
}

static lv_obj_t *middle(lv_obj_t *s, const lv_font_t *f, uint32_t c, int y, const char *t) {
    lv_obj_t *l = uiLabel(s, f, c, 20, y, t);
    lv_obj_set_width(l, 240);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}

RefreshFn buildWifiNet(lv_obj_t *s) {
    uiHeader(s, "WI-FI", COL_GREY);
    char name[33];
    shownName(name, sizeof(name), pick);
    uiDots(middle(s, &font_label, COL_TEXT, 56, name), 240);

    bool saved = wifiStoreFind(pick) >= 0;
    const NearWifi *near = netNearFind(pick);
    nStatus = middle(s, &font_small, COL_GREY, 92, "");
    lv_obj_t *note = middle(s, &font_small, COL_GREY, 118, "");
    JoinState st = netJoinState();
    bool mine = !strcmp(netJoinSsid(), pick);
    if (!mine && st != JOIN_BUSY) st = JOIN_NONE;
    switch (st) {
        case JOIN_BUSY:
            say(mine ? "CONNECTING" : "BUSY WITH ANOTHER NETWORK", COL_WEATHER);
            break;
        case JOIN_OK:
            say("CONNECTED", COL_ACTIVITY);
            uiSetText(note, netLastSyncOk() ? "TIME UPDATED, WI-FI IS OFF AGAIN" : "BUT THE TIME DID NOT UPDATE");
            break;
        case JOIN_FAILED:
            say("COULD NOT CONNECT", COL_WARN);
            uiSetText(note, saved ? "OUT OF RANGE, OR THE PASSWORD CHANGED" : "TRY AGAIN CLOSER TO IT");
            break;
        default:
            say(near ? strength(near->rssi) : saved ? "SAVED" : "OPEN NETWORK", COL_GREY);
            break;
    }

    nForget = nullptr;
    forgetSure = false;
    if (st == JOIN_BUSY) return noRefresh;   // no buttons until it ends
    if (saved) {
        nForget = pill(s, 20, 115, "FORGET", COL_FILL, forgetTap, NULL);
        pill(s, 145, 115, "CONNECT", COL_WEATHER, connectTap, NULL);
    } else {
        pill(s, 75, 130, "CONNECT", COL_WEATHER, connectTap, NULL);
    }
    return noRefresh;
}

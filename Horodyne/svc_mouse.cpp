#include "svc_mouse.h"
#include "config.h"
#include "hal_imu.h"
#include "hal_battery.h"
#include "svc_settings.h"
#include "mouse_motion.h"
#include <esp32-hal-alloc-ble-mem.h>   // tells the core at boot to keep Bluetooth's memory
#include <esp_bt.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include <host/ble_hs.h>
#include <host/util/util.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>

// NimBLE directly, not the core's BLE library: that one leaks its services every time Bluetooth is
// switched off, and it forgets a saved computer as soon as someone claims to be it and asks to pair.
extern "C" void ble_store_config_init(void);   // no header declares it

static const char *NAME = "HoroDyne";
static const uint16_t APPEARANCE_MOUSE = 0x03C2;
static const uint16_t NONE = BLE_HS_CONN_HANDLE_NONE;

// Written by the Bluetooth task's callbacks and read by the loop, one word each.
static volatile MouseState state = MOUSE_OFF;
static volatile MouseHint  hint = MHINT_NONE;
static volatile uint16_t   conn = NONE;
static volatile bool       pairing = false;      // PAIR was tapped: a new computer may come in
static volatile bool       codeShown = false;    // on this connection
static volatile bool       listening = false;    // the computer asked for our movement reports
static volatile bool       stopping = false;
static volatile uint32_t   code = 0;
static volatile uint32_t   linkedAt = 0;         // when the computer connected
static volatile uint16_t   sendEveryMs = 15;
static volatile uint8_t    paired = 0;

// Loop only.
static uint32_t pairingSince = 0, lastSendMs = 0, lastFeedUs = 0, lastMoveMs = 0;
static uint8_t  buttons = 0, sentButtons = 0;
static uint8_t  ownAddr = 0;

// ----- what the computer reads about us (HID over GATT) ----------------------------
static const uint8_t REPORT_MAP[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01,               // Generic Desktop, Mouse, Collection (Application)
    0x85, 0x01, 0x09, 0x01, 0xA1, 0x00,               //   Report ID 1, Pointer, Collection (Physical)
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03,               //     Buttons 1-3 (the third is never pressed)
    0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x05, 0x81, 0x03,               //     5 bits of padding
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31,               //     X, Y: relative, 16 bits each
    0x16, 0x01, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x06,
    0xC0, 0xC0
};
static const uint8_t HID_INFO[]   = { 0x11, 0x01, 0x00, 0x02 };          // HID 1.11, no country, connectable
static const uint8_t PNP_ID[]     = { 0x01, 0xE5, 0x02, 0x01, 0x00, 0x00, 0x01 };   // Bluetooth SIG id 0x02E5 Espressif
static const uint8_t REPORT_REF[] = { 0x01, 0x01 };                      // report 1, input
static const uint8_t PROTOCOL[]   = { 0x01 };                            // report protocol, not boot
static uint16_t reportHandle;

static const ble_uuid16_t U_DIS = BLE_UUID16_INIT(0x180A), U_BAS = BLE_UUID16_INIT(0x180F), U_HID = BLE_UUID16_INIT(0x1812),
                          U_MAKER = BLE_UUID16_INIT(0x2A29), U_PNP = BLE_UUID16_INIT(0x2A50), U_LEVEL = BLE_UUID16_INIT(0x2A19),
                          U_INFO = BLE_UUID16_INIT(0x2A4A), U_MAP = BLE_UUID16_INIT(0x2A4B), U_CONTROL = BLE_UUID16_INIT(0x2A4C),
                          U_REPORT = BLE_UUID16_INIT(0x2A4D), U_PROTOCOL = BLE_UUID16_INIT(0x2A4E), U_REF = BLE_UUID16_INIT(0x2908);

static int reply(struct ble_gatt_access_ctxt *c, const void *data, uint16_t len) {
    return os_mbuf_append(c->om, data, len) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int onAccess(uint16_t, uint16_t, struct ble_gatt_access_ctxt *c, void *) {
    if (c->op == BLE_GATT_ACCESS_OP_WRITE_CHR) return 0;   // suspend or protocol: nothing to change here
    if (c->op == BLE_GATT_ACCESS_OP_READ_DSC) return reply(c, REPORT_REF, sizeof(REPORT_REF));
    if (c->op != BLE_GATT_ACCESS_OP_READ_CHR) return BLE_ATT_ERR_UNLIKELY;
    switch (ble_uuid_u16(c->chr->uuid)) {
        case 0x2A29: return reply(c, NAME, strlen(NAME));
        case 0x2A50: return reply(c, PNP_ID, sizeof(PNP_ID));
        case 0x2A4A: return reply(c, HID_INFO, sizeof(HID_INFO));
        case 0x2A4B: return reply(c, REPORT_MAP, sizeof(REPORT_MAP));
        case 0x2A4E: return reply(c, PROTOCOL, sizeof(PROTOCOL));
        case 0x2A19: { uint8_t pct = battery.present ? battery.percent : 100; return reply(c, &pct, 1); }
        case 0x2A4D: { static const uint8_t still[5] = { 0 }; return reply(c, still, sizeof(still)); }
        default:     return BLE_ATT_ERR_UNLIKELY;
    }
}

static struct ble_gatt_dsc_def reportDsc[] = {
    { &U_REF.u, BLE_ATT_F_READ | BLE_ATT_F_READ_ENC, 0, onAccess, NULL },
    {}
};
static const struct ble_gatt_chr_def disChr[] = {
    { &U_MAKER.u, onAccess, NULL, NULL, BLE_GATT_CHR_F_READ, 0, NULL, NULL },
    { &U_PNP.u,   onAccess, NULL, NULL, BLE_GATT_CHR_F_READ, 0, NULL, NULL },
    {}
};
static const struct ble_gatt_chr_def basChr[] = {
    { &U_LEVEL.u, onAccess, NULL, NULL, BLE_GATT_CHR_F_READ, 0, NULL, NULL },
    {}
};
static const struct ble_gatt_chr_def hidChr[] = {
    { &U_INFO.u,     onAccess, NULL, NULL, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC, 0, NULL, NULL },
    { &U_MAP.u,      onAccess, NULL, NULL, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC, 0, NULL, NULL },
    { &U_CONTROL.u,  onAccess, NULL, NULL, BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC, 0, NULL, NULL },
    { &U_PROTOCOL.u, onAccess, NULL, NULL, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC, 0, NULL, NULL },
    { &U_REPORT.u,   onAccess, NULL, reportDsc, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_NOTIFY, 0, &reportHandle, NULL },
    {}
};
static const struct ble_gatt_svc_def SERVICES[] = {
    { BLE_GATT_SVC_TYPE_PRIMARY, &U_DIS.u, NULL, disChr },
    { BLE_GATT_SVC_TYPE_PRIMARY, &U_BAS.u, NULL, basChr },
    { BLE_GATT_SVC_TYPE_PRIMARY, &U_HID.u, NULL, hidChr },
    {}
};

// ----- connection ------------------------------------------------------------------
static int onGap(struct ble_gap_event *e, void *);

static void countPaired() {
    int n = 0;
    if (ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC, &n) == 0) paired = (uint8_t)n;
}

// Lets a computer find us. Without PAIR only saved ones may, so then we don't show up in their lists.
static void advertise() {
    if (stopping || conn != NONE) return;
    ble_gap_adv_stop();
    countPaired();
    if (!pairing && !paired) { state = MOUSE_UNPAIRED; return; }

    struct ble_hs_adv_fields f = {};
    f.flags = BLE_HS_ADV_F_BREDR_UNSUP | (pairing ? BLE_HS_ADV_F_DISC_GEN : 0);
    f.uuids16 = &U_HID;
    f.num_uuids16 = 1;
    f.uuids16_is_complete = 1;
    f.appearance = APPEARANCE_MOUSE;
    f.appearance_is_present = 1;
    f.name = (const uint8_t *)NAME;
    f.name_len = strlen(NAME);
    f.name_is_complete = 1;
    struct ble_gap_adv_params p = {};
    p.conn_mode = BLE_GAP_CONN_MODE_UND;
    p.disc_mode = pairing ? BLE_GAP_DISC_MODE_GEN : BLE_GAP_DISC_MODE_NON;
    p.itvl_min = 32;   // x 0.625 ms: 20-30 ms, so a saved computer is back within a second or two
    p.itvl_max = 48;
    int rc = ble_gap_adv_set_fields(&f);
    if (rc == 0) rc = ble_gap_adv_start(ownAddr, NULL, BLE_HS_FOREVER, &p, onGap, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) { Serial.printf("mouse: can't advertise, error %d\n", rc); state = MOUSE_FAILED; return; }
    state = pairing ? MOUSE_PAIRING : MOUSE_SEARCHING;
}

static void drop(uint16_t handle, MouseHint why) {
    if (why != MHINT_NONE) hint = why;
    ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);   // onGap's DISCONNECT advertises again
}

static bool isSaved(const ble_addr_t &who) {
    ble_addr_t list[4];
    int n = 0;
    if (ble_store_util_bonded_peers(list, &n, 4) != 0) return false;
    for (int i = 0; i < n; i++) if (!ble_addr_cmp(&list[i], &who)) return true;
    return false;
}

// The connection interval the computer chose. Reports go out no faster, or they would queue up as lag.
static void takeInterval(const struct ble_gap_conn_desc &d) {
    uint32_t ms = (d.conn_itvl * 5 + 3) / 4;
    sendEveryMs = ms < 8 ? 8 : ms > 100 ? 100 : ms;
}

static int onEncrypted(uint16_t handle, int status) {
    struct ble_gap_conn_desc d;
    if (ble_gap_conn_find(handle, &d) != 0) return 0;
    // Encrypted isn't enough: a computer that can't show or type a code would pair without one.
    if (status != 0 || !d.sec_state.encrypted || !d.sec_state.authenticated) {
        Serial.printf("mouse: refused, encryption status %d, authenticated %d\n", status, d.sec_state.authenticated);
        if (status == 0) ble_store_util_delete_peer(&d.peer_id_addr);
        drop(handle, pairing ? MHINT_BAD_CODE : MHINT_REMOVE);
        return 0;
    }
    if (pairing && !codeShown) {   // a saved computer got in first: make room for the new one
        drop(handle, MHINT_NONE);
        return 0;
    }
    pairing = false;
    hint = MHINT_NONE;
    takeInterval(d);
    struct ble_gap_upd_params p = {};
    p.itvl_min = 9;    // x 1.25 ms: 11.25-15 ms, what computers grant a mouse
    p.itvl_max = 12;
    p.supervision_timeout = 400;   // x 10 ms
    ble_gap_update_params(handle, &p);
    state = MOUSE_READY;
    Serial.println("mouse: ready");
    return 0;
}

static int onGap(struct ble_gap_event *e, void *) {
    struct ble_gap_conn_desc d;
    switch (e->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (e->connect.status != 0) { conn = NONE; advertise(); return 0; }
            listening = false;
            codeShown = false;
            linkedAt = millis();
            state = MOUSE_LINKING;
            conn = e->connect.conn_handle;
            // Ask for encryption only where it can work. An unknown computer without PAIR gets no
            // pairing prompt; mouseUpdate() drops it if it stays.
            if (ble_gap_conn_find(conn, &d) == 0 && (pairing || isSaved(d.peer_id_addr))) ble_gap_security_initiate(conn);
            return 0;
        case BLE_GAP_EVENT_DISCONNECT:
            Serial.printf("mouse: disconnected, reason 0x%x\n", e->disconnect.reason);
            if (e->disconnect.reason == BLE_HS_ERR_HCI_BASE + BLE_ERR_PINKEY_MISSING) hint = MHINT_REMOVE;
            else if (codeShown && state != MOUSE_READY) hint = MHINT_BAD_CODE;
            listening = false;
            conn = NONE;
            advertise();
            return 0;
        case BLE_GAP_EVENT_ENC_CHANGE:
            return onEncrypted(e->enc_change.conn_handle, e->enc_change.status);
        case BLE_GAP_EVENT_PASSKEY_ACTION: {
            if (!pairing) { drop(e->passkey.conn_handle, MHINT_TAP_PAIR); return 0; }
            if (e->passkey.params.action != BLE_SM_IOACT_DISP) { drop(e->passkey.conn_handle, MHINT_BAD_CODE); return 0; }
            struct ble_sm_io io = {};
            io.action = BLE_SM_IOACT_DISP;
            io.passkey = esp_random() % 1000000;   // never printed: the log may be on that computer
            code = io.passkey;
            codeShown = true;
            state = MOUSE_CODE;
            ble_sm_inject_io(e->passkey.conn_handle, &io);
            return 0;
        }
        case BLE_GAP_EVENT_REPEAT_PAIRING:   // a saved computer lost its half and wants to pair again
            if (!pairing) { hint = MHINT_TAP_PAIR; return BLE_GAP_REPEAT_PAIRING_IGNORE; }
            if (ble_gap_conn_find(e->repeat_pairing.conn_handle, &d) == 0) ble_store_util_delete_peer(&d.peer_id_addr);
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        case BLE_GAP_EVENT_SUBSCRIBE:
            if (e->subscribe.attr_handle == reportHandle) listening = e->subscribe.cur_notify;
            return 0;
        case BLE_GAP_EVENT_CONN_UPDATE:
            if (ble_gap_conn_find(e->conn_update.conn_handle, &d) == 0) takeInterval(d);
            return 0;
        default:
            return 0;
    }
}

// ----- on and off ------------------------------------------------------------------
static void onSync() {
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) rc = ble_hs_id_infer_auto(0, &ownAddr);
    if (rc != 0) { Serial.printf("mouse: no address, error %d\n", rc); state = MOUSE_FAILED; return; }
    advertise();
}

static void hostTask(void *) {
    nimble_port_run();   // until nimble_port_stop()
    nimble_port_freertos_deinit();
}

static bool radioStart() {
    int rc = nimble_port_init();
    if (rc != ESP_OK) { Serial.printf("mouse: Bluetooth didn't start, error 0x%x\n", rc); return false; }
    ble_hs_cfg.sync_cb = onSync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;   // a fourth computer replaces the oldest
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;           // we show a code, the computer types it
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;   // ID: phones and Macs change address
    ble_svc_gap_init();
    ble_svc_gatt_init();
    rc = ble_gatts_count_cfg(SERVICES);
    if (rc == 0) rc = ble_gatts_add_svcs(SERVICES);
    if (rc == 0) rc = ble_svc_gap_device_name_set(NAME);
    if (rc == 0) rc = ble_svc_gap_device_appearance_set(APPEARANCE_MOUSE);
    if (rc != 0) { Serial.printf("mouse: services failed, error %d\n", rc); nimble_port_deinit(); return false; }
    ble_store_config_init();
    nimble_port_freertos_init(hostTask);
    return true;
}

bool mouseStart() {
    if (state != MOUSE_OFF) return state != MOUSE_FAILED;
    stopping = false;
    pairing = false;
    codeShown = false;
    listening = false;
    hint = MHINT_NONE;
    conn = NONE;
    buttons = sentButtons = 0;
    lastFeedUs = 0;
    lastMoveMs = millis();
    mmReset((MouseHold)settings.mouseHold);
    state = MOUSE_STARTING;   // before the radio: its task moves it on
    if (!imuMouseMode(true)) { Serial.println("mouse: the gyroscope didn't start"); state = MOUSE_FAILED; return false; }
    if (!radioStart()) { imuMouseMode(false); state = MOUSE_FAILED; return false; }
    return true;
}

static bool send(uint8_t b, int16_t dx, int16_t dy) {
    uint8_t r[5] = { b, (uint8_t)dx, (uint8_t)(dx >> 8), (uint8_t)dy, (uint8_t)(dy >> 8) };
    struct os_mbuf *om = ble_hs_mbuf_from_flat(r, sizeof(r));
    return om && ble_gatts_notify_custom(conn, reportHandle, om) == 0;   // takes om, also when it fails
}

void mouseStop() {
    if (state == MOUSE_OFF) return;
    if (state == MOUSE_READY && sentButtons) { send(0, 0, 0); delay(sendEveryMs * 3); }   // time to go out before the link does
    stopping = true;
    if (esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_IDLE) {
        int rc = nimble_port_stop();   // ends the connection too
        if (rc == 0) rc = nimble_port_deinit();
        if (rc != 0) Serial.printf("mouse: Bluetooth didn't stop, error %d\n", rc);
    }
    imuMouseMode(false);
    conn = NONE;
    buttons = sentButtons = 0;
    state = MOUSE_OFF;
}

bool       mouseOn()     { return state != MOUSE_OFF; }
MouseState mouseState()  { return state; }
MouseHint  mouseHint()   { return hint; }
uint32_t   mouseCode()   { return code; }
uint8_t    mousePaired() { return paired; }
bool       mouseSteady() { return mmSteady(); }
uint32_t   mouseLastMoveMs() { return lastMoveMs; }

// ----- every pass of the loop ------------------------------------------------------
void mouseUpdate(bool move) {
    if (state == MOUSE_OFF || state == MOUSE_FAILED) return;
    uint32_t now = millis();

    if (pairing && conn == NONE && now - pairingSince > MOUSE_PAIR_MS) { pairing = false; advertise(); }
    // A computer that connects and never finishes would keep the others out.
    uint16_t c = conn;
    int32_t waited = millis() - linkedAt;   // not now: the other task may have connected since
    if (c != NONE && state != MOUSE_READY && waited > (pairing ? 40000 : 10000)) {
        linkedAt = now;
        drop(c, pairing ? MHINT_BAD_CODE : MHINT_TAP_PAIR);
    }

    float w[3], g[3];
    if (imuReadMotion(w, g)) {
        uint32_t us = micros();
        if (lastFeedUs) mmFeed(w, g, (us - lastFeedUs) / 1e6f);
        lastFeedUs = us;
    }

    int16_t dx = 0, dy = 0;
    if (state != MOUSE_READY || !listening || !move) mmTake(dx, dy);   // throw it away, or the pointer leaps later
    if (state != MOUSE_READY || !listening) { sentButtons = 0; return; }
    bool click = buttons != sentButtons;   // a click doesn't wait for the next slot
    if (!click && now - lastSendMs < sendEveryMs) return;
    dx = dy = 0;
    if (move) mmTake(dx, dy);
    if (!click && !dx && !dy) return;
    uint8_t b = buttons;
    if (!send(b, dx, dy)) { mmPutBack(dx, dy); return; }   // out of buffers for a moment
    sentButtons = b;
    lastSendMs = now;
    if (dx || dy) lastMoveMs = now;
}

void mouseButton(MouseButton b, bool down) {
    uint8_t was = buttons;
    buttons = down ? buttons | b : buttons & ~b;
    if (buttons == was) return;
    mmFreeze(down ? MOUSE_PRESS_FREEZE_S : MOUSE_RELEASE_FREEZE_S);
    mouseUpdate(true);   // now, not after the button has been redrawn
}

void mousePair() {
    if (state == MOUSE_OFF || state == MOUSE_FAILED || state == MOUSE_STARTING) return;
    hint = MHINT_NONE;
    pairing = true;
    pairingSince = millis();
    uint16_t c = conn;
    if (c != NONE) drop(c, MHINT_NONE);   // advertises for pairing once it's gone
    else           advertise();
}

void mouseForgetAll() {
    if (state == MOUSE_OFF || state == MOUSE_FAILED || state == MOUSE_STARTING) return;
    pairing = false;
    hint = MHINT_NONE;
    ble_addr_t list[4];
    int n = 0;
    if (ble_store_util_bonded_peers(list, &n, 4) == 0)
        for (int i = 0; i < n; i++) ble_gap_unpair(&list[i]);   // also ends its connection
    if (n) hint = MHINT_REMOVE;   // the computers don't know
    countPaired();
    if (conn == NONE) advertise();
}

// ----- serial ----------------------------------------------------------------------
static void printHeap(const char *when) {
    Serial.printf("mouse: %s: %u bytes of internal memory free, largest block %u, lowest ever %u\n", when,
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
}

void mouseDebugPrint() {
    static const char *const names[] = { "off", "failed", "starting", "unpaired", "pairing", "code", "searching", "linking", "ready" };
    Serial.printf("mouse: %s, hint %d, %u paired, listening %d, a report every %u ms, steady %d, worn %u\n", names[state], (int)hint,
                  paired, (int)listening, sendEveryMs, (int)mmSteady(), settings.mouseHold);
    printHeap("now");
}

void mouseDebugCycle(int n) {
    if (state != MOUSE_OFF) { Serial.println("mouse: leave the Mouse app first"); return; }
    printHeap("before");
    for (int i = 1; i <= n; i++) {
        uint32_t t0 = millis();
        bool ok = mouseStart();
        while (ok && state == MOUSE_STARTING && millis() - t0 < 3000) delay(5);
        uint32_t t1 = millis();
        MouseState reached = state;
        if (i == 1) {
            printHeap("while on");
            float w[3], g[3];
            delay(500);   // the gyroscope takes a moment to start
            bool read = ok && imuReadMotion(w, g);
            if (read) Serial.printf("mouse: turning %.1f %.1f %.1f dps, gravity %.2f %.2f %.2f g\n", w[0], w[1], w[2], g[0], g[1], g[2]);
            else      Serial.println("mouse: the motion sensor can't be read");
        }
        mouseStop();
        esp_task_wdt_reset();
        Serial.printf("mouse: cycle %d: %s, on in %lu ms, off in %lu ms\n", i, ok && reached != MOUSE_STARTING && reached != MOUSE_FAILED ? "ok" : "FAILED",
                      (unsigned long)(t1 - t0), (unsigned long)(millis() - t1));
        printHeap("after");
        if (!ok) return;
    }
    delay(200);
    imuDebugPrint();   // the step counter's sensor must have come back
}

#pragma once
// Screens, navigation and overlays (LVGL).
#include <Arduino.h>
#include "hal_power.h"

enum ScreenId : uint8_t {
    SCR_FACE, SCR_STACK, SCR_CONTROL, SCR_GRID,
    SCR_ACTIVITY, SCR_WEATHER, SCR_BATTERY, SCR_LEVEL, SCR_TIMER, SCR_STOPWATCH, SCR_GITHUB, SCR_SETTINGS, SCR_MOUSE, SCR_ABOUT,
    SCR_WIFI, SCR_GH_PRS, SCR_GH_PR, SCR_GH_RUNS, SCR_GH_RUN, SCR_GH_COMMITS,   // GitHub sub-screens
    SCR_WIFI_LIST, SCR_WIFI_NET,  // saved and nearby networks; one of them (SCR_WIFI is the phone setup)
    SCR_MOUSE_SET                 // the Mouse app's options
};

// Work the UI asks the main loop to do (it may block, so the UI doesn't).
enum UiRequest : uint8_t { REQ_NONE, REQ_SYNC, REQ_GH_SYNC, REQ_PORTAL_START, REQ_PORTAL_CANCEL, REQ_WIFI_SCAN, REQ_WIFI_JOIN, REQ_POWEROFF };

// Startup (B1): the ring of ticks and the name while the rest boots. animate = false shows the
// static splash (Low Power Mode, low battery). uiBootOutro() slides the ring into the face's dial;
// call uiBegin() once uiBootDone(). LVGL has to keep running (lv_timer_handler) in between.
void      uiBoot(bool animate);
void      uiBootOutro();
bool      uiBootDone();
void      uiDim(bool on);              // the screen dimmed (true) or came back: loops stop on dim (M8)
void      uiBegin();
ScreenId  uiCurrent();
void      uiTick();                    // once a second: refresh the visible screen
void      uiRefresh();                 // refresh now (after a sync, for example)
void      uiOnPwr(PwrEvent e);
void      uiOnWake(bool backToFace);
void      uiPortalDone(bool ok);
bool      uiPowerSheetOpen();
void      uiShowLowBattery();
void      uiShowChargeMe();            // the 3 % shutdown notice
void      uiRequest(UiRequest r);
UiRequest uiTakeRequest();
bool      uiSyncing();
void      uiSetSyncing(bool on);
uint8_t   uiBrightnessPercent();       // settings brightness, capped in Low Power Mode
void      uiOpenApp(ScreenId app, ScreenId backTo);   // swipe right / back returns to backTo

#pragma once
// Wi-Fi: the 6-hourly sync (NTP time + weather), and the phone setup page.
#include <Arduino.h>
#include <time.h>

struct Weather {
    bool    valid;
    int     temp, hi, lo;
    int     code;            // WMO weather code from Open-Meteo
    bool    isDay;
    int     hTemp[4], hCode[4];
    bool    hDay[4];
    char    hLabel[4][6];    // "13:00"
    time_t  fetchedAt;
};

extern Weather weather;

void     netBegin();                  // loads the saved networks (svc_wifi_store)
bool     netHasCredentials();         // at least one network is saved
// Both block for tens of seconds, so they run on the worker task in Horodyne.ino.
bool     netSync();                  // connect, NTP, weather, radio off
bool     netGithubSync();             // connect, fetch GitHub, radio off
bool     netScan();                   // look for networks, radio off
bool     netJoin();                   // the network given to netJoinPrepare(), then as netSync()
void     netApply();                  // loop task, after any job: publishes what the worker found
uint32_t netLastSyncMs();             // millis() of the last attempt, 0 if never
bool     netLastSyncOk();
uint8_t  netFailCount();              // failed syncs in a row

// Networks nearby, from the last netScan(). Prepare on the loop task before starting the job.
struct NearWifi { char ssid[33]; int8_t rssi; bool open; };
enum ScanState : uint8_t { SCAN_NONE, SCAN_BUSY, SCAN_OK, SCAN_FAILED };
enum JoinState : uint8_t { JOIN_NONE, JOIN_BUSY, JOIN_OK, JOIN_FAILED };
void            netScanPrepare();
ScanState       netScanState();
uint32_t        netScanAgeMs();
uint8_t         netNearCount();                 // strongest first
const NearWifi &netNearAt(uint8_t i);
const NearWifi *netNearFind(const char *ssid);  // nullptr = not seen
void            netJoinPrepare(const char *ssid);   // a saved network, or an open one: saved once it connects
JoinState       netJoinState();
void            netJoinClear();                 // forget the last result
const char     *netJoinSsid();                  // the network netJoinState() is about
void            netScanCancel();                // the prepared job won't run after all
void            netJoinCancel();

// Wi-Fi setup page: the watch becomes the network "HORODYNE-SETUP"; join it from a
// phone, pick your Wi-Fi and type the weather city and GitHub login. Non-blocking: call netPortalProcess() in loop.
void netPortalStart();
int  netPortalProcess();   // 0 = still open, 1 = saved and synced, -1 = timed out or failed
void netPortalStop();
bool netPortalFailed();    // started, but HORODYNE-SETUP isn't on the air (the serial log says why)

// Radio checks from the serial port: "wstat", "wscan", "txp <8..84>".
void netDebugStatus();
void netDebugScan();
void netDebugTxPower(int quarterDbm);   // also used for every later connect and setup page, until reboot

const char *weatherCondition(int code);   // "CLEAR", "CLOUDY", ...

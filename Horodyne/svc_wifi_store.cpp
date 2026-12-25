#include "svc_wifi_store.h"
#include <Preferences.h>
#include <string.h>

static SavedWifi nets[WIFI_SAVED_MAX];
static uint8_t   count = 0;

static bool save() {
    Preferences p;
    if (!p.begin("wifinets", false)) return false;
    // Always the whole array, so a forgotten password is gone from the record too.
    bool ok = p.putBytes("nets", nets, sizeof(nets)) == sizeof(nets);
    p.end();
    return ok;
}

void wifiStoreLoad() {
    memset(nets, 0, sizeof(nets));
    count = 0;
    Preferences p;
    if (!p.begin("wifinets", true)) return;   // nothing saved yet
    if (p.getBytesLength("nets") == sizeof(nets)) p.getBytes("nets", nets, sizeof(nets));
    p.end();
    for (auto &n : nets) { n.ssid[sizeof(n.ssid) - 1] = 0; n.pass[sizeof(n.pass) - 1] = 0; }
    while (count < WIFI_SAVED_MAX && nets[count].ssid[0]) count++;
}

uint8_t          wifiStoreCount()        { return count; }
const SavedWifi &wifiStoreAt(uint8_t i)  { return nets[i < WIFI_SAVED_MAX ? i : 0]; }

int wifiStoreFind(const char *ssid) {
    for (uint8_t i = 0; i < count; i++) if (!strcmp(nets[i].ssid, ssid)) return i;
    return -1;
}

static void toFront(uint8_t i) {
    SavedWifi n = nets[i];
    memmove(&nets[1], &nets[0], i * sizeof(SavedWifi));
    nets[0] = n;
}

bool wifiStoreAdd(const char *ssid, const char *pass) {
    if (!ssid[0] || strlen(ssid) >= sizeof(nets[0].ssid) || strlen(pass) >= sizeof(nets[0].pass)) return false;
    int i = wifiStoreFind(ssid);
    if (i == 0 && !strcmp(nets[0].pass, pass)) return true;   // no change: spare the flash
    if (i < 0) i = count < WIFI_SAVED_MAX ? count++ : WIFI_SAVED_MAX - 1;
    memset(&nets[i], 0, sizeof(nets[i]));
    strcpy(nets[i].ssid, ssid);
    strcpy(nets[i].pass, pass);
    toFront(i);
    return save();
}

bool wifiStoreUsed(const char *ssid) {
    int i = wifiStoreFind(ssid);
    if (i <= 0) return false;
    toFront(i);
    return save();
}

bool wifiStoreForget(const char *ssid) {
    int i = wifiStoreFind(ssid);
    if (i < 0) return false;
    memmove(&nets[i], &nets[i + 1], (WIFI_SAVED_MAX - 1 - i) * sizeof(SavedWifi));
    memset(&nets[WIFI_SAVED_MAX - 1], 0, sizeof(SavedWifi));
    count--;
    return save();
}

bool wifiStoreImported() {
    Preferences p;
    if (!p.begin("wifinets", true)) return false;
    bool done = p.getBool("imported", false);
    p.end();
    return done;
}

void wifiStoreSetImported() {
    Preferences p;
    if (!p.begin("wifinets", false)) return;
    p.putBool("imported", true);
    p.end();
}

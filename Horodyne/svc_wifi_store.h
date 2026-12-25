#pragma once
// The Wi-Fi networks the watch remembers, in flash (NVS), last used first. Passwords are stored
// unencrypted, like the GitHub token: never print them. Change the list only from the loop task
// while no network job runs; the worker reads it.
#include <Arduino.h>

static const uint8_t WIFI_SAVED_MAX = 8;   // one more pushes out the one unused longest

struct SavedWifi {
    char ssid[33];   // up to 32 bytes
    char pass[65];   // up to 64, "" for an open network
};

void             wifiStoreLoad();
uint8_t          wifiStoreCount();
const SavedWifi &wifiStoreAt(uint8_t i);
int              wifiStoreFind(const char *ssid);   // -1 = not saved
// These return false when nothing was written. Add also updates a saved network's password.
bool             wifiStoreAdd(const char *ssid, const char *pass);
bool             wifiStoreUsed(const char *ssid);   // moves it to the front
bool             wifiStoreForget(const char *ssid);

// Firmware before this list kept one network in the Wi-Fi driver; netBegin() copies it over once.
bool             wifiStoreImported();
void             wifiStoreSetImported();

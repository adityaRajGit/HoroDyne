// PC check of the saved Wi-Fi list. Build: see run_tests.sh.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include "../Horodyne/svc_wifi_store.cpp"

uint32_t fakeMillis = 0;
uint16_t fakePinMv = 0;

int main() {
    wifiStoreLoad();
    assert(wifiStoreCount() == 0 && wifiStoreFind("home") == -1);

    // Survives a restart, last used first.
    assert(wifiStoreAdd("home", "secret12"));
    assert(wifiStoreAdd("cafe", ""));
    wifiStoreLoad();
    assert(wifiStoreCount() == 2);
    assert(!strcmp(wifiStoreAt(0).ssid, "cafe") && !strcmp(wifiStoreAt(1).pass, "secret12"));
    assert(wifiStoreUsed("home"));
    wifiStoreLoad();
    assert(wifiStoreFind("home") == 0 && wifiStoreFind("cafe") == 1);

    // Joining the same network again costs no flash write.
    int w = fakeNvsWrites;
    wifiStoreUsed("home");
    assert(wifiStoreAdd("home", "secret12") && fakeNvsWrites == w);

    // A new password replaces the old one, with no second entry.
    assert(wifiStoreAdd("home", "changed99"));
    assert(wifiStoreCount() == 2 && !strcmp(wifiStoreAt(0).pass, "changed99"));

    // Forgetting removes it, and its password, from flash.
    assert(wifiStoreForget("home") && !wifiStoreForget("home"));
    wifiStoreLoad();
    assert(wifiStoreCount() == 1 && wifiStoreFind("home") == -1);
    assert(fakeNvs["wifinets/nets"].find("changed99") == std::string::npos);

    // When full, the one unused longest goes.
    char s[8];
    for (int i = 0; i < WIFI_SAVED_MAX; i++) { snprintf(s, sizeof(s), "n%d", i); assert(wifiStoreAdd(s, "password")); }
    assert(wifiStoreCount() == WIFI_SAVED_MAX && wifiStoreFind("cafe") == -1 && wifiStoreFind("n0") == WIFI_SAVED_MAX - 1);
    assert(wifiStoreForget("n0") && wifiStoreCount() == WIFI_SAVED_MAX - 1);

    // Longest allowed name and password fit; longer ones are refused.
    std::string s32(32, 's'), p64(64, 'p');
    assert(wifiStoreAdd(s32.c_str(), p64.c_str()));
    wifiStoreLoad();
    assert(s32 == wifiStoreAt(0).ssid && p64 == wifiStoreAt(0).pass);
    assert(!wifiStoreAdd((s32 + "s").c_str(), "") && !wifiStoreAdd("x", (p64 + "p").c_str()) && !wifiStoreAdd("", ""));

    assert(!wifiStoreImported());
    wifiStoreSetImported();
    assert(wifiStoreImported());
    printf("wifi store: ok\n");
}

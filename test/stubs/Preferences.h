#pragma once
// Preferences kept in RAM: enough for svc_wifi_store.cpp. fakeNvsWrites counts the writes.
#include <cstddef>
#include <cstring>
#include <map>
#include <string>
inline std::map<std::string, std::string> fakeNvs;
inline int fakeNvsWrites = 0;
struct Preferences {
    std::string ns;
    bool begin(const char *n, bool) { ns = std::string(n) + "/"; return true; }
    void end() {}
    size_t putBytes(const char *k, const void *d, size_t n) { fakeNvsWrites++; fakeNvs[ns + k].assign((const char *)d, n); return n; }
    size_t getBytesLength(const char *k) { auto i = fakeNvs.find(ns + k); return i == fakeNvs.end() ? 0 : i->second.size(); }
    size_t getBytes(const char *k, void *d, size_t n) { std::memcpy(d, fakeNvs[ns + k].data(), n); return n; }
    bool getBool(const char *k, bool def) { auto i = fakeNvs.find(ns + k); return i == fakeNvs.end() ? def : i->second == "1"; }
    void putBool(const char *k, bool v) { fakeNvs[ns + k] = v ? "1" : "0"; }
};

# Saved Wi-Fi networks

Status: approved 2026-12-25.


## Why you have to reconnect today (from reading the code, not yet reproduced on the watch)
- Only one network is kept. One mistyped password on the setup page overwrites the working one.
- At start the watch tries for 10 s, then waits about an hour. Until then the face shows only dashes, as if nothing were set up.
- Changing only the city on the setup page doesn't save unless you also enter the Wi-Fi again.

## Spec: what you will get
- The watch remembers up to 8 networks through restarts and app-only updates. The network saved now is carried over.
- At start and at every sync it joins a saved network by itself: the last one used first, then up to 2 others in range.
- If that fails and the time is unknown, it retries every minute, 5 times, then goes back to the hourly retries. The face says NO TIME YET above the dashes, or SET UP WI-FI if no network is saved.
- Control Center > Wi-Fi and Settings > Wi-Fi open a new WI-FI screen that scans when opened:
  - SAVED: each network, marked LAST USED, IN RANGE or NOT IN RANGE.
  - AVAILABLE: other networks nearby, with signal strength and OPEN or PASSWORD.
  - SCAN AGAIN and ADD WITH PHONE at the bottom.
- Tap a saved network for CONNECT and FORGET. FORGET needs a second tap.
- Tap an open network to connect and save it. Tap a locked one to open the HORODYNE-SETUP phone page for its password.
- A network is saved only after it connects, so a wrong password can't replace a good one.
- Swipe right goes back everywhere. Nothing depends on PWR.
- Wi-Fi still switches off after each sync to save battery: CONNECT joins, updates time and weather, then turns off.
- Passwords are stored unencrypted in the watch's flash, like the GitHub token. They are never shown or logged.

## Plan
1. Save this spec and plan as `docs/saved-wifi-networks.md`.
2. Add `svc_wifi_store.h/.cpp`: the saved list (add, forget, last used first, drop the oldest when full), with a PC test `test/test_wifi_store.cpp`.
3. `svc_net`: carry over the current network, choose a network by scanning, add scan and join jobs, save from the phone page only on success, and accept city-only changes.
4. `Horodyne.ino`: run scan and join on the existing background worker so the screen stays smooth, never during phone setup. Add the one-minute retries.
5. `ui_wifi.cpp` (new), `ui.cpp`, `ui_apps.cpp`: the WI-FI list and network screens, and their navigation.
6. `ui.cpp`: the new face message. Update the README.
7. Run the PC tests and a full firmware build.
8. Flash the app only (settings kept) and check: restart reconnects, wrong password, forget, two networks, out of range.

## Decided
- Passwords for new networks are typed on your phone.
- 8 saved networks is enough.
- Docs for this feature go in `docs/`, not `docs/superpowers/specs/`.

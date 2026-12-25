# Bluetooth motion mouse

Status: approved 2026-12-25.

## Spec: what you will get
- A new **Mouse** app. Opening it turns Bluetooth on, and leaving it turns Bluetooth off. The computer sees a normal mouse called `HoroDyne`, with nothing to install.
- **Move:** turn your arm left or right to go sideways, raise or lower it to go up or down. Slow is precise, fast travels further, still means still.
- **Click:** the screen is two big buttons, LEFT and RIGHT. A button stays pressed while you touch it, so double-click and dragging work. The pointer freezes briefly as you press, so a tap doesn't knock it off target.
- **Leave:** a thin top bar shows `< MOUSE` and the connection. Tap it or swipe right on it. The buttons ignore swipes, so a drag can't close the app.
- **Pair once:** tap PAIR, choose HoroDyne on the computer and type the 6-digit code the watch shows. It then reconnects whenever you open the app.
- It remembers 3 computers. A new one is refused unless you tapped PAIR. FORGET ALL needs a second tap.
- **Worn on:** LEFT WRIST, RIGHT WRIST or IN HAND. The case sits lengthwise along the arm, so "raise your arm" is a different sensor direction for each.
- It takes Battery's place in the app grid, whose 8 places were full. The Battery app opens from the clock face and the Smart Stack.

## Limits
- It works only while the app is open, because sleep switches Bluetooth off. The app closes after 5 minutes with no movement or touch, or when the countdown timer rings.
- Steps aren't counted while it's open: the gyroscope changes the sensor's sample rate. Wi-Fi syncs wait until you leave.
- It uses more battery (not measured yet), and it won't start when the battery is too low for Wi-Fi.
- No scrolling.

## Plan
1. Start a new branch from `main` and save this page as `docs/bluetooth-mouse.md`.
2. **Fit test first:** build a bare Bluetooth mouse, then measure flash, free memory, a GitHub sync, and memory after opening and closing it 20 times. The Bluetooth library may not free everything, and it reserves about 36 KB even when off. Stop if it doesn't fit.
3. `hal_imu`: add a mouse mode that reads the gyroscope about 100 times a second. Leaving it restarts step counting and raise to wake the way boot does.
4. `mouse_motion.h/.cpp` (new): turn readings into pointer movement, with drift removal, tilt correction, tremor filter, speed-up and freeze on press. PC test: `test/test_mouse_motion.cpp`.
5. `svc_mouse.h/.cpp` (new): Bluetooth on and off, pairing, reconnecting and sending. Send only to a paired, encrypted computer, and release held buttons on leaving or a lost link.
6. `ui_mouse.cpp` (new), `ui.h`, `ui.cpp`, `ui_internal.h`, `ui_icons.cpp`: the buttons, pairing screen, icon, its place in the grid and navigation.
7. `Horodyne.ino`, `config.h`, `svc_settings`: keep the watch awake, dim after 30 s, close after 5 minutes, hold Wi-Fi jobs, and save the "worn on" choice.
8. Run every PC test and a full build, then update the README.
9. Flash the app only (settings kept). Check pairing, directions, drift, small targets, double-click, drag, reconnecting and a lost link. Then check that steps, raise to wake, sleep and Wi-Fi still work.
10. Tune the speed and smoothness on the wrist: the `MOUSE_*` values in `config.h`.

## Decided
- The pointer follows the watch's motion, not a touchpad. The screen has only left and right click.
- LEFT WRIST is the default. Mouse replaces Battery in the app grid. The first version had a third row that scrolled.

## Changed while building
- Bluetooth uses the ESP32 core's NimBLE layer directly, not its BLE library. The library never frees its services when Bluetooth is switched off, so memory would shrink each time the app is opened. It also deletes a saved computer as soon as someone claiming to be it asks to pair.
- The app also closes after 30 minutes without a touch, even if the pointer moves. A worn watch always moves a little, so the 5-minute rule alone might never apply.
- With several saved computers in range, whichever connects first gets the watch. While pairing a new one, turn Bluetooth off on the others.

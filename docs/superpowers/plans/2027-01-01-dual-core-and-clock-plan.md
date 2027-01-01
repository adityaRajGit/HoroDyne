# Two-core drawing and clock control — implementation plan

Spec: [dual-core and clock design](../specs/2027-01-01-dual-core-and-clock-design.md)

**Progress (2027-01-01, build 62):** Phase 0 is done except the current readings and the checks that need a hand on the screen. Phase 1's sending fix is in; two-core drawing and `-O2` missed their gates and are out.

Six phases. Each ends the same way:

1. `sh build.sh`, flash, and run the phase's check on the watch.
2. Write the measured numbers into spec §2, §5.1, §6 or §8.
3. Repeat the check in Low Power Mode.
4. Commit the phase on its own.

**A phase that misses its gate is taken out, not tuned for ever.** Phases 0 and 1 must come first. Phase 2 works without Phase 1.

## Phase 0: fix the hang, then measure

No visible change.

- [x] `hal_display.cpp/.h`: add `displayReleaseBus()`, the `while (tft.getStartCount()) tft.endWrite();` line from `displaySleep()`, and use it in both places.
- [x] `hal_power.cpp/.h`: add `powerClock(mhz)`. It returns early if the clock is already right, calls `displayReleaseBus()`, then `setCpuFrequencyMhz()`.
- [x] `Horodyne.ino`: the `fps` command changes the clock through `powerClock()`, both ways, and also prints the time spent sending.
- [x] `Horodyne.ino`: a serial `cpu` command that prints:
  - load per core and per task since the last `cpu`, from `uxTaskGetSystemState()`
  - free, largest and lowest internal RAM, and free PSRAM
  - the clock speed, and the microseconds the last clock change took
- [x] `Horodyne.ino`: a serial `clk <n>` command that makes n clock changes, 80 → 160 → 240 and round again, with a redraw after each. For testing only.
- [x] README: add `cpu`, `fps <MHz>` and `clk` to the serial command table.
- [x] **Baseline without touching the watch** (numbers in spec §2, §3 and §8): `fps` at all three clocks, `cpu` on the still face and during a sync, and the lowest free RAM after a sync, a GitHub attempt and `mcycle 20`.
- [ ] **Baseline by hand:** `cpu` over 10 s of continuous swiping, of Stopwatch and of Level.
- [x] **GitHub certificates:** add ISRG Root X1 and X2 to `gh_ca.h` (spec §9). *A fetch works on build 58.*
- [x] Repeat the RAM reading after a successful fetch, on the one-core build. *60 KB at the lowest.*
- [ ] **With a USB meter, battery unplugged:** current for the still face at 80 and 160 MHz, and while swiping. Use a phone charger for the sleep reading, because the watch doesn't really sleep on a computer's USB.

**Gate:** `clk 1000` finishes with no hang, no screen noise and no reboot. *Passed on build 55: 1,000 changes in 69 s, 0 failed, no reboot. Screen noise still has to be checked by eye.*

## Phase 1: send while drawing, then draw with both cores

- [x] `hal_display.cpp`: draw in `LV_COLOR_FORMAT_RGB565_SWAPPED` and push as `swap565_t`, so the band goes out by DMA (spec §5.1). Refuse to start with a single draw buffer. *Sending 0.5 ms, 45.8 ms at 160 MHz.*
- [ ] Check colours on every screen.
- [x] *Tried and taken out.* `horodyne_lvconf/src/lv_conf.h`: `LV_USE_OS LV_OS_FREERTOS` and `LV_DRAW_SW_DRAW_UNIT_CNT 2`. Rebuild `horodyne_lvconf.zip` to match. This recompiles all of LVGL, so the first build is slow.
- [x] Measure two-core drawing with `fps` (spec §5.1).
- [x] **Separately, try `-O2`** instead of `-Os` (`--build-property compiler.optimization_flags=-O2` in `build.sh`). Keep it if a full-screen redraw gets at least 10 % faster and the firmware stays under 2.5 MB. *4 % faster, so not kept.*
- [ ] Visit every screen and swipe fast for 10 minutes, including during a sync and a GitHub fetch.

**Gate:**
- full-screen redraw at 160 MHz ≤ 40 ms
  *Missed: 45.8 ms, and 36.0 ms at 240 MHz.*
- two cores at least 1.25× faster than one core with the sending fix, or take the two-core part out. *1.07× at best, so it is out.*
- at least 40 KB of internal RAM free at the lowest point. *Met: 60 KB.*
- `mcycle 20` shows no memory loss. *Met.*

## Phase 2: clock control

This is the phase that saves battery.

- [ ] `config.h`: `CPU_IDLE_MHZ 80`, `CPU_RADIO_MHZ 160`, `CPU_BOOST_MHZ 240`, `CPU_BOOST_HOLD_MS 300`.
- [ ] `Horodyne.ino`: `clockPolicy()` at the top of `loop()` picks the clock from spec §5.2. It reads `netBusy`, `mouseOn()`, the Wi-Fi setup screen, the last touch, `lv_anim_count_running()`, `motionOn()` and Low Power Mode.
- [ ] `ui.cpp`: `uiGo()` sets the "wants boost" flag, so the first frames of a screen change are already fast.
- [ ] `netStart()`: 160 MHz before waking the worker.
- [ ] `sleepUntilWake()`: 80 MHz for the 3-second step reads; boost before the wake redraw.
- [ ] `setup()`: stay at 160 MHz until `uiBegin()`.
- [ ] Compare the boost at 160 and 240 by eye and by meter. Keep 160 if the difference doesn't show.

**Gate:**
- the still face draws less current than the Phase 0 baseline
- a wake onto the face isn't slower than today
- no backlight flicker when the clock changes
- a sync, a GitHub fetch, phone setup and the Mouse app all still work
- raise to wake and step counting are unchanged over a day of wear

## Phase 3: keep the UI core free

- [ ] `loop()`: while an animation runs, hold back the once-a-second block (steps, battery, `stepsSave`) for 1 s at most.
- [ ] `settingsSave()` from a toggle: save after the switch animation, not during it.
- [ ] Find and shorten the 100 ms stall when a sync starts or ends (`lag: loop 102 ms`), probably the rebuild in `uiRefresh()`.
- [ ] `REQ_PORTAL_START`: queue it behind a running job instead of waiting in a `while` loop.
- [ ] `loop()`: replace `delay(5)` with the time `lv_timer_handler()` returns, from 1 to 20 ms. Keep 5 ms in the Mouse app, which sends a report every 15 ms.

**Gate:** no `lag:` line while swiping during a sync or a GitHub fetch. Double-click on PWR still works.

## Phase 4: spend the speed

Only what the measurements allow, and always inside the animation spec's budget (M1–M9).

- [ ] Slides and fades: keep 240 ms and let them draw about twice the frames. Settle the open T2 question (shorten fades to 160 ms or not) with the new numbers.
- [ ] Level: from 25 to 40 updates a second, if one update stays under 15 ms.
- [ ] App opening: try a rise-from-below transition (`LV_SCR_LOAD_ANIM_OVER_TOP`) beside today's fade. It should cost about as much as a slide.
- [ ] On the charger only: spinners from 8 to 12 frames a second.
- [ ] Update the animations spec: §5's measured column, and the 30 ms per frame assumed in §2.

**Gate:** every animation stays within M5, measured with `ui`.

## Phase 5 (optional): faster pixel code

Only if Phase 1 misses its target or 240 MHz turns out to cost too much.

- [ ] Try Espressif's ESP32-S3 vector routines for fills and copies (from `esp_lvgl_port`) through LVGL's custom assembly hook. Check first that they support LVGL 9.6 and RGB565.

**Gate:** at least 15 % faster full-screen redraw, with no visual difference on any screen.

## Files touched

| File | Phases |
|---|---|
| `Horodyne/hal_display.cpp/.h` | 0, 1 |
| `Horodyne/hal_power.cpp/.h` | 0 |
| `Horodyne/Horodyne.ino` | 0, 2, 3 |
| `horodyne_lvconf/src/lv_conf.h`, `horodyne_lvconf.zip` | 1 |
| `build.sh` | 1 (`-O2` only) |
| `Horodyne/config.h` | 2, 4 |
| `Horodyne/ui.cpp`, `ui_apps.cpp` | 2, 3, 4 |
| `Horodyne/gh_ca.h` | 0 |
| README, animations spec, `horodyne-lvgl` skill | 0, 1, 4 |

## Going back

Each phase is its own commit. To undo Phase 1, set `LV_USE_OS` back to `LV_OS_NONE`. To undo Phase 2, set all three `CPU_*_MHZ` values to 160.

# Two-core drawing and clock control — design spec

Date: 2027-01-01 · Status: Phase 0 built and measured, apart from currents and hands-on checks. Phase 1: the sending fix is built; two-core drawing and `-O2` were measured and dropped (§5.1) · Plan: [dual-core and clock plan](../plans/2027-01-01-dual-core-and-clock-plan.md) · Related: [animations](2026-11-12-animations-design.md), [raise to wake](2026-11-11-raise-to-wake-design.md), [step counting](2026-11-11-step-counting-design.md)

## 1. Goal

Use both ESP32-S3 cores so screen changes look smooth and background work never makes the UI stutter, without the battery paying for it.

Success means, **measured on the watch**:

- A full-screen redraw takes 40 ms or less at 160 MHz (59 ms today).
- Average current with a still screen is lower than today.
- Wi-Fi sync, GitHub fetch and the Mouse app still work, with at least 40 KB of internal memory free at the worst moment.

## 2. What the chip has left

Measured on the watch on 2027-01-01 with the `cpu` command (build 55, 160 MHz, USB power).

| Resource | Total | Used today | Left |
|---|---|---|---|
| **Core 0** | 1 core | 0.0 % with the face showing, about 9 % during a sync | **nearly all of it** |
| **Core 1** (UI, sensors, everything else) | 1 core | 2.9 % with the face showing. **Full while a full-screen animation runs**, and still only about 17 fps | 97 % on a still screen, **none during full-screen motion** |
| **Clock speed** | 240 MHz | fixed at 160 MHz | 50 % more speed when needed; 80 MHz when not |
| **Internal RAM** | 512 KB | | **153 KB free** with the radio off, 81 KB with Bluetooth on. Largest single block 36 KB. Lowest 69 KB, after a sync, a GitHub attempt and 20 Bluetooth cycles |
| **PSRAM** | 8 MB | under 5 KB | **all of it** (slower than internal RAM) |
| **Firmware space** | 3 MB slot | 1.87 MB (59 %) | **1.27 MB** |
| **Other flash** | 16 MB | | a second 3 MB app slot and a 9.9 MB data partition, both unused by the code |

So the spare capacity is one whole core and a third of the clock range. **The scarce resource is internal RAM.**

That GitHub attempt failed at the certificate check (§9). With a fetch that works, the lowest is 60 KB (build 62).

## 3. Why animation is slow today

| Fact | Evidence |
|---|---|
| A full-screen redraw takes 59.4 ms (16 fps). The 112 × 112 steps dial takes 20.1 ms (49 fps). | `fps`, 160 MHz |
| **13.9 ms of that is sending, and the CPU waits through it.** LVGL's pixels have their two bytes in the opposite order to the screen's, so LovyanGFX converts them in small chunks and waits for each to go out. The comment in `flushCb`, that LVGL draws the next band meanwhile, isn't true today. | `fps`; `Bus_SPI::writePixels` |
| The other 45.5 ms is drawing. About 16 ms of it doesn't get faster with the clock, probably waiting for flash. | fit over 80, 160 and 240 MHz |
| LVGL is built single-threaded (`LV_USE_OS LV_OS_NONE`), so all drawing happens on core 1. | `lv_conf.h` |
| LVGL 9.6 can draw with several threads. It cuts each band of the screen into one tile per thread. | `lv_draw_sw.c`, `lv_refr.c`, LVGL's `tiling.mdx` |
| LVGL is compiled for size (`-Os`), not speed. | `build/build.options.json` |

## 4. Fixed: changing the clock hung the watch

`fps 80` froze the main loop on 2027-01-01 until the 90 s watchdog rebooted the watch. The crash dump shows where:

```
serialCommand → setCpuFrequencyMhz → triggerApbChangeCallback → _on_apb_change (esp32-hal-spi.c) → waits for the SPI mutex, forever
```

The display driver keeps the SPI bus open between frames (`flushCb` calls `startWrite()` and only `displaySleep()` ends it), and an open bus holds that mutex. The same task then waits for it again. `setup()` gets away with its clock change because the display isn't running yet.

It was a lock problem, not a hardware limit. **`powerClock()` now releases the bus first.** With that, 1,000 changes in a row between 80, 160 and 240 MHz, each right behind a frame, ran with no failure. A change takes at most 0.16 ms. The same lock probably explains why `fps 240` printed nothing in November.

## 5. Design

### 5.1 Send while drawing, then draw with both cores

**First, stop waiting for the screen.** LVGL draws directly in the panel's byte order (`LV_COLOR_FORMAT_RGB565_SWAPPED`), and the band goes to LovyanGFX as `swap565_t`, which goes out by DMA without conversion. The CPU can then draw the next band while the last one is sent. This needs no extra RAM and only touches `hal_display.cpp`. Swapping each band with `lv_draw_rgb565_swap()` also worked, but cost 7.8 ms a frame. Both draw buffers must exist: with a single buffer it would draw over pixels still being sent.

**Then draw with two cores (tried and dropped, see the results below).** LVGL gets two drawing threads. The loop task still owns every LVGL call and sleeps while the threads draw.

| `lv_conf.h` | Today | New |
|---|---|---|
| `LV_USE_OS` | `LV_OS_NONE` | `LV_OS_FREERTOS` |
| `LV_DRAW_SW_DRAW_UNIT_CNT` | 1 | 2 |
| `LV_DRAW_THREAD_STACK_SIZE` | unused | 8192, trimmed once measured |

- **Cost:** about 17 KB of internal RAM (two 8 KB stacks plus bookkeeping).
- **Small areas gain little.** LVGL only splits an area larger than half a draw buffer (5,600 px). Spinners and the minute digits stay about as they are; slides, fades, app opens and the steps dial gain.
- **Wi-Fi and Bluetooth keep priority.** Their tasks run above the drawing threads, which run above the sync worker.
- **The rule "only the loop task touches LVGL" doesn't change.**

**Measured in Phase 1** (builds 55 to 60; every row after the first includes the sending fix):

| Full-screen redraw | 80 MHz | 160 MHz | 240 MHz | |
|---|---|---|---|---|
| Before | 94.7 ms | 59.4 ms | 48.8 ms | |
| **Sending while drawing** | **75.8 ms** | **45.8 ms** | **36.0 ms** | **kept** |
| Same, compiled with `-O2` | 71.5 ms | 44.0 ms | 35.0 ms | dropped: 4 % faster at 160 MHz for 167 KB more firmware |
| Two cores, LVGL's defaults (2 tiles, threads above the loop task) | not measured | 83–86 ms | 67.9 ms | slower |
| Two cores, 2 tiles, threads level with the loop task | not measured | 62.9 ms | not measured | slower |
| Two cores, 3 tiles, same priority | not measured | 106.0 ms | not measured | slower |
| Two cores, 1 tile, same priority (best found) | not measured | 42.8 ms | not measured | dropped: 1.07× faster, the gate was 1.25× |

Cutting a band into tiles makes LVGL go through the screen's objects once per tile, on one core. That is probably most of a frame, so the second core has little left to do.

### 5.2 Fast only when something moves

| State | Clock |
|---|---|
| Still screen, dimmed, or a brief wake to read steps | **80 MHz** |
| Wi-Fi job, phone setup, or the Mouse app | **160 MHz**, held until it ends |
| Finger down, a screen change, or a running animation, plus 300 ms after | **240 MHz** on the charger or above 20 % battery |
| Low Power Mode | **80 MHz**, always, except during a Wi-Fi job |

Rules:

| # | Rule |
|---|---|
| C1 | One function, `powerClock(mhz)`, makes every clock change after start-up. It releases the display bus first (§4) and does nothing if the clock is already right. |
| C2 | It runs only on the loop task, at the top of `loop()` or the sleep loop, never inside an LVGL callback. Callbacks only set a "wants boost" flag. |
| C3 | Never below 80 MHz. Under that the peripheral clock drops too, which changes SPI, I2C and backlight timing. |
| C4 | No change while a radio job runs. `netStart()` raises the clock before waking the worker, and `netFinish()` allows it to drop. |
| C5 | Stepped loops (spinners, breathing) don't boost. They draw at most 8 small frames a second. |
| C6 | No new animation extends screen-on time. The animation spec's rules M1–M9 all still hold. |

### 5.3 Keep the UI core free during motion

- **Wait for animations to end** before the once-a-second work: reading steps and battery, and saving to flash. Saving matters most, because a flash write pauses both cores. The step buffer holds about 4 s, so wait at most 1 s.
- **Leave Bluetooth where it is.** Starting it takes 42 ms and stopping it about 40 ms, so moving it to core 0 isn't worth the extra locking.
- **Find the 100 ms stall when a sync starts or ends** (`lag: loop 102 ms`). It is probably the full screen rebuild in `uiRefresh()`.
- **Don't freeze for phone setup.** `REQ_PORTAL_START` waits in a loop for the current sync to end. Queue it instead, like a scan.
- **Sleep longer between passes.** `loop()` wakes 200 times a second with `delay(5)`. On a still screen, wait as long as LVGL says it can, up to 20 ms.

### 5.4 Not doing

- **Moving the whole UI to another core.** Drawing would still use one core, so animation wouldn't get faster.
- **Full-screen buffers in PSRAM.** PSRAM is slower to draw into, and the screen link isn't the limit.
- **Putting all of LVGL's fast code in internal RAM** (`LV_ATTRIBUTE_FAST_MEM`). It marks some 330 places, and internal RAM is what we're short of.
- **Automatic clock scaling or automatic light sleep** (`esp_pm`). The prebuilt Arduino core has it switched off (`CONFIG_PM_ENABLE` not set).
- **Two cores at 240 MHz all the time.** That is the version that drains the battery (§6).

## 6. Battery

Chip currents from the ESP32-S3 datasheet v2.2, table 5-9 (typical, peripheral clocks off). Espressif notes that chips with built-in PSRAM, like this one, may draw more. Use these to compare options, not to predict battery life.

| Clock | Both cores idle | One core busy | Both cores busy |
|---|---|---|---|
| 80 MHz | 22.0 mA | 28.4 mA | 33.1 mA |
| 160 MHz | 27.6 mA | 39.9 mA | 49.6 mA |
| 240 MHz | 32.9 mA | 51.2 mA | 66.2 mA |

Chip energy per day with the screen on, using the animations spec's typical day (150 wakes × 12 s = 1,800 s, of which about 83 s is animating):

| Option | Still screen | Animating | mAh a day | Change |
|---|---|---|---|---|
| Today | 160, idle | 160, one core | 14.1 | |
| Two cores only | 160, idle | 160, two cores | 14.3 | +0.2 |
| Two cores, faster, no clock drop | 160, idle | 240, two cores | 14.7 | +0.6 |
| **This design** | **80, idle** | **240, two cores** | **12.0** | **−2.1** |
| This design, boost capped at 160 | 80, idle | 160, two cores | 11.6 | −2.4 |
| **Without two-core drawing (after Phase 1)** | **80, idle** | **240, one core** | **11.7** | **−2.4** |

What follows:

1. **Smoother animation costs under 1 mAh a day**, because the screen animates for so little of it.
2. **Dropping to 80 MHz pays that back several times over.** Two-core drawing alone doesn't save anything.
3. **The gain is modest:** about 2 mAh a day, or 0.5–0.75 % of a 280–400 mAh cell. The backlight (assumed 20 mA, about 10 mAh a day) and standby matter more.
4. **Standby has a similar-sized cost worth testing.** The watch wakes every 3 s to read steps. At the 20 ms per wake noted in the code, that's about 4.4 mAh a day at 160 MHz and 3.5 at 80 MHz.

Battery life has never been measured (README, Known issues), so Phase 0 measures current before anything changes.

## 7. Risks

| Risk | Guard |
|---|---|
| Not enough internal RAM for a GitHub fetch or Bluetooth | Gate: at least 40 KB free at the lowest point after a sync, a GitHub fetch and `mcycle 20`. Otherwise trim the stacks, or don't ship it |
| A clock change hangs the watch again | C1 and C2. `clk 1000` passed on build 55 and again on build 60, with the sending fix |
| The two-core gain is small, because both cores share one flash cache | Gate: two-core drawing must be at least 1.25× faster than one core with the sending fix, or it is dropped. The sending fix and clock control still go ahead |
| Higher current peaks reset a weak battery | No 240 MHz at or below 20 % battery; no boost during radio jobs |
| Drawing bugs that only show with two threads | Visit every screen, plus 10 minutes of fast swiping, with the watchdog on |
| The watch sleeps in the middle of a frame | Sleep starts only from the loop task, after drawing has returned, as today |

## 8. Acceptance

| Check | Before | Target | After Phase 1 |
|---|---|---|---|
| Full-screen redraw, 160 MHz (`fps 160`) | 59.4 ms | ≤ 40 ms | 45.8 ms, **missed** |
| Full-screen redraw, 240 MHz (`fps 240`) | 48.8 ms | ≤ 30 ms | 36.0 ms, **missed** |
| Steps dial, 160 MHz | 20.1 ms | ≤ 15 ms | 17.2 ms, **missed** (13.1 ms at 240 MHz) |
| Lowest free internal RAM, after a sync, a GitHub fetch and `mcycle 20` | 69 KB (GitHub attempt failed) | ≥ 40 KB | 60 KB, met |
| Current, face still, screen on | not measured | lower than today | |
| `lag:` lines while swiping during a sync | not measured | none | |
| Steps, raise to wake, alarm, Mouse app | work | unchanged | |

## 9. Open questions

- The real currents: screen on and still, animating, and asleep.
- Whether 240 MHz looks better than 160 MHz with two cores. If not, cap the boost at 160 and keep the battery.
- Whether a clock change is visible on the backlight. It takes 0.16 ms at most.
- **GitHub fetches failed before this work; fixed.** `api.github.com`'s current certificate comes from Let's Encrypt, which `gh_ca.h` didn't trust. With ISRG Root X1 and X2 added, a fetch works.
- **The USB serial link sometimes goes silent while the watch keeps running.** Seen three times, cause unknown. The third time the watch kept working on screen and never restarted (1,809 s of uptime), and unplugging the cable and plugging it back in brought the log back.
- The check for a computer on USB does miss now and then (seen once, 8 ms, while joining Wi-Fi). With the screen off, one miss used to put the watch into real light sleep. It now has to miss for 5 s.
- Later: whether the chip's low-power coprocessor could read the step sensor, so the main cores sleep through it. It would need its own toolchain and a software I2C driver.

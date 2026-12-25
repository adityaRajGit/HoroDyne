# Watch animations — design spec

Date: 2026-11-12 · Status: built (Phases 0–3 in code), not yet measured on the watch · Plan: [animations plan](../plans/2026-11-12-animations-plan.md) · Related: [main UI spec](2026-10-10-horodyne-watch-ui-design.md) §6, [step counting](2026-11-11-step-counting-design.md), [raise to wake](2026-11-11-raise-to-wake-design.md)

## 1. Goal

Add motion that makes the watch feel alive and quick to respond: rings that fill, numbers that count, touch feedback, and live states that breathe. It should cost next to nothing in battery.

Success means:

- Every animation in §5 stays within its frame budget, **measured on the watch** (§8).
- The screen stays on exactly as long as it does today.
- Low Power Mode, and a low battery when not charging, show no animation at all.

## 2. Where the battery goes

Battery life hasn't been measured yet (README, Known issues), so the currents below are **assumptions until Phase 0 measures them**. The conclusions hold across a wide range of values, because the gaps between them are factors of 10 or more.

| While the screen is on | Assumed |
|---|---|
| Backlight at 75 % | about 20 mA |
| ESP32-S3 at 160 MHz, idle between loop passes | about 25 mA |
| Extra while drawing a frame (CPU busy, SPI sending) | about +25 mA, only while drawing |

**The unit is the FSE (full-screen equivalent)**: one frame that redraws all 280 × 240 = 67,200 pixels, which is 134 KB over SPI. An animation's cost is

> FSE = frames × area redrawn ÷ 67,200

LVGL redraws at most every 20 ms (`LV_DEF_REFR_PERIOD`), so a one-shot animation of *t* ms is at most *t* ÷ 20 frames. A stepped loop draws exactly its own frame rate. A full-screen frame takes about 30 ms to render and send, so **1 FSE ≈ 30 ms × 25 mA ≈ 0.75 mA·s**.

A typical day, assuming 150 wakes of about 12 s (10 s timeout + 2 s dim), 60 of them after 2 minutes or more asleep, 40 app opens, 100 screen changes and 80 taps:

| | Per day | Share of a 400 mAh cell |
|---|---|---|
| Screen on (150 × 12 s × about 45 mA) | about 22.5 mAh | 5.6 % |
| One extra second of screen per wake | about 1.9 mAh | 0.47 % |
| Today's screen transitions (100 × about 18 FSE) | about 0.38 mAh | 0.09 % |
| **Every new animation in §5 (about 450 FSE)** | **about 0.09 mAh** | **0.02 %** |

What follows from that:

1. **Drawing the animations costs almost nothing:** about 0.4 % of what the screen already uses.
2. **What would be expensive is everything around them:** keeping the screen on longer (one extra second per wake costs about 20 times all the animations together), loops that run for the whole time the screen is on, and full-screen motion.
3. **Frames have a fixed cost.** Each frame runs LVGL's refresh cycle and an SPI transaction whatever its size, so continuous loops are stepped at 8 frames a second or fewer instead of LVGL's 50.
4. **On the charger, battery cost is zero**, because USB powers the watch. Charging animations can be richer.

## 3. Rules (the motion budget)

| # | Rule |
|---|---|
| M1 | **Never extend screen-on time.** Animations don't touch `lastInputMs`, nothing waits for one, and the screen times out exactly as it does today. |
| M2 | **One-shot animations last 400 ms at most** (touch feedback 120 ms), ease out, and end on the real value. |
| M3 | **Entry animations play only on real navigation or a wake after ≥ `BACK_TO_FACE_MS` asleep.** They don't play on `uiRefresh()` rebuilds (after a sync or a GitHub fetch) or on short wakes. |
| M4 | **Loops only for something that is really ongoing:** a sync or fetch, a CI run in progress, charging, the alarm ringing. They are stepped at ≤ 8 frames a second by an `lv_timer` and cover ≤ 2,000 px. They stop when the state ends, when the screen dims, or after 10 s on battery. |
| M5 | **Budgets:** a wake ≤ 5 FSE, opening an app ≤ 10 FSE on top of its screen transition, a tap ≤ 1 FSE, a loop ≤ 0.5 FSE a second, a boot ≤ 15 FSE (it happens a few times a week). Measured, not estimated (§8). |
| M6 | **Off in Low Power Mode, and on battery at or below `BAT_WARN_PCT` (20 %):** jump straight to the end value. On the charger, everything is on. |
| M7 | **Small solid shapes only.** Animate position, size, arc value, tick count, or the opacity of small objects. No animated shadows, blur, gradients, or full-screen opacity or scaling. |
| M8 | **Everything stops when the screen dims** (`ST_DIM`), before light sleep. |
| M9 | **Touch first** (main spec §5): no animation needs or mentions a button. Taps act at once, and their animation plays alongside. |

## 4. Motion language

| Token | Value | Use |
|---|---|---|
| `MOTION_FAST_MS` | 120 | touch feedback, switches |
| `MOTION_BASE_MS` | 240 | screen transitions (existing), the minute roll |
| `MOTION_SLOW_MS` | 400 | rings, bars, counts |
| Easing | `lv_anim_path_ease_out` | everything, except the merge tick (`lv_anim_path_overshoot`) |
| `MOTION_LOOP_FPS` | 8 (4 for charging) | stepped loops |
| `MOTION_LOOP_MAX_MS` | 10000 | how long a loop may run on battery |

## 5. Catalogue

Costs use §2's formula. "/s" means FSE per second while the loop runs. The "measured" column is filled in during Phase 0–3.

| ID | Where | What moves | Trigger | Area (px) | Frames | FSE | Measured |
|---|---|---|---|---|---|---|---|
| **B1** | Startup | Ticks appear round a ring, "HoroDyne" rises in letter by letter, the ring slides to its place on the face, and the face's dial fills (timeline below) | Power on, flashing, a restart | see timeline | about 95 over 1.9 s | about 14, including the face's first draw | |
| **F1** | Face | Step ticks fill from 0 to today's share; the step count counts up | Wake after ≥ 2 min, or arriving at the face from another screen | 112 × 112 = 12,544 | 20 (400 ms) | 3.7 | |
| **F2** | Face | Minute digits roll: the old one slides up and out, the new one in | The minute changes while the screen is on | 96 × 72 = 6,912 | 10 (200 ms) | 1.0 | |
| **F3** | Face | Refresh glyph spins | While a sync or GitHub fetch runs | 18 × 18 = 324 | 8 /s | 0.04 /s | |
| **F4** | Face | Battery pill breathes | Charging, screen on | 80 × 24 = 1,920 | 4 /s | 0.11 /s (on USB) | |
| **F5** | Face | CI glyph breathes | Head CI run in progress | 16 × 16 = 256 | 6 /s | 0.02 /s | |
| **S1** | Smart Stack | Card ring sweeps to its value | Card shown | 96 × 96 = 9,216 | 20 | 2.7 | |
| **A1** | Activity | Ring sweeps, steps count up, the 2-hour bars rise one after another | App opened | 150 × 150 + 72 × 60 | 20 + 15 | 7.7 | |
| **A2** | Battery | Fill grows to the level; shimmers while charging | App opened / charging | 236 × 20 = 4,720 | 20 / 4 /s | 1.4 / 0.28 /s (on USB) | |
| **A3** | Timer | Progress bar flashes | Alarm ringing (≤ 30 s) | 236 × 8 = 1,888 | 4 /s | 0.11 /s | |
| **A4** | GitHub run | Job bars fill left to right; the running job's bar shimmers | Run opened / a job running | 232 × 6 = 1,392 | 20 / 6 /s | 0.4 / 0.03 /s | |
| **A5** | GitHub PR | Merged tick pops | Opening a merged PR | 40 × 40 = 1,600 | 15 (300 ms) | 0.4 | |
| **U1** | Everywhere | Pressed buttons and pills dim to 70 % and shrink 4 % | Every tap | ≤ 62 × 62 = 3,844 | 12 (2 × 120 ms) | 0.7 | |
| **U2** | Settings, Control Center | Switch knob slides | Toggling | 44 × 24 = 1,056 | 6 | 0.1 | |
| **U3** | Notices | Fade in | Low battery, charge me | 280 × 240 | 8 (150 ms) | 8.0 (rare, optional) | not built: full-screen opacity (M7) |
| **U4** | Control Center | Sync button spins | While syncing | 24 × 24 = 576 | 8 /s | 0.07 /s | |
| T1 | Navigation (existing) | Slide | Swipes | full screen | about 12 (240 ms) | about 12 | |
| T2 | Navigation (existing) | Fade (two screens blended per frame) | Taps that open a screen | full screen | about 12 | about 24 (estimate) | |

### Startup (B1)

The idea is that the hours turn, then settle into the face. The splash's ring of ticks is the same size as the face's step dial, so it can slide into place and become it.

| Time | What happens | Area | FSE |
|---|---|---|---|
| 0–600 ms | 40 orange ticks appear clockwise, one every 15 ms, round a 112 px ring centred at the top (84, 36) | each tick is its own object of about 10 × 10 px, so a reveal repaints only that tick | 0.1 |
| 200–680 ms | "HoroDyne" (`font_title`, below the ring) rises 10 px and fades in, one letter every 40 ms, 200 ms each | 8 × about 28 × 70 | 2.3 |
| 600–800 ms | The version and "SENJU" fade in | about 2,000 | 0.3 |
| until ≥ 1,200 ms | Hold while start-up finishes (the IMU, the clock chip's 1.1 s tick check, restoring steps) | nothing | 0 |
| 1,200–1,500 ms | The ring slides to the dial's place on the face (16, 60) and its ticks fade to grey, while the words fade out | about 13,300 + 15,500 a frame | 6.4 |
| 1,500 ms | The face appears around the ring with no transition. Its dial is already where the ring stopped. | full screen, once (today's boot draws it too) | 1.0 |
| 1,500–1,900 ms | F1: the dial fills orange to today's steps | 12,544 | 3.7 |

- **Start-up isn't slower.** The face is there and usable at 1.5 s, as it is today. Only the dial fill finishes later, and taps work during it (M9).
- **Low Power Mode, or 20 % or less on battery (not charging):** today's static splash, then the face with no fill.
- **Boots are rare** (power on, flashing, a restart after a crash), so 14 FSE, about 10 mA·s, costs nothing measurable.

All of these meet M5: a boot (B1) is about 14, a wake (F1) is 3.7, the most expensive app open (A1) is 7.7, a tap (U1) is 0.7, and every loop is under 0.3 a second.

**Transitions:** today's fades probably cost twice a slide. If Phase 0 confirms that, shorten fades from 240 to 160 ms. That saves about 8 FSE per faded screen change. If about half of the 100 daily screen changes are fades, that's about 400 FSE a day, roughly what all the new animations spend.

## 6. Not doing, and why

- **Seconds on the face** (ticking digits or a sweep hand): the face is the screen seen most, and seconds mean a redraw every second, or 50 a second, for the whole time it is on.
- **Full-screen effects:** apps zooming out of the grid (main spec §6 is dropped on this point, since scaling a whole screen in software is the most expensive frame there is), blur, parallax, animated backgrounds.
- **GIF and Lottie:** decoding on every frame, RAM, firmware size (skill `animation.md`).
- **Looping weather art:** possible later, in the Weather app only, ≤ 64 × 64, ≤ 8 frames a second, stopping after 3 s.
- **A boot video or animated logo** (GIF or frame sequence), or an intro that delays the face past today's 1.5 s.
- **Anything during dim or sleep, and anything that delays input.**

## 7. Implementation

- **`ui_motion.h` / `ui_motion.cpp`** (new, UI layer):
  - `bool motionOn()`: M6, and not dimmed.
  - `bool uiEntering()`: true while a builder runs for real navigation or a long wake (M3). `uiGo` sets it when the screen changes, `uiOnWake` sets it for a long wake, and `uiRefresh` leaves it false.
  - `void motionValue(obj, exec, from, to, ms, path)`: a one-shot animation bound to `obj`. When `!motionOn()` it calls `exec(obj, to)` at once.
  - On top of that: `motionArc` (`uiRing` from 0 to 1000), `motionCount` (through `uiSetText` and `fmtThousands`), `motionTicks` (the face dial's `lv_scale`), `motionBars`.
  - `motionLoop(obj, kind, fps)`: a stepped `lv_timer`, kept in a small registry. `motionLoopStop(obj)` ends one, and `motionStopAll()` ends them all on dim. On battery a loop ends itself after `MOTION_LOOP_MAX_MS`.
  - **Touch feedback (U1):** one shared style with a 120 ms transition on `LV_STATE_PRESSED`, added inside `uiButton`, so every button gets it.
- **Startup (B1):**
  - `uiBoot(bool animate)` replaces `uiSplash()`. It builds the ring as 40 hidden `lv_line` ticks inside a 112 × 112 container, so revealing one repaints only that tick and not a whole `lv_scale`. It also builds "HoroDyne" as 8 labels placed by `lv_font_get_glyph_width` (font_title has exactly those letters), and the version and SENJU, then starts the intro.
  - `uiBootOutro()` starts the slide and fade. `uiBootDone()` says when they have finished.
  - **Start-up must keep LVGL drawing.** `setup()` gets a `bootWait(ms)` that calls `lv_timer_handler()`, `delay(5)` and `esp_task_wdt_reset()` in a loop. `clockBegin(bootWait)` takes that as an optional wait function in place of the `delay(1100)` in `rtcProbe`, so the clock code still touches no UI.
  - After start-up: wait until 1,200 ms have passed, run the outro, wait until it's done, then `uiBegin()`. That loads the face as a real arrival, so `uiEntering()` makes F1 play.
- **`config.h`:** the §4 tokens.
- **`Horodyne.ino`:** call `uiDim()` (→ `motionStopAll()`) on entering `ST_DIM`. `uiOnWake` already learns whether the wake was long.
- **Measurement:**
  - `hal_display.cpp`: the flush callback counts frames, pixels sent and microseconds spent.
  - A new serial command, `ui`, prints frames, pixels, FSE and render time since the last `ui`, then resets. This is the tool for M5 and §8.
- **Settings:** nothing new. Low Power Mode is the switch.

## 8. Acceptance

- **Each catalogue entry:** run `ui`, trigger it once, run `ui` again. The FSE minus the static redraw is within its budget, and the number goes in §5's measured column.
- **Low Power Mode:** a wake and an app open draw no animation frames, only the static screen (and no transitions, as today).
- **Screen-on time:** unchanged per wake. Dim and sleep come at the same `lastInputMs` offsets as in build 44.
- **Loops:** the frame count stops rising within one frame of dimming, and on battery within `MOTION_LOOP_MAX_MS`.
- **No rebuild replays:** a sync while the face is open plays no F1.
- **Startup:**
  - The first `ui` after a boot (it covers everything since power-on) reads ≤ 15 FSE plus whatever came after.
  - The face appears no later than 1.5 s after the splash, as today.
  - The RTC check still reports `ticking` on a board whose clock chip works.
  - Low Power Mode boots to the static splash.
- **Optional:** two comparable days on battery, before and after, show no difference beyond ±1 %.

## 9. Open questions

- The real currents in §2: measure with a USB meter, battery unplugged, in Phase 0.
- What a fade really costs compared with a slide (T1/T2), and whether 160 ms still reads as a fade.
- Whether F2, the minute roll, is worth keeping: the screen is only on for about 12 s, so it is seen rarely.
- Whether a separate **Reduce motion** setting is wanted, or Low Power Mode is enough.

Interactive demo of every animation, its redraw area and its cost: [HoroDyne Motion](https://claude.ai/artifact/1dBT7hNgPBQjwXaAmYLV2T) (private).

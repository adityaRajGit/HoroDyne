# Watch animations — implementation plan

Spec: [animations design](../specs/2026-11-12-animations-design.md) · Demo: [HoroDyne Motion](https://claude.ai/artifact/1dBT7hNgPBQjwXaAmYLV2T) (private; plays every animation with its redraw area and cost)

Five phases. Each one ships on its own and ends the same way:

1. `sh build.sh`, flash, and on the watch trigger every animation in the phase, with a `ui` reading before and after each.
2. Write the measured FSE into spec §5's "Measured" column. Anything over budget is shortened, made smaller or dropped before moving on.
3. Repeat the checks with Low Power Mode on: no animation frames at all.
4. Commit the phase on its own.

Phase 0 has to come first. The others can be reordered.

## Phase 0: measure first, then the motion core

No visible change. It gives every later phase its ruler.

- [x] `hal_display.cpp` / `.h`: in `flushCb`, count frames, pixels (`w × h`) and microseconds. Add `displayStats(&frames, &px, &us)` and a reset.
- [x] `Horodyne.ino`: a serial `ui` command that prints `ui: N frames, P px (F FSE), R ms rendering since last` and resets.
- [ ] **Baseline:** measure the following and write the results into spec §5 (T1, T2) and §2:
  - a wake onto the face
  - opening each app
  - one slide and one fade
  - 10 s of Level and of Stopwatch
- [ ] **Optional, with a USB meter in line and the battery unplugged:** screen-on idle current, and current during the Stopwatch. Those replace the assumptions in spec §2.
- [x] `config.h`: the `MOTION_*` tokens from spec §4.
- [x] `ui_motion.h/.cpp`:
  - `motionOn()`
  - `motionValue()`
  - `motionLoop()`, `motionLoopStop()` and `motionStopAll()`, with a fixed-size loop registry (8 slots)
  - the 10 s cap on battery
- [x] `ui.cpp`: `uiEntering()` (set in `uiGo` when the screen changes, and in `uiOnWake` for a long wake; false in `uiRefresh`), and `uiDim()`.
- [x] `Horodyne.ino`: call `uiDim()` on entering `ST_DIM`.
- [ ] **Decide T2:** if a fade costs ≥ 1.5 × a slide, set fades to 160 ms in `uiGo`.

**Check:** the watch looks and behaves exactly as before (apart from T2), and `ui` gives stable numbers for the same action.

## Phase 1: touch feedback and spinners (U1, U2, F3, U4)

The biggest gain in how quick it feels, for the least cost.

- [x] U1: a shared pressed-state style with a 120 ms transition (opacity 70 %, scale 96 %), applied in `uiButton`.
- [x] U2: check that `lv_switch`'s own knob animation is on, and set it to 120 ms.
- [x] F3: the face's refresh glyph spins through `motionLoop` while `uiSyncing()`.
- [x] U4: the Control Center sync button does the same.

**Check:** a tap ≤ 1 FSE, and the spinner stops the frame a sync ends, and on dim.

## Phase 2: the face (F1, F2, F4, F5)

The screen seen on every wake, so the budget is strictest here.

- [x] F1: on `uiEntering()`, `motionTicks` takes the dial from 0 to today's count while `motionCount` counts the steps up, in 400 ms. If there are no steps, nothing plays.
- [x] F2: the minute digits sit in a clipped 96 × 72 box. On a minute change, the old label slides up and out while the new one slides in over 200 ms (the hour digits do the same on the hour).
- [x] B1 startup (after F1, which it hands over to):
  - `svc_clock`: `clockBegin(wait)` takes an optional wait function in place of `delay(1100)`.
  - `Horodyne.ino`: `bootWait(ms)` keeps LVGL drawing and the watchdog fed. Reorder `setup()` as: splash → IMU → `clockBegin(bootWait)` → steps → wait until ≥ 1,200 ms → `uiBootOutro()` → wait for `uiBootDone()` → `uiBegin()`.
  - `ui.cpp`: `uiBoot(animate)` (40 tick objects, 8 letter labels, version, SENJU), plus `uiBootOutro()` and `uiBootDone()`. Low Power Mode keeps today's static splash.
  - Check:
    - the first `ui` after a boot reads ≤ 15 FSE
    - the face appears by 1.5 s
    - the log still says `rtc: ticking`
    - Low Power Mode boots static
- [x] F4: the battery pill breathes at 4 frames a second while charging.
- [x] F5: the CI glyph breathes at 6 frames a second while the head run is in progress.

**Check:**
- a long wake ≤ 5 FSE
- a short wake (< 2 min) and a sync while the face is open play no F1
- screen-on time unchanged

## Phase 3: apps and the Smart Stack (A1–A5, S1)

- [x] A1 Activity: `motionArc`, `motionCount` and `motionBars` (12 bars staggered 20 ms apart).
- [x] A2 Battery: the fill grows, and shimmers at 4 frames a second while charging.
- [x] A3 Timer: the bar flashes at 4 frames a second while the alarm rings, stopping with the alarm.
- [x] A4 GitHub run: the job bars fill left to right, and the running job's bar shimmers at 6 frames a second.
- [x] A5 GitHub PR: the merged tick pops (`lv_anim_path_overshoot`, 300 ms).
- [x] S1 Smart Stack: the card ring sweeps when the card is shown.

**Check:** each app open ≤ 10 FSE on top of its transition, and nothing replays when a sync rebuilds the screen.

## Phase 4: tune and document

- [ ] Shorten or drop anything that measured over budget (U3 and F2 are the first candidates).
- [ ] Optional: two comparable days on battery, before and after, within ±1 %.
- [x] Main spec §6: link the animations spec, and remove "apps zoom in from the grid".
- [x] Skill `animation.md`: add the motion budget (spec §3) and `ui_motion` helpers, so new screens follow them.
- [x] README: mention the motion and that Low Power Mode turns it off.

## Risks

| Risk | Guard |
|---|---|
| An entry animation replays after every sync | `uiEntering()` (M3), checked in Phases 2 and 3 |
| A loop keeps running after its screen is gone | Loops are bound to their object, `motionStopAll()` runs on dim, and `appsLeaving()` stops loops too |
| An animation fights a `RefreshFn` that sets the same value every second | Refresh functions set the value only when it changes, as `uiSetText` already does |
| Low Power Mode leaks an animation | Every helper starts with `motionOn()`, checked with Low Power Mode on in every phase |
| The estimates in spec §2 are wrong | Phase 0 measures before anything is added, and every animation gets a measured number |

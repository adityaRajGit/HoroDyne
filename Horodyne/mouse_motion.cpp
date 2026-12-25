#include "mouse_motion.h"
#include "config.h"
#include <math.h>
#include <string.h>

static const float RAD = 0.0174533f;

static float    point[3] = { 0, 0, 0 };   // the direction that aims at the computer
static float    up[3] = { 0, 0, 0 };      // away from the ground; all 0 = not known yet
static float    bias[3] = { 0, 0, 0 };    // what the gyroscope reads when nothing moves, dps
static bool     biasKnown = false;
static float    lo[3], hi[3], sum[3];     // the current stretch of readings, checked for stillness
static uint16_t count = 0;
static float    stretchS = 0;
static uint8_t  disagree = 0;             // still stretches in a row that contradict the known drift
static float    vx = 0, vy = 0;           // smoothed speed, dps: right and up are positive
static float    px = 0, py = 0;           // pixels not sent yet: right and down are positive
static float    frozenS = 0;

static float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void cross(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static bool unit(float v[3]) {
    float n = sqrtf(dot(v, v));
    if (n < 1e-6f) return false;
    for (int i = 0; i < 3; i++) v[i] /= n;
    return true;
}

void mmReset(MouseHold hold) {
    memset(point, 0, sizeof(point));
    if (hold == HOLD_IN_HAND) point[1] = IMU_TOP_Y;
    else                      point[0] = hold == HOLD_LEFT_WRIST ? IMU_RIGHT_X : -IMU_RIGHT_X;
    memset(up, 0, sizeof(up));
    count = 0;
    vx = vy = px = py = frozenS = 0;
}

// The gyroscope reads a few dps even at rest, and that would creep the pointer across the screen.
// A stretch in which every axis stayed within a narrow band is a watch at rest: its average is the drift.
// ponytail: a perfectly even slow turn looks the same. An arm can hardly hold one, so a stretch far from
// the known drift is ignored, unless four in a row say the same (the chip warmed up, or the first was wrong).
static void learnBias(const float dps[3], float dt) {
    if (count == 0) { stretchS = 0; memset(sum, 0, sizeof(sum)); }
    for (int i = 0; i < 3; i++) {
        if (count == 0 || dps[i] < lo[i]) lo[i] = dps[i];
        if (count == 0 || dps[i] > hi[i]) hi[i] = dps[i];
        sum[i] += dps[i];
        if (hi[i] - lo[i] > MOUSE_STILL_DPS) { count = 0; return; }
    }
    count++;
    stretchS += dt;
    if (stretchS < MOUSE_STILL_S) return;
    float mean[3];
    bool far = false;
    for (int i = 0; i < 3; i++) {
        mean[i] = sum[i] / count;
        far |= fabsf(mean[i] - bias[i]) > 2.0f;
    }
    count = 0;
    disagree = biasKnown && far ? disagree + 1 : 0;
    if (disagree > 0 && disagree < 4) return;
    float k = biasKnown && !disagree ? 0.3f : 1;
    for (int i = 0; i < 3; i++) bias[i] += k * (mean[i] - bias[i]);
    disagree = 0;
    biasKnown = true;
}

// Which way is up: turned along with the watch by the gyroscope, and pulled gently towards what the
// accelerometer says. That alone would swing whenever the arm speeds up.
static void trackUp(const float w[3], const float g[3], float dt) {
    float a[3] = { g[0], g[1], g[2] };
    float mag = sqrtf(dot(a, a));
    bool calm = mag > 0.8f && mag < 1.2f && unit(a);
    if (dot(up, up) == 0) {
        if (calm) memcpy(up, a, sizeof(up));
        return;
    }
    float d[3];
    cross(up, w, d);   // a direction fixed in the room, seen from the turning watch
    for (int i = 0; i < 3; i++) up[i] += d[i] * RAD * dt;
    if (calm) {
        float k = dt / 0.5f;
        if (k > 1) k = 1;
        for (int i = 0; i < 3; i++) up[i] += k * (a[i] - up[i]);
    }
    unit(up);
}

// Pixels per degree: few when slow, for small targets; many when fast, to cross the screen.
static float gain(float speed) {
    float t = (speed - MOUSE_SLOW_DPS) / (MOUSE_FAST_DPS - MOUSE_SLOW_DPS);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return MOUSE_GAIN_SLOW + t * (MOUSE_GAIN_FAST - MOUSE_GAIN_SLOW);
}

// Movement the radio couldn't send yet: a cap, so the pointer can't leap when it catches up.
static float clampPx(float v) { return v > 1000 ? 1000 : v < -1000 ? -1000 : v; }

void mmFeed(const float dps[3], const float g[3], float dt) {
    if (dt <= 0) return;
    if (dt > 0.1f) dt = 0.1f;   // after a stall: the reading doesn't speak for the whole gap
    learnBias(dps, dt);
    float w[3];
    for (int i = 0; i < 3; i++) w[i] = dps[i] - bias[i];
    trackUp(w, g, dt);
    if (dot(up, up) == 0) return;

    // Sideways is turning about the vertical. Up is lifting the pointing direction, which turns about
    // the horizontal line across it. So a watch that is rolled or tilted still moves the pointer straight.
    float across[3];
    cross(point, up, across);
    float level = sqrtf(dot(across, across));      // 1 = pointing at the horizon, 0 = straight up or down
    if (level < 0.3f) level = 0.3f;
    float x = -dot(w, up);
    float y = dot(w, across) / level;

    // Smooth more when slow (tremor), less when fast (lag): the cutoff rises with the speed.
    float speed = sqrtf(x * x + y * y);
    float rc = 1.0f / (6.2832f * (MOUSE_SMOOTH_HZ + MOUSE_SMOOTH_PER_DPS * speed));
    float k = dt / (dt + rc);
    vx += k * (x - vx);
    vy += k * (y - vy);

    if (frozenS > 0) { frozenS -= dt; vx = vy = 0; return; }   // the jolt mustn't carry on afterwards
    speed = sqrtf(vx * vx + vy * vy);
    if (speed <= MOUSE_DEAD_DPS) return;
    float scale = (speed - MOUSE_DEAD_DPS) / speed * gain(speed) * dt;   // starts from 0: no jump at the edge
    px = clampPx(px + vx * scale);
    py = clampPx(py - vy * scale);
}

void mmFreeze(float seconds) { if (seconds > frozenS) frozenS = seconds; }

bool mmTake(int16_t &dx, int16_t &dy) {
    dx = (int16_t)px;   // towards 0: the fraction stays for next time
    dy = (int16_t)py;
    px -= dx;
    py -= dy;
    return dx || dy;
}

void mmPutBack(int16_t dx, int16_t dy) { px = clampPx(px + dx); py = clampPx(py + dy); }

bool mmSteady() { return biasKnown; }

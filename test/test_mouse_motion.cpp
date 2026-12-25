// PC check of the Mouse app's motion maths. Build: see run_tests.sh.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include "../Horodyne/mouse_motion.cpp"

uint32_t fakeMillis = 0;
uint16_t fakePinMv = 0;

struct V { float x, y, z; };
static V operator*(V a, float k) { return { a.x * k, a.y * k, a.z * k }; }
static V operator+(V a, V b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
static V crossV(V a, V b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static float dotV(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// The watch as a box in a room: x = the room's right, y = towards the computer, z = up.
// right, top and out are the screen's edges and its front.
static V right, top, out;
static const V R_RIGHT = { 1, 0, 0 }, R_AHEAD = { 0, 1, 0 }, R_UP = { 0, 0, 1 };
static V drift = { 0, 0, 0 };   // dps, chip axes
static const float DT = 0.007f;

static V rotate(V v, V axis, float deg) {   // axis is a unit vector
    float a = deg * 0.0174533f;
    return v * cosf(a) + crossV(axis, v) * sinf(a) + axis * (dotV(axis, v) * (1 - cosf(a)));
}
// Room vector to chip axes. The chip looks out of the back: x = -right, y = top, z = -out.
static void toChip(V v, float o[3]) { o[0] = -dotV(v, right); o[1] = dotV(v, top); o[2] = -dotV(v, out); }

static float noise(float amp) { return amp * (2.0f * rand() / RAND_MAX - 1); }

static void step(V dps, float shake = 0) {   // turns the watch about a room vector for one reading
    float w[3], g[3];
    toChip(dps, w);
    toChip(R_UP, g);
    w[0] += drift.x + noise(0.2f + shake); w[1] += drift.y + noise(0.2f + shake); w[2] += drift.z + noise(0.2f + shake);
    mmFeed(w, g, DT);
    float speed = sqrtf(dotV(dps, dps));
    if (speed == 0) return;
    V axis = dps * (1 / speed);
    right = rotate(right, axis, speed * DT);
    top = rotate(top, axis, speed * DT);
    out = rotate(out, axis, speed * DT);
}

struct Px { long x, y; };
static Px run(V dps, float seconds, float shake = 0) {
    Px t = { 0, 0 };
    for (float s = 0; s < seconds; s += DT) {
        step(dps, shake);
        int16_t dx, dy;
        mmTake(dx, dy);
        t.x += dx;
        t.y += dy;
    }
    return t;
}

// Screen up, with the arm (or the watch's top edge) pointing at the computer.
static void place(MouseHold h) {
    out = R_UP;
    if (h == HOLD_LEFT_WRIST)       right = R_AHEAD;
    else if (h == HOLD_RIGHT_WRIST) right = R_AHEAD * -1;
    else                            right = R_RIGHT;
    top = crossV(out, right);
    mmReset(h);
}

static const V TURN_RIGHT = R_UP * -1, LIFT = R_RIGHT;   // clockwise from above; the front end rises

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    // The chip's axes have to be right-handed, or gyroscope and accelerometer disagree.
    place(HOLD_IN_HAND);
    float cx[3], cy[3];
    toChip(R_RIGHT, cx); toChip(R_AHEAD, cy);
    assert(cx[0] == IMU_RIGHT_X && cy[1] == IMU_TOP_Y);

    // Drift: unknown at first, learned after a moment at rest, then the pointer stays put.
    drift = { 4.0f, -3.0f, 2.5f };
    assert(!mmSteady());
    run({ 0, 0, 0 }, 2);
    assert(mmSteady());
    Px p = run({ 0, 0, 0 }, 30);
    assert(p.x == 0 && p.y == 0);

    // Every way of wearing it: right is right, up is up, and neither leaks much into the other.
    for (int h = 0; h < HOLD_COUNT; h++) {
        place((MouseHold)h);
        run({ 0, 0, 0 }, 1);
        p = run(TURN_RIGHT * 30, 0.5f);
        printf("hold %d: 15 deg right -> %ld, %ld px\n", h, p.x, p.y);
        assert(p.x > 150 && labs(p.y) < p.x / 20);
        p = run(TURN_RIGHT * -30, 0.5f);
        assert(p.x < -150 && labs(p.y) < -p.x / 20);
        p = run(LIFT * 30, 0.5f);
        printf("hold %d: 15 deg up    -> %ld, %ld px\n", h, p.x, p.y);
        assert(p.y < -150 && labs(p.x) < -p.y / 20);
    }

    // Wrist rolled 60 degrees and the arm pointing 25 degrees down: still straight.
    place(HOLD_LEFT_WRIST);
    right = rotate(right, R_RIGHT, -25); top = rotate(top, R_RIGHT, -25); out = rotate(out, R_RIGHT, -25);
    V along = right;
    top = rotate(top, along, 60); out = rotate(out, along, 60);
    mmReset(HOLD_LEFT_WRIST);
    run({ 0, 0, 0 }, 1);
    p = run(TURN_RIGHT * 30, 0.5f);
    printf("rolled: right -> %ld, %ld px\n", p.x, p.y);
    assert(p.x > 150 && labs(p.y) < p.x / 10);
    p = run(TURN_RIGHT * -30, 0.5f);
    p = run(LIFT * 30, 0.5f);
    printf("rolled: up    -> %ld, %ld px\n", p.x, p.y);
    assert(p.y < -150 && labs(p.x) < -p.y / 10);

    // Rolling the wrist alone (reaching for a button) hardly moves the pointer.
    place(HOLD_LEFT_WRIST);
    run({ 0, 0, 0 }, 1);
    p = run(R_AHEAD * 60, 0.5f);
    printf("roll only: %ld, %ld px\n", p.x, p.y);
    assert(labs(p.x) < 30 && labs(p.y) < 30);

    // Fast goes further than slow for the same angle.
    place(HOLD_IN_HAND);
    run({ 0, 0, 0 }, 1);
    Px slow = run(TURN_RIGHT * 6, 2.0f);
    run({ 0, 0, 0 }, 0.5f);
    Px fast = run(TURN_RIGHT * 120, 0.1f);
    fast.x += run({ 0, 0, 0 }, 0.3f).x;
    printf("12 deg slow %ld px, fast %ld px\n", slow.x, fast.x);
    assert(slow.x > 80 && fast.x > slow.x * 2);

    // A slow, slightly shaky movement isn't mistaken for drift.
    run({ 0, 0, 0 }, 1);
    p = run(TURN_RIGHT * 3, 6.0f, 0.8f);
    printf("slow 18 deg: %ld px\n", p.x);
    assert(p.x > 100);
    p = run({ 0, 0, 0 }, 10);
    assert(labs(p.x) < 5 && labs(p.y) < 5);

    // Tremor at rest stays under a couple of pixels.
    p = run({ 0, 0, 0 }, 5, 1.0f);
    assert(labs(p.x) < 5 && labs(p.y) < 5);

    // Freeze: nothing moves, and nothing leaps once it ends.
    mmFreeze(0.2f);
    p = run(TURN_RIGHT * 100, 0.19f);
    assert(p.x == 0 && p.y == 0);
    p = run({ 0, 0, 0 }, 1);
    assert(labs(p.x) < 40);

    // Movement that couldn't be sent is kept, but never piles up into a leap.
    int16_t dx, dy;
    mmTake(dx, dy);
    mmPutBack(7, -3);
    assert(mmTake(dx, dy) && dx == 7 && dy == -3 && !mmTake(dx, dy));
    for (int i = 0; i < 100; i++) mmPutBack(500, -500);
    mmTake(dx, dy);
    assert(dx == 1000 && dy == -1000);

    // The chip warms up and drifts away from what was learned: it catches on.
    drift = { 9.0f, -3.0f, 2.5f };
    run({ 0, 0, 0 }, 4);
    p = run({ 0, 0, 0 }, 10);
    assert(p.x == 0 && p.y == 0);

    // A stalled loop doesn't fling the pointer.
    float w[3] = { 0, 0, 300 }, g[3];
    toChip(R_UP, g);
    mmFeed(w, g, 5.0f);
    mmTake(dx, dy);
    assert(abs(dx) <= 1000 && abs(dy) <= 1000);

    printf("mouse motion tests passed\n");
}

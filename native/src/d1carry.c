// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: what the hands do with the weapons in a headset (d1carry.h has what goes in and out). The logic alone, no game, no OpenXR.
//
// WHOSE SQUEEZE IS IT. The grips are the game's grenade and melee (d1vrpad.h), so every squeeze belongs to one side only, and which one
// is settled before the hand closes: an OPEN hand at one of our places has its grip taken, and a squeeze there is ours until it opens,
// wherever the hand goes. One that was closed when it came there is the game's until it opens. So no squeeze does both.
//
//   behind a shoulder       the weapon there, if one hangs there                    nobody rests a hand there: being there is enough
//   at the gun hand's hip   the primary, if it isn't in the hand                    arms hang there: only a hand that WENT there (Reach)
//   at the other hip        a magazine, if the gun wants one                        the same
//   at the gun's fore-end   the gun, with the second hand                           not a hand that has a magazine
//   at the gun's grip       the same; and the gun changes hands when its own hand then squeezes and lets go
//   anywhere else           the game's
//
// THE GAME HAS THE LAST WORD. Which weapon is in the hands comes in with every step. A holster asks (Swap), looks what the game makes of
// it and asks again; after a while it gives up, and nothing here has changed. A magazine that is in asks for the game's own reload (Load).
//
// The body, the holsters behind the shoulders, the judge of a reaching hand, the magnet, the slam and the quick reload are a port of the
// user's own mod RubiconVR (src/carry/CarryFlow.h, src/reload/ReloadFlow.h, HipReach.h, QuickReload.h, HipRack.h, HipPlace.h), where
// most of the numbers were measured or tuned in a headset. What is said there about a number is in its docs/HOLSTERS.md and RELOAD.md.
// That code's notice:
//
//   MIT License. Copyright (c) 2026 endynamoo
//
//   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files
//   (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge,
//   publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do
//   so, subject to the following conditions:
//
//   The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
//   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE
//   FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
//   CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#include "d1carry.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265f
#define DEG (PI / 180.0f)

// ---- Numbers that are no words, all from RubiconVR unless it says otherwise. cm and seconds. ----
#define LONG_STEP 0.1f     // a longer step counts as this
#define BREAK 0.5f         // a gap in which anything may have happened
#define AWAY_KEEP 3.0f     // out of play this long: everything is forgotten
#define HIP_BACK 5.0f      // the hip joints: behind the neck, and to each side
#define HIP_SIDE 20.0f
#define NECK_UP 14.7f      // the neck's pivot under the eyes, and behind them
#define NECK_BACK 10.5f
#define LOOSE (35 * DEG)   // the body follows the head once it is this far off, and slowly in between
#define FOLLOW 3.0f
#define GUESS 0.5f         // a place guessed without cameras is still about right
#define SLIDE 50.0f        // cm/s that guess may slide by itself
#define HEADING 0.25f      // a hand lost on its way would have arrived within this
#define DEEP 5.0f          // ... and so far inside
#define SMOOTH 0.04f       // a hand's speed is taken over about this
#define NEAR_AGAIN 0.3f    // between two ticks of one hand
#define SHORT_OF 6.0f      // a squeeze this close to a holster was perhaps meant for it, and is explained
#define HIP_GRACE 0.12f    // a guess at the hips is good for this long, then the hand stays where it was
#define PRESS_LEAST 0.1f   // a squeeze handed on late lasts at least
#define TAP_MOVES 8.0f     // and its hand stayed this near
#define REACH_BACK 0.8f    // what the hand did in this time says what it is up to
#define REACH_MOVED 12.0f  // it went this far in it, or it lies there; a third less with the eyes down
#define REACH_SEEN 9.0f    // more room for a hand that moves with the eyes down
#define REACH_FROM 6.0f    // outside the size: a hand that was there comes from somewhere else
#define REACH_STAY 1.5f    // a hand that came may lie there; one that still feels its way has all its time
#define REACH_FEELS 5.0f
#define REACH_LEAVE 2.0f
#define REACH_STILL 0.75f  // of the size: a hand that lies there with the eyes on it
#define GRIP_GRACE 0.08f   // a grip may read open and still hold a magazine or the gun
#define HOLD_TAKE 0.15f    // in the hand before the magnet may have it
#define RUN_UP 6.0f        // it goes in from at least this far before the well
#define NEARER 3.0f        // the pull at the well: 1 + this times
#define PUSH_MOST 300.0f
#define SEAT_MOST 1.5f     // home by then, whatever the numbers say
#define HAND_HOLD 2.0f     // a hand may be unplaced with a magazine in it
#define FROM_RACK 0.12f    // a magazine from the hip into the hand
#define RACK_LEAN (25 * DEG)
#define RACK_INWARD (10 * DEG)
#define RACK_GRIP 10.0f
#define RACK_TALL 12.0f
#define SLAM_OVER 0.05f    // a hand's speed toward the well is taken over this
#define SLAM_LEAST 0.03f
#define SLAM_SHARE 0.6f
#define ONE_STEP 0.65f     // more than this in one step: the tracking jumped
#define HAND_MOST 1200.0f
#define STILL 40.0f
#define QUICK_JUMP 0.18f
#define QUICK_HOME 0.10f
#define QUICK_UNDER 8.0f
#define QUICK_LET_GO 0.10f
#define QUICK_LEAK 30.0f
#define QUICK_MOVED 18.0f
#define QUICK_SEEN 0.6f
#define QUICK_NEAR 16.0f
#define RACK_PULSE 1.7f
#define FORE_LOST 0.5f     // [ours] the second hand may be unplaced this long and still hold the gun
#define FORE_TURN 60.0f    // [ours] degrees the barrel may be off its hand's own aim before the second hand has lost it
#define LOAD_MOST 8.0f     // [ours] the game's reload is over by then as far as we care
#define GIVE_UP 2.0f       // [ours] after a reload the game did not make, it may do so by itself for this long

// ---- Vectors and turns ----
typedef struct { float x, y, z; } V3;
typedef struct { float x, y, z, w; } Q4;
typedef struct { V3 p; Q4 q; } P3;  // cm in the headset's space
static const Q4 Q_ONE = {0, 0, 0, 1};

static V3 v3(float x, float y, float z) { return (V3){x, y, z}; }
static V3 add(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 sub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static V3 mul(V3 a, float k) { return v3(a.x * k, a.y * k, a.z * k); }
static float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 cross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static float len(V3 a) { return sqrtf(dot(a, a)); }
static V3 unit(V3 a, V3 or) { float l = len(a); return l > 1e-5f ? mul(a, 1 / l) : or; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float mix(float a, float b, float t) { return a + (b - a) * t; }
static V3 mix3(V3 a, V3 b, float t) { return add(a, mul(sub(b, a), t)); }
static float smooth(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static float toward(float v, float to, float by) { return v < to ? fminf(to, v + by) : fmaxf(to, v - by); }
static float share(float dt, float s) { return s > 0 ? dt / s : 1.0f; }

static Q4 qmul(Q4 a, Q4 b) {
    return (Q4){a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
static Q4 qconj(Q4 q) { return (Q4){-q.x, -q.y, -q.z, q.w}; }
static Q4 qnorm(Q4 q) {
    float l = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return l > 1e-6f ? (Q4){q.x / l, q.y / l, q.z / l, q.w / l} : Q_ONE;
}
static V3 rot(Q4 q, V3 v) {
    V3 u = v3(q.x, q.y, q.z), t = mul(cross(u, v), 2);
    return add(add(v, mul(t, q.w)), cross(u, t));
}
static float qangle(Q4 a, Q4 b) {  // degrees
    Q4 d = qmul(qconj(a), b);  // not by acosf: near 1 it knows no angle under 0.04 degrees, and a tremor is no larger
    return 2 * atan2f(sqrtf(d.x * d.x + d.y * d.y + d.z * d.z), fabsf(d.w)) / DEG;
}
static Q4 qmix(Q4 a, Q4 b, float t) {
    float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w, s = d < 0 ? -1.0f : 1.0f, ka = 1 - t, kb = t;
    d = fabsf(d);
    if (d < 0.9995f) {
        float w = acosf(d), k = 1 / sinf(w);
        ka = sinf((1 - t) * w) * k;
        kb = sinf(t * w) * k;
    }
    kb *= s;
    return qnorm((Q4){a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb, a.w * ka + b.w * kb});
}
static Q4 qfromto(V3 a, V3 b) {  // unit vectors
    float d = dot(a, b);
    if (d < -0.9999f) {
        V3 side = unit(cross(a, fabsf(a.x) < 0.9f ? v3(1, 0, 0) : v3(0, 1, 0)), v3(0, 1, 0));
        return (Q4){side.x, side.y, side.z, 0};
    }
    V3 c = cross(a, b);
    return qnorm((Q4){c.x, c.y, c.z, 1 + d});
}
static Q4 qturn(V3 axis, float rad) { float s = sinf(rad / 2); return (Q4){axis.x * s, axis.y * s, axis.z * s, cosf(rad / 2)}; }
// -z along `ahead`, y as near to `up` as it goes.
static Q4 qlook(V3 ahead, V3 up) {
    Q4 q = qfromto(v3(0, 0, -1), unit(ahead, v3(0, 0, -1)));
    V3 f = rot(q, v3(0, 0, -1)), y = rot(q, v3(0, 1, 0)), want = sub(up, mul(f, dot(up, f)));
    if (len(want) < 1e-3f) return q;
    want = unit(want, y);
    float a = atan2f(dot(cross(y, want), f), dot(y, want));
    return qnorm(qmul(qturn(f, a), q));
}
static P3 pose_in(const D1VrPose* p) {
    return (P3){v3(p->pos[0] * 100, p->pos[1] * 100, p->pos[2] * 100), qnorm((Q4){p->q[0], p->q[1], p->q[2], p->q[3]})};
}
static D1VrPose pose_out(P3 p) { return (D1VrPose){{p.p.x / 100, p.p.y / 100, p.p.z / 100}, {p.q.x, p.q.y, p.q.z, p.q.w}}; }
static P3 pmix(P3 a, P3 b, float t) { return (P3){mix3(a.p, b.p, t), qmix(a.q, b.q, t)}; }

// ---- The state ----
typedef struct {  // how far a hand went within REACH_BACK from where it is now
    V3 at[64];
    float age[64], since, far;
    int first, n;
} Moves;
typedef struct {  // is a squeeze here meant for what hangs here?
    Moves moves;
    int on, away;
    float cm, stay;
} Reach;

enum { HOME, OFF };  // sides: the gun hand's and the other
enum { FREE, GAME, HOLSTER, MAGAZINE, FORE, PASS, GIVE, OURS };  // whose the squeeze is; OURS: done with, but still closed
typedef struct {
    P3 grip, aim;
    V3 raw, hip;           // from the neck, x to the gun hand's side: as the runtime has it, and held still while no camera sees it
    int placed, seen, on, closed, ever;
    float unplaced, unseen;  // s
    float open_s, held;
    // Behind a shoulder
    int behind, side;
    float leaves, outside, speed, lost;
    V3 at, going;
    // At a hip
    Reach weapon, magazine;
    int owner, armed, slot;  // armed: what a squeeze now would be; slot: from which holster
    float since_trigger, since_near;
    int trigger, pulled;     // down; since this step
    // A squeeze at the magazine that may yet turn out not to be for it
    int maybe;
    float went, give;
    V3 from;
    // The hand as drawn: off the real one by this much, and how much of that is left
    V3 off;
    float off_k;
    // What it feels
    const struct Pulse* pulse;
    int pulses;
    float pulse_s;
} Hand;

struct D1Carry {
    int begun, mode, home, gun;
    double time;
    float away, clock;
    // the body
    int have_yaw;
    float yaw, eyes_down;
    V3 neck;
    Hand hand[2];
    // the weapon, as of the last step
    int slot, kind, usable, by_hand, dry, wants;
    u32 weapon;
    int mag;
    float dry_s;
    // Swap
    int want, want_hand, tries;
    float want_s, ask_s, press_s;
    int pressing;
    // the gun
    int filtered;
    Q4 q, raw_q, delta;      // steadied; the last aim, for its speed; what the second hand turns it by
    float turning;           // degrees a second
    float hold;
    V3 fore_ref;             // where on the gun the second hand took it
    P3 at;
    int sights, eye;
    float sight, sight_s;
    // the magazine
    int stage, mag_hand, own, was_dry, pushed_in, going_in;
    float held, line, blend, seating, slam, push, along, from_rack, home_s, loose, most, quick_s;
    int have_step, steps;
    V3 step_at, step[16];
    float step_dt[16], slam_along, slam_total;
    P3 rack_from;
    float quick_from, quick_down;  // the gun's way down onto the magazine at the hip
    float rack_show, rack_glow;
    // Load
    int load, load_mag, load_tries;
    float load_s, load_try, no_hold;
    int load_seen;
};
enum { LOAD_NONE, LOAD_ASK, LOAD_RUN };

// ---- What the hands feel: RubiconVR's CarryFeel.h and ReloadFeel.h, whose times are its sounds' ----
typedef struct Pulse { float at, ms, strength, hz; } Pulse;
#define PULSES(name, ...) static const Pulse name[] = {__VA_ARGS__}
PULSES(k_near, {0, 14, 0.22f, 0});
PULSES(k_asked, {0, 18, 0.45f, 0});
PULSES(k_drawn, {0, 50, 0.85f, 70}, {56, 25, 0.60f, 0}, {90, 130, 0.18f, 90});
PULSES(k_refused, {0, 30, 0.45f, 0}, {150, 30, 0.40f, 0});
PULSES(k_hold, {0, 20, 0.50f, 0});
PULSES(k_let_go, {0, 15, 0.25f, 0});
PULSES(k_grab, {0, 14, 0.55f, 0}, {38, 12, 0.45f, 0}, {60, 35, 0.85f, 70}, {112, 70, 0.20f, 60});
PULSES(k_nothing, {0, 14, 0.40f, 0}, {135, 14, 0.35f, 0});
PULSES(k_out, {0, 18, 0.60f, 0}, {92, 28, 0.80f, 0}, {180, 14, 0.40f, 0});
PULSES(k_magnet, {0, 75, 0.10f, 0}, {80, 75, 0.18f, 0}, {160, 75, 0.28f, 0});
PULSES(k_seat_hand, {0, 45, 1.00f, 60}, {86, 16, 0.50f, 0});
PULSES(k_seat_gun, {0, 50, 1.00f, 60}, {86, 18, 0.60f, 0});
PULSES(k_slam_hand, {0, 70, 1.00f, 50}, {118, 40, 0.90f, 0}, {172, 110, 0.35f, 70});
PULSES(k_slam_gun, {0, 70, 1.00f, 50}, {118, 50, 1.00f, 0}, {180, 120, 0.35f, 70});
PULSES(k_drop, {0, 15, 0.30f, 0});
PULSES(k_dry, {0, 12, 1.00f, 0});
PULSES(k_loaded, {0, 35, 0.95f, 0});
typedef struct { const char* name; const Pulse *hand, *gun; u8 hands, guns; } EventIs;  // gun: in the gun's hand, when that is another
#define N(a) (u8)(sizeof a / sizeof *a)
static const EventIs k_event[D1C_EVENTS] = {
    [D1C_EV_NONE] = {"nothing", NULL, NULL, 0, 0},
    [D1C_EV_REACH] = {"reach", k_near, NULL, N(k_near), 0},
    [D1C_EV_ASKED] = {"asked", k_asked, NULL, N(k_asked), 0},
    [D1C_EV_DRAWN] = {"drawn", k_drawn, NULL, N(k_drawn), 0},
    [D1C_EV_REFUSED] = {"refused", k_refused, NULL, N(k_refused), 0},
    [D1C_EV_TWO] = {"two hands", k_hold, k_near, N(k_hold), N(k_near)},
    [D1C_EV_ONE] = {"one hand", k_let_go, NULL, N(k_let_go), 0},
    [D1C_EV_HANDED] = {"handed over", k_drawn, NULL, N(k_drawn), 0},
    [D1C_EV_SIGHTS_UP] = {"sights up", k_near, NULL, N(k_near), 0},
    [D1C_EV_SIGHTS_DOWN] = {"sights down", NULL, NULL, 0, 0},
    [D1C_EV_EMPTY] = {"empty", k_out, NULL, N(k_out), 0},
    [D1C_EV_OUT] = {"old one out", k_out, NULL, N(k_out), 0},
    [D1C_EV_DRY] = {"dry", k_dry, NULL, N(k_dry), 0},
    [D1C_EV_HIP] = {"at the magazine", k_near, NULL, N(k_near), 0},
    [D1C_EV_TAKEN] = {"magazine taken", k_grab, NULL, N(k_grab), 0},
    [D1C_EV_NOTHING_LEFT] = {"nothing left", k_nothing, NULL, N(k_nothing), 0},
    [D1C_EV_MAGNET_ON] = {"magnet on", k_magnet, k_near, N(k_magnet), N(k_near)},
    [D1C_EV_MAGNET_OFF] = {"magnet off", k_let_go, NULL, N(k_let_go), 0},
    [D1C_EV_SEATED] = {"seated", k_seat_hand, k_seat_gun, N(k_seat_hand), N(k_seat_gun)},
    [D1C_EV_SLAMMED] = {"slammed in", k_slam_hand, k_slam_gun, N(k_slam_hand), N(k_slam_gun)},
    [D1C_EV_DROPPED] = {"dropped", k_drop, NULL, N(k_drop), 0},
    [D1C_EV_LOADING] = {"the game reloads", NULL, NULL, 0, 0},
    [D1C_EV_LOADED] = {"loaded", k_loaded, NULL, N(k_loaded), 0},
    [D1C_EV_NOT_LOADED] = {"the game did not reload", k_refused, NULL, N(k_refused), 0},
};
const char* d1_carry_event_name(int e) { return e >= 0 && e < D1C_EVENTS ? k_event[e].name : "?"; }

static void feel(Hand* h, const Pulse* p, int n) {
    if (!n) return;
    h->pulse = p;
    h->pulses = n;
    h->pulse_s = 0;
}
static void say(D1Carry* s, D1CarryOut* o, int event, int hand, int slot, float strength) {
    if (o->count < (int)(sizeof o->said / sizeof *o->said)) o->said[o->count++] = (D1CarrySaid){event, hand, slot, strength};
    const EventIs* e = &k_event[event];
    feel(&s->hand[hand], e->hand, e->hands);
    if (hand != s->gun) feel(&s->hand[s->gun], e->gun, e->guns);
}
static void buzz(Hand* h, float strength, float dt, float* amount, float* seconds, float* hz) {
    if (!h->pulses) return;
    while (h->pulses && h->pulse_s * 1000 >= h->pulse->at) {  // a long step: only the newest one is worth it
        *amount = clampf(h->pulse->strength * strength, 0, 1);
        *seconds = h->pulse->ms / 1000;
        *hz = h->pulse->hz;
        h->pulse++;
        h->pulses--;
    }
    h->pulse_s += dt;
}
static void explain(D1CarryOut* o, int hand, const char* why) {
    if (!o->why) o->why = why, o->why_hand = hand;
}

// ---- The words ----
#define KIND(f0, f1, fu, wa, wu, su, sa, sway, k1, k2, heft, feed) {f0, f1, fu, wa, wu, su, sa, sway, k1, k2, heft, feed}
static const D1CarryFeel k_kind[D1C_KINDS] = {  // all [ours]; the columns: D1_CARRY_KIND_WORDS
    [D1C_UNKNOWN]     = KIND(18, 45, 2,   8, -6,   9, 5,  0.30f, 1.4f, 0.80f, 0.30f, D1C_FEED_MAGAZINE),
    [D1C_AUTO]        = KIND(18, 42, 2,  10, -5,   9, 5,  0.35f, 1.5f, 0.80f, 0.35f, D1C_FEED_MAGAZINE),
    [D1C_SCOUT]       = KIND(20, 48, 2,  10, -5,   9, 5,  0.35f, 1.4f, 0.75f, 0.40f, D1C_FEED_MAGAZINE),
    [D1C_PULSE]       = KIND(18, 44, 2,  10, -5,   9, 5,  0.35f, 1.5f, 0.80f, 0.35f, D1C_FEED_MAGAZINE),
    [D1C_HAND_CANNON] = KIND(0, 0, 0,     4,  2,   7, 2,  0.10f, 1.0f, 0.75f, 0.10f, D1C_FEED_CYLINDER),
    [D1C_SIDEARM]     = KIND(0, 0, 0,     0, -8,   6, 2,  0.05f, 0.9f, 0.65f, 0.05f, D1C_FEED_MAGAZINE),
    [D1C_SHOTGUN]     = KIND(22, 50, 0,  12, -2,   7, 5,  0.40f, 1.7f, 0.85f, 0.45f, D1C_FEED_SHELLS),
    [D1C_SNIPER]      = KIND(20, 45, 2,  10, -5,  11, 8,  0.60f, 1.9f, 0.80f, 0.60f, D1C_FEED_MAGAZINE),
    [D1C_FUSION]      = KIND(18, 42, 1,  10, -4,   9, 5,  0.45f, 1.5f, 0.80f, 0.45f, D1C_FEED_CELL),
    [D1C_MACHINE_GUN] = KIND(18, 45, 2,  12, -4,  10, 5,  0.80f, 1.9f, 0.90f, 0.75f, D1C_FEED_BELT),
    [D1C_ROCKET]      = KIND(10, 40, -4, 15,  0,  12, 5,  0.90f, 2.0f, 1.00f, 0.80f, D1C_FEED_LAUNCHER),
    [D1C_SWORD]       = KIND(0, 0, 0,     0,  0,   0, 0,  0,     1.0f, 1.00f, 0.20f, D1C_FEED_NONE),
    [D1C_SUPER_GUN]   = KIND(0, 0, 0,     4,  2,   7, 2,  0,     1.0f, 0.80f, 0.00f, D1C_FEED_NONE),
};
static const char* const k_kind_name[D1C_KINDS] = {"unknown", "auto", "scout", "pulse", "hand_cannon", "sidearm", "shotgun",
                                                   "sniper", "fusion", "machine_gun", "rocket", "sword", "super"};
const char* d1_carry_kind_name(int k) { return k >= 0 && k < D1C_KINDS ? k_kind_name[k] : "?"; }
const char* d1_carry_later(int feed) {
    static const char* const later[] = {
        [D1C_FEED_NONE] = "none: it isn't loaded",
        [D1C_FEED_MAGAZINE] = "the magazine to the well, then the bolt pulled back and let go",
        [D1C_FEED_CYLINDER] = "the gun tipped up: the cases fall out; the loader into the cylinder; a flick of the wrist shuts it",
        [D1C_FEED_SHELLS] = "shell by shell into the gate, as many as are wanted, a handful from the hip each time; then the pump",
        [D1C_FEED_BELT] = "the lid up, the box to its side, the lid struck shut",
        [D1C_FEED_LAUNCHER] = "the rocket from behind the shoulder into the muzzle, pushed home with the palm",
        [D1C_FEED_CELL] = "the spent cell pulled out sideways, the new one pushed in until it hums",
    };
    return feed >= 0 && feed < N(later) ? later[feed] : "?";
}
int d1_carry_guess(const D1CarryGame* g) {
    if (g->kind > D1C_UNKNOWN && g->kind < D1C_KINDS) return g->kind;
    int shells = g->per_load > 0 && g->size > 1 && g->per_load < 0.9f * (float)g->size;
    switch (g->slot) {
        case D1C_PRIMARY: return g->size <= 0 ? D1C_UNKNOWN : g->size <= 13 ? D1C_HAND_CANNON : g->size <= 21 ? D1C_SCOUT : g->size <= 30 ? D1C_PULSE : D1C_AUTO;
        case D1C_SPECIAL: return g->size <= 0 ? D1C_UNKNOWN : shells ? D1C_SHOTGUN : g->size >= 10 ? D1C_SIDEARM : g->size <= 4 ? D1C_SNIPER : D1C_FUSION;
        case D1C_HEAVY: return g->size <= 0 ? D1C_SWORD : g->size <= 4 ? D1C_ROCKET : D1C_MACHINE_GUN;
        case D1C_SUPER: return D1C_SUPER_GUN;
        default: return D1C_UNKNOWN;
    }
}

typedef struct { const char* name; size_t at; float def, lo, hi; } Word;
static const Word k_word[] = {
#define X(name, def, lo, hi, what) {#name, offsetof(D1CarryConfig, name), def, lo, hi},
    D1_CARRY_WORDS(X)
#undef X
};
static const Word k_kind_word[] = {
#define X(name, lo, hi, what) {#name, offsetof(D1CarryFeel, name), 0, lo, hi},
    D1_CARRY_KIND_WORDS(X)
#undef X
};
void d1_carry_defaults(D1CarryConfig* c) {
    for (size_t i = 0; i < sizeof k_word / sizeof *k_word; i++) *(float*)((char*)c + k_word[i].at) = k_word[i].def;
    memcpy(c->kind, k_kind, sizeof c->kind);
}
static int set_word(D1CarryConfig* c, const char* word, const char* value) {
    char* end;
    float v = strtof(value, &end);
    if (!strcmp(value, "on")) v = 1;
    else if (!strcmp(value, "off")) v = 0;
    else if (end == value || *end) return 0;
    const Word* list = k_word;
    size_t n = sizeof k_word / sizeof *k_word;
    char* base = (char*)c;
    const char* point = strchr(word, '.');
    if (point) {
        int k = 0;
        while (k < D1C_KINDS && (strncmp(word, k_kind_name[k], (size_t)(point - word)) || k_kind_name[k][point - word])) k++;
        if (k == D1C_KINDS) return 0;
        base = (char*)&c->kind[k];
        list = k_kind_word;
        n = sizeof k_kind_word / sizeof *k_kind_word;
        word = point + 1;
    }
    for (size_t i = 0; i < n; i++)
        if (!strcmp(word, list[i].name)) {
            if (!(v >= list[i].lo && v <= list[i].hi)) return 0;
            *(float*)(base + list[i].at) = v;
            return 1;
        }
    return 0;
}
int d1_carry_words(D1CarryConfig* c, const char* text, char* said, size_t n) {
    int bad = 0;
    if (n) said[0] = 0;
    while (text && *text) {
        size_t line = strcspn(text, "\n;"), use = strcspn(text, "\n;#");
        char buf[96], *w[3] = {0};
        int words = 0;
        if (use >= sizeof buf) use = sizeof buf - 1;
        memcpy(buf, text, use);
        buf[use] = 0;
        for (char* p = buf; *(p += strspn(p, " \t\r="));) {  // not strtok: other threads are about
            char* end = p + strcspn(p, " \t\r=");
            int last = !*end;
            *end = 0;
            if (words < 3) w[words++] = p;
            if (last) break;
            p = end + 1;
        }
        if (words && (words != 2 || !set_word(c, w[0], w[1]))) {
            if (!bad++ && n) snprintf(said, n, "%s%s%s", w[0], words > 1 ? " " : "", words > 1 ? w[1] : "");
        }
        text += line;
        if (*text) text++;
    }
    return bad;
}

// ---- The player's body ----
// Where the hips and shoulders are, from the headset alone: under the neck, which stays put as the head nods and turns; turned as the
// head is, but not with every glance. Standing or sitting makes no difference.
static void body_step(D1Carry* s, P3 head, float dt) {
    V3 f = rot(head.q, v3(0, 0, -1)), u = rot(head.q, v3(0, 1, 0));
    float x = f.x - u.x * f.y, z = f.z - u.z * f.y;  // looking down, the head's up points ahead; looking up, back
    if (x * x + z * z > 1e-4f) {
        float yaw = atan2f(x, -z);
        if (!s->have_yaw) s->yaw = yaw;
        float off = remainderf(yaw - s->yaw, 2 * PI) * expf(-dt / FOLLOW);
        s->yaw = remainderf(yaw - clampf(off, -LOOSE, LOOSE), 2 * PI);
        s->have_yaw = 1;
    }
    s->neck = add(head.p, rot(head.q, v3(0, -NECK_UP, NECK_BACK)));
    s->eyes_down = clampf((-15 - asinf(clampf(f.y, -1, 1)) / DEG) / 20, 0, 1);
}
static float side_sign(const D1Carry* s) { return s->home == D1C_RIGHT ? 1.0f : -1.0f; }
// From the neck: to the gun hand's side, up, ahead.
static V3 body_in(const D1Carry* s, V3 p) {
    V3 d = sub(p, s->neck);
    float si = sinf(s->yaw), co = cosf(s->yaw);
    return v3((d.x * co + d.z * si) * side_sign(s), d.y, d.x * si - d.z * co);
}
static V3 dir_out(const D1Carry* s, V3 b) {
    float si = sinf(s->yaw), co = cosf(s->yaw), x = b.x * side_sign(s);
    return v3(x * co + b.z * si, b.y, x * si - b.z * co);
}
static V3 body_out(const D1Carry* s, V3 b) { return add(s->neck, dir_out(s, b)); }
// The hip joints under the neck: Drillis and Contini's segment lengths, less the neck's way under the eyes and 5 for the hand's own.
static float hip_down(const D1CarryConfig* c) { return c->height * (0.936f - 0.530f) - NECK_UP - 5.0f; }

static float holster_cm(const D1CarryConfig* c, V3 b, int side) {
    float x = side == HOME ? b.x : -b.x;
    return len(v3(x - c->shoulder_out, b.y - c->shoulder_up, b.z + c->shoulder_back));
}
// How far a hand is short of a holster behind a shoulder; 0 or less: it is there. What is nearer to a hip is at the hip.
static float short_of(const D1CarryConfig* c, V3 b, int side) {
    float cm = holster_cm(c, b, side), hip = len(v3(fabsf(b.x) - HIP_SIDE, b.y + hip_down(c), b.z + HIP_BACK));
    return fmaxf(fmaxf(cm - c->shoulder_size, b.z - c->shoulder_front), cm - hip);
}
typedef struct { V3 mouth, into, grip; } Rack;  // the magazine at the hip, from the neck
static Rack rack_at(const D1CarryConfig* c) {
    Rack r;
    r.mouth = v3(-c->mag_out, c->mag_lift - hip_down(c), c->mag_ahead - HIP_BACK);
    r.into = v3(sinf(RACK_INWARD), cosf(RACK_INWARD) * cosf(RACK_LEAN), cosf(RACK_INWARD) * sinf(RACK_LEAN));
    r.grip = sub(r.mouth, mul(r.into, RACK_GRIP));
    return r;
}

// ---- A hand that reaches for something at a hip, or only hangs there ----
static void moves_step(Moves* m, V3 at, float dt) {
    for (int i = 0; i < m->n; i++) m->age[(m->first + i) % 64] += dt;
    while (m->n > 0 && m->age[m->first] > REACH_BACK) m->first = (m->first + 1) % 64, m->n--;
    m->since += dt;
    if (!m->n || m->since >= 0.015f) {
        if (m->n == 64) m->first = (m->first + 1) % 64, m->n--;
        int k = (m->first + m->n++) % 64;
        m->at[k] = at;
        m->age[k] = m->since = 0;
    }
    m->far = 0;
    for (int i = 0; i < m->n; i++) m->far = fmaxf(m->far, len(sub(at, m->at[(m->first + i) % 64])));
}
// `d`: from the place, weighted by the caller. `seen`: how near it is to where the eyes would see it.
static void reach_step(Reach* r, int placed, V3 at, float cm, float seen, float size, float looks, float dt) {
    if (!placed) {  // the hips are where a headset's cameras lose the hands: as it was, for a moment
        r->stay += dt;
        r->on = r->on && r->stay <= REACH_STAY;
        return;
    }
    r->cm = cm;
    moves_step(&r->moves, at, dt);
    int lies = looks >= 0.5f && fminf(seen, cm) <= REACH_STILL * size;
    if (cm > size + REACH_FROM) r->away = 1;
    int came = cm <= size + REACH_SEEN * looks && r->moves.far >= REACH_MOVED * (1 - looks / 3);
    int felt = cm <= size && r->away;
    if (cm <= size) r->away = 0;
    if (lies || came || felt) {
        r->on = 1;
        r->stay = 0;
    } else if (r->on) {
        if (r->moves.far < REACH_FEELS) r->stay += dt;
        r->on = r->stay <= REACH_STAY && cm <= size + REACH_LEAVE;
    }
}
static void at_the_hips(const D1Carry* s, const D1CarryConfig* c, Hand* h, float dt) {
    V3 b = h->hip;
    float hip = hip_down(c);
    // The primary's. Lower than an arm hangs only with the eyes on it.
    V3 d = sub(b, v3(c->hip_out, c->hip_lift - hip, c->hip_ahead));
    float cm = len(v3(d.x > 0 ? d.x * 0.7f : d.x, d.y, d.z < 0 ? d.z * 0.5f : d.z));
    if (b.y < c->hip_floor - hip && s->eyes_down < 0.5f) cm = 1000;
    reach_step(&h->weapon, h->placed, b, cm, cm, c->hip_size, s->eyes_down, dt);
    // The magazine's: halfway from where it hangs back to the joint, where the real grabs were.
    Rack r = rack_at(c);
    d = sub(b, v3(r.grip.x, r.grip.y, (r.grip.z - HIP_BACK) / 2));
    cm = len(v3(d.x < 0 ? d.x * 0.7f : d.x, d.y < 0 ? d.y * 0.7f : d.y, d.z < 0 ? d.z * 0.5f : d.z));
    float z0 = fminf(-HIP_BACK, r.grip.z), z1 = fmaxf(-HIP_BACK, r.grip.z);
    float seen = len(sub(b, v3(r.grip.x, r.grip.y, clampf(b.z, z0, z1))));
    reach_step(&h->magazine, h->placed, b, cm, seen, c->mag_size, s->eyes_down, dt);
}

// ---- Where a hand is ----
// Behind which shoulder it is, or would be: its own, unless it is well across, and back again well before the middle.
static int side_of(const D1Carry* s, const D1CarryConfig* c, int h, V3 b) {
    int own = h == s->home ? HOME : OFF;
    float over = own == HOME ? -b.x : b.x;
    return over > (s->hand[h].side == own ? c->across : c->across / 2) ? !own : own;
}
static void see(D1Carry* s, const D1CarryConfig* c, int h, V3 b) {
    Hand* a = &s->hand[h];
    a->side = side_of(s, c, h, b);
    a->at = b;
    a->outside = short_of(c, b, a->side);
}
static void there(Hand* a, const D1CarryConfig* c, float slack) {
    if (a->outside <= 0) {
        a->behind = 1;
        a->leaves = c->shoulder_keep;
    } else if (a->outside > a->leaves + slack) {
        a->behind = 0;
    }
}
static void follow(D1Carry* s, const D1CarryConfig* c, const D1CarryIn* in, int h, float dt) {
    Hand* a = &s->hand[h];
    const D1CarryHand* i = &in->hand[h];
    a->placed = i->placed;
    a->seen = i->placed && i->seen;
    a->on = i->on;
    a->unplaced = a->placed ? 0 : a->unplaced + dt;
    a->since_near += dt;
    if (a->placed) {
        a->grip = pose_in(&i->grip);
        a->aim = pose_in(&i->aim);
        a->raw = body_in(s, a->grip.p);
        a->ever |= a->seen;
        a->unseen = a->seen || !a->ever ? 0 : a->unseen + dt;  // a runtime that never says it sees them is left alone
        if (a->unseen <= HIP_GRACE) a->hip = a->raw;
    }
    int looked = a->placed && (a->seen || !a->ever);
    if (looked) {
        V3 was = a->at;
        int fresh = a->lost > 0;
        see(s, c, h, a->raw);
        if (!fresh && dt > 0) {
            float k = 1 - expf(-dt / SMOOTH);
            V3 v = mul(sub(a->at, was), 1 / dt);
            a->going = mix3(a->going, v, k);
            a->speed += (len(v) - a->speed) * k;
        } else if (fresh) {
            a->going = v3(0, 0, 0);
            a->speed = 0;
        }
        a->lost = 0;
        there(a, c, 0);
    } else {
        // Behind the shoulder a headset's cameras mostly do not see the controller. It counts as there when it was seen there, when the
        // guess gets there soon, or when it was last seen going there.
        if (a->lost == 0 && !a->behind && a->speed <= c->slow)
            for (float t = 0.05f; t <= HEADING + 0.01f; t += 0.05f) {
                V3 b = add(a->at, mul(a->going, t));
                int side = side_of(s, c, h, b);
                if (short_of(c, b, side) > -DEEP) continue;
                a->behind = 1;
                a->side = side;
                a->leaves = fmaxf(0, short_of(c, a->at, side)) + c->shoulder_keep;
                break;
            }
        a->going = v3(0, 0, 0);
        a->speed = 0;
        a->lost += dt > 0 ? dt : 1e-6f;
        if (a->placed && a->lost <= GUESS) {
            see(s, c, h, a->raw);
            there(a, c, SLIDE * a->lost);
        }
        if (a->lost > c->lost) a->behind = 0;
    }
    at_the_hips(s, c, a, dt);
    if (a->on) {
        int was = a->closed;
        a->closed = i->squeeze >= (was ? c->grip_off : c->grip_on);
        a->open_s = a->closed ? 0 : a->open_s + dt;
        a->pulled = !a->trigger && i->trigger >= 0.5f;
        a->trigger = i->trigger >= (a->trigger ? 0.3f : 0.5f);
    } else {
        a->trigger = a->pulled = 0;
    }
    a->since_trigger = a->trigger ? 0 : a->since_trigger + dt;
    a->went = fmaxf(a->went, len(sub(a->hip, a->from)));
}

// ---- The gun ----
static const D1CarryFeel* feel_of(const D1Carry* s, const D1CarryConfig* c) { return &c->kind[s->kind]; }
static float to_fore(const D1Carry* s, const D1CarryConfig* c, V3 p) {
    const D1CarryFeel* k = feel_of(s, c);
    if (!(k->fore1 > 0)) return 1e6f;
    V3 l = rot(qconj(s->at.q), sub(p, s->at.p));
    return len(v3(l.x, l.y - k->fore_up, l.z + clampf(-l.z, k->fore0, k->fore1)));
}
static P3 well_at(const D1Carry* s, const D1CarryConfig* c) {
    const D1CarryFeel* k = feel_of(s, c);
    V3 into = v3(0, 0.985f, -0.174f);  // up and a little ahead, 10 degrees [ours]
    return (P3){add(s->at.p, rot(s->at.q, v3(0, k->well_up, -k->well_ahead))), qmul(s->at.q, qfromto(v3(0, 0, -1), into))};
}
static V3 mouth_in(const D1CarryConfig* c, const Hand* h) { return add(h->grip.p, rot(h->grip.q, v3(0, 0, -c->mag_hold))); }

static void let_go(D1Carry* s, D1CarryOut* o, int h) {
    if (s->hand[h].owner == FORE || s->hand[h].owner == PASS) say(s, o, D1C_EV_ONE, h, s->slot, 0);
}
static void gun_step(D1Carry* s, const D1CarryConfig* c, D1CarryOut* o, float dt) {
    Hand *g = &s->hand[s->gun], *f = &s->hand[1 - s->gun];
    const D1CarryFeel* k = feel_of(s, c);
    Q4 aim = g->aim.q, want = aim;
    int two = f->owner == FORE || f->owner == PASS;
    if (f->owner == FORE) {
        V3 v = sub(f->grip.p, g->grip.p);
        float far = len(v);
        if (f->unplaced > FORE_LOST || !c->two) two = 0;
        else if (f->placed && g->placed) {
            // The barrel runs through both hands. Where the second one took it, it stays at first, and slides onto the fore-end's own line.
            V3 line = unit(v3(0, k->fore_up, -clampf(far, k->fore0, k->fore1)), v3(0, 0, -1));
            V3 ref = unit(mix3(s->fore_ref, line, smooth(s->hold)), line), to = unit(v, v3(0, 0, -1));
            Q4 d = qfromto(rot(aim, ref), to);
            if (far < 8 || far > k->fore1 + c->fore_lose || qangle(d, Q_ONE) > FORE_TURN) two = 0;
            else s->delta = d;
        }
        if (!two) {
            let_go(s, o, 1 - s->gun);
            f->owner = OURS;
        }
    } else if (f->owner == PASS && (f->unplaced > FORE_LOST || len(sub(f->grip.p, g->grip.p)) > c->pass_size + c->fore_lose / 2)) {
        let_go(s, o, 1 - s->gun);
        f->owner = OURS;
        two = 0;
    }
    s->hold = toward(s->hold, two ? 1.0f : 0.0f, share(dt, c->settle));
    if (s->hold <= 0) s->delta = Q_ONE;
    want = qmul(qmix(Q_ONE, s->delta, smooth(s->hold)), aim);

    // Steady while it is still, quick when it turns, and never far behind (Casiez, Roussel, Vogel: the One-Euro filter).
    if (g->placed) {
        if (!s->filtered) {
            s->q = want;
            s->turning = 0;
            s->filtered = 1;
        } else if (dt > 0) {
            float speed = qangle(want, s->raw_q) / dt;
            s->turning += (speed - s->turning) * (1 - expf(-2 * PI * 4 * dt));
            float light = 1 - 0.8f * k->heft, rest = mix(c->one_rest * light, c->two_rest, s->hold), rate = mix(c->one_rate * light, c->two_rate, s->hold);
            float leash = mix(c->one_leash * (1 + 2 * k->heft), c->two_leash, s->hold);
            s->q = qmix(s->q, want, 1 - expf(-2 * PI * (rest + rate * s->turning) * dt));
            float behind = qangle(s->q, want);
            if (behind > leash) s->q = qmix(want, s->q, leash / behind);
        }
        s->raw_q = want;
        s->at.p = g->grip.p;
    }
    // A heavy gun in one hand wanders. Slow waves that never repeat, the same for the same time.
    float a = k->sway_one * c->sway * (1 - s->hold) * DEG, t = s->clock * 2 * PI;
    Q4 wander = qmul(qturn(v3(0, 1, 0), a * (sinf(t * 0.23f) + 0.5f * sinf(t * 0.61f + 1)) / 1.5f),
                     qturn(v3(1, 0, 0), a * (sinf(t * 0.31f + 2) + 0.5f * sinf(t * 0.53f)) / 1.5f));
    s->at.q = qnorm(qmul(s->q, wander));

    o->two = two;
    o->hold = smooth(s->hold);
    o->kick = mix(k->kick_one, k->kick_two, o->hold) * c->kick;
    if (f->owner == FORE) {
        float far = clampf(len(sub(f->grip.p, g->grip.p)), k->fore0, k->fore1);
        f->off = sub(add(s->at.p, rot(s->at.q, v3(0, k->fore_up, -far))), f->grip.p);
        f->off_k = 1;
    }
}
static void sights_step(D1Carry* s, const D1CarryConfig* c, const D1CarryIn* in, D1CarryOut* o, P3 head, float dt) {
    const D1CarryFeel* k = feel_of(s, c);
    int may = c->sights && s->slot >= 0 && s->kind != D1C_SWORD && s->hand[s->gun].placed && s->stage == D1C_MAG_NONE && s->want < 0;
    V3 barrel = rot(s->at.q, v3(0, 0, -1)), sight = add(s->at.p, rot(s->at.q, v3(0, k->sight_up, -k->sight_ahead)));
    float turn = acosf(clampf(dot(barrel, rot(head.q, v3(0, 0, -1))), -1, 1)) / DEG, best = 1e6f, off[2];
    int eye = s->eye;
    for (int e = 0; e < 2; e++) {
        V3 l = rot(qconj(s->at.q), sub(mul(v3(in->eye[e].pos[0], in->eye[e].pos[1], in->eye[e].pos[2]), 100), sight));
        off[e] = l.z >= -5 && l.z <= c->sight_far + (s->sights ? 10 : 0) ? sqrtf(l.x * l.x + l.y * l.y) : 1e6f;
        // The eye that has it keeps it unless the other is clearly nearer.
        float cm = off[e] - (s->sights && e == s->eye ? 2 : 0);
        if (cm < best) best = cm, eye = e;
    }
    int ok = may && off[eye] <= (s->sights ? c->sight_out : c->sight_in) && turn <= (s->sights ? c->sight_turn_out : c->sight_turn_in);
    if (ok) s->eye = eye;
    s->sight_s = ok != s->sights ? s->sight_s + dt : 0;
    if (ok != s->sights && (!may || s->sight_s >= (ok ? c->sight_time_in : c->sight_time_out))) {
        s->sights = ok;
        s->sight_s = 0;
        say(s, o, ok ? D1C_EV_SIGHTS_UP : D1C_EV_SIGHTS_DOWN, s->gun, s->slot, 0);
    }
    s->sight = toward(s->sight, s->sights ? 1.0f : 0.0f, share(dt, 0.12f));
    o->sights = s->sights;
    o->eye = s->eye;
    o->sight = smooth(s->sight);
    if (s->sights) o->press |= D1C_PAD_L2;
}

// ---- Swap: the game is asked until it has the weapon in the hands ----
static void swap_begin(D1Carry* s, D1CarryOut* o, int slot, int hand) {
    s->want = slot;
    s->want_hand = hand;
    s->want_s = s->press_s = 0;
    s->ask_s = 1e6f;
    s->pressing = s->tries = 0;
    say(s, o, D1C_EV_ASKED, hand, slot, 0);
}
static void take_over(D1Carry* s, int hand) {
    if (hand == s->gun) return;
    s->gun = hand;
    s->filtered = 0;
    s->hold = 0;
    s->delta = Q_ONE;
}
static void swap_step(D1Carry* s, const D1CarryConfig* c, const D1CarryGame* g, D1CarryOut* o, float dt) {
    if (s->want < 0) return;
    s->want_s += dt;
    s->ask_s += dt;
    if (g->known && g->slot == s->want) {
        take_over(s, s->want_hand);
        say(s, o, D1C_EV_DRAWN, s->want_hand, s->want, 0);
        s->want = -1;
        return;
    }
    if (s->want_s > c->swap_wait) {
        say(s, o, D1C_EV_REFUSED, s->want_hand, s->want, 0);
        s->want = -1;
        return;
    }
    if (!g->known) {  // between two weapons nothing can be read: whatever is asked for now would be asked for twice
        s->ask_s = 0;
        if (s->pressing && (s->press_s += dt) >= c->tap_press) s->pressing = 0;
        if (s->pressing) o->press |= D1C_PAD_TRIANGLE;
        return;
    }
    // Triangle goes by what was asked for last, not by what is in the hands yet (0x743DF0): so do we.
    int now = g->next >= 0 ? g->next : g->slot, heavy = s->want == D1C_HEAVY;
    if (g->direct) {
        if (now != s->want && s->ask_s >= c->ask_again) {
            o->ask |= heavy ? D1C_ASK_HEAVY : D1C_ASK_SWAP;
            s->ask_s = 0;
        }
        return;
    }
    // The pad's own button: a tap, or held until the game has seen it for a long one. Up again for as long before the next.
    if (s->pressing) {
        s->press_s += dt;
        if (now == s->want ? s->press_s >= c->tap_press : s->press_s >= (heavy ? c->heavy_press : c->tap_press)) s->pressing = 0, s->ask_s = 0;
    } else if (now != s->want && s->ask_s >= c->ask_again) {
        s->pressing = 1;
        s->press_s = 0;
    }
    if (s->pressing) o->press |= D1C_PAD_TRIANGLE;
}

// ---- Load: the game's own reload, once the magazine is in ----
static void load_begin(D1Carry* s, const D1CarryGame* g) {
    s->load = LOAD_ASK;
    s->load_mag = g->mag;
    s->load_s = s->load_try = 0;
    s->load_tries = s->load_seen = 0;
}
static void load_step(D1Carry* s, const D1CarryConfig* c, const D1CarryGame* g, D1CarryOut* o, float dt) {
    s->no_hold = fmaxf(0, s->no_hold - dt);
    if (s->load == LOAD_NONE) return;
    s->load_s += dt;
    if (!s->load_seen && g->mag > s->load_mag) {
        s->load_seen = 1;
        say(s, o, D1C_EV_LOADED, s->gun, s->slot, 0);
    }
    if (s->load == LOAD_ASK) {
        if (g->phase || s->load_seen) {
            s->load = LOAD_RUN;
            s->load_s = 0;
            say(s, o, D1C_EV_LOADING, s->gun, s->slot, 0);
            return;
        }
        float press = g->direct ? c->reload_press : c->tap_press;
        s->load_try += dt;
        if (s->load_try < press) {
            if (g->direct) o->ask |= D1C_ASK_RELOAD;
            else o->press |= D1C_PAD_SQUARE;
        } else if (s->load_try >= press + c->ask_again) {
            s->load_try = 0;
            if (++s->load_tries >= (int)c->reload_tries) {
                s->load = LOAD_NONE;
                s->no_hold = GIVE_UP;
                say(s, o, D1C_EV_NOT_LOADED, s->gun, s->slot, 0);
            }
        }
        return;
    }
    if (!g->phase || s->load_s > LOAD_MOST) s->load = LOAD_NONE;
}

// ---- The magazine ----
static void slam_reset(D1Carry* s) { s->have_step = s->steps = 0; s->slam_along = s->slam_total = 0; }
// How fast the magazine in the hand comes to its well, over the last SLAM_OVER, in the well's own frame: a gun brought down onto the
// magazine counts as well.
static void slam_step(D1Carry* s, int seen, V3 at, float dt) {
    if (!seen || dt >= LONG_STEP) { slam_reset(s); return; }
    if (dt <= 0) return;
    if (!s->have_step) { s->step_at = at; s->have_step = 1; return; }
    memmove(s->step + 1, s->step, sizeof s->step - sizeof *s->step);
    memmove(s->step_dt + 1, s->step_dt, sizeof s->step_dt - sizeof *s->step_dt);
    s->step[0] = sub(at, s->step_at);
    s->step_dt[0] = dt;
    s->step_at = at;
    if (s->steps < 16) s->steps++;
    V3 way = {0, 0, 0};
    float time = 0, most = 0;
    int used = 0;
    while (used < s->steps && time < SLAM_OVER) {
        way = add(way, s->step[used]);
        time += s->step_dt[used];
        most = fmaxf(most, len(s->step[used++]));
    }
    float cm = len(way);
    s->slam_along = s->slam_total = 0;
    if (time < SLAM_LEAST || cm > HAND_MOST * time || (used >= 2 && most > ONE_STEP * cm)) return;
    s->slam_along = -way.z / time;
    s->slam_total = cm / time;
}
static P3 rack_out(const D1Carry* s, const D1CarryConfig* c) {
    Rack r = rack_at(c);
    V3 into = dir_out(s, r.into);
    return (P3){body_out(s, r.mouth), qlook(into, dir_out(s, v3(0, 0, 1)))};
}
static void mag_begin(D1Carry* s, const D1CarryConfig* c, const D1CarryGame* g, D1CarryOut* o, int hand, int own) {
    s->stage = own ? D1C_MAG_SEATING : D1C_MAG_HAND;
    s->mag_hand = hand;
    s->own = own;
    s->was_dry = g->mag == 0;
    s->held = s->blend = s->seating = s->slam = s->from_rack = s->home_s = s->loose = s->quick_s = 0;
    s->going_in = s->pushed_in = 0;
    s->most = s->quick_down;
    s->line = -QUICK_UNDER;
    s->rack_from = rack_out(s, c);
    slam_reset(s);
    say(s, o, D1C_EV_TAKEN, hand, s->slot, 0);
}
static void mag_drop(D1Carry* s, D1CarryOut* o, int event) {
    s->stage = D1C_MAG_NONE;
    if (event) say(s, o, event, s->mag_hand, s->slot, 0);
}
static void seated(D1Carry* s, const D1CarryGame* g, D1CarryOut* o) {
    int slammed = !s->own && s->slam > 0;
    s->stage = D1C_MAG_NONE;
    say(s, o, slammed ? D1C_EV_SLAMMED : D1C_EV_SEATED, s->mag_hand, s->slot, clampf((slammed ? s->slam : s->push) / 300, 0, 1));
    load_begin(s, g);
}
// The gun itself comes down onto the magazine at the hip. By its well, as a hand is judged; a gun that only lies there asks for nothing.
static float quick_cm(const D1Carry* s, const D1CarryConfig* c) {
    Rack r = rack_at(c);
    V3 d = sub(body_in(s, well_at(s, c).p), r.mouth);
    return len(sub(d, mul(r.into, clampf(dot(d, r.into), -RACK_TALL, 0))));
}
static int quick_asks(const D1Carry* s, const D1CarryConfig* c, float cm) {
    const Hand* g = &s->hand[s->gun];
    float looks = s->eyes_down, moved = QUICK_MOVED * (1 - (1 - QUICK_SEEN) * looks);
    return (looks >= 0.5f && cm <= QUICK_NEAR) || (g->weapon.moves.far >= moved && cm <= c->quick_reach);
}
static void mag_step(D1Carry* s, const D1CarryConfig* c, const D1CarryGame* g, D1CarryOut* o, float dt) {
    Hand* gun = &s->hand[s->gun];
    // The gun's way down, toward the hip along the magazine, since it was last highest; leaking, so that a gun that sinks pushes nothing.
    int running = s->stage == D1C_MAG_SEATING && s->own;
    if (gun->placed) {
        float down = -dot(gun->hip, rack_at(c).into);
        s->quick_from = fminf(s->quick_from + (running ? 0 : QUICK_LEAK * dt), down);
        s->quick_down = down - s->quick_from;
    }
    s->from_rack = fminf(1, s->from_rack + dt / FROM_RACK);
    if (s->stage == D1C_MAG_NONE) {
        if (c->quick && s->dry && s->wants && gun->placed && !gun->behind && !c->quick_grip && s->quick_down >= fmaxf(c->quick_push, c->quick_bare) &&
            quick_cm(s, c) <= c->quick_reach)
            mag_begin(s, c, g, o, s->gun, 1);
        return;
    }
    Hand* h = &s->hand[s->mag_hand];
    if (!s->by_hand || g->phase || g->mag >= g->size || (s->was_dry && g->mag > 0)) return mag_drop(s, o, D1C_EV_DROPPED);  // it is not wanted any more
    if (s->own) {
        s->quick_s += dt;
        if (!s->going_in) {
            s->most = fmaxf(s->most, s->quick_down);
            int pushed = s->most >= c->quick_push;
            s->loose = !c->quick_grip || h->closed || pushed ? 0 : s->loose + dt;
            if (s->loose > QUICK_LET_GO) return mag_drop(s, o, D1C_EV_MAGNET_OFF);
            s->going_in = s->quick_s >= QUICK_JUMP && (pushed || s->quick_s >= QUICK_JUMP + c->quick_wait);
            s->pushed_in = s->going_in && pushed;
            if (!s->going_in) return;
        }
        s->home_s += dt / QUICK_HOME;
        s->line = -QUICK_UNDER * (1 - fminf(s->home_s, 1) * fminf(s->home_s, 1));
        s->push = s->pushed_in ? 120.0f : 40.0f;
        if (s->home_s >= 1) seated(s, g, o);
        return;
    }
    P3 well = well_at(s, c);
    V3 p = rot(qconj(well.q), sub(mouth_in(c, h), well.p));  // in the well's frame: -z the way in
    float along = -p.z, over = along - clampf(along, -c->span, 0), cm = sqrtf(p.x * p.x + p.y * p.y + over * over);
    int seen = h->placed && gun->placed;
    slam_step(s, seen, p, dt);
    o->well = clampf(1 - (cm - c->reach) / 25, 0, 1);
    s->held += dt;
    if (s->stage == D1C_MAG_HAND) {
        if (h->unplaced > HAND_HOLD) return mag_drop(s, o, D1C_EV_DROPPED);
        if (seen && s->held >= HOLD_TAKE && cm <= c->reach) {
            s->stage = D1C_MAG_MAGNET;
            s->line = clampf(along, -fmaxf(c->span, RUN_UP), -RUN_UP);
            s->along = along;
            s->seating = s->push = 0;
            say(s, o, D1C_EV_MAGNET_ON, s->mag_hand, s->slot, 0);
        } else if (h->owner != MAGAZINE) {
            mag_drop(s, o, D1C_EV_DROPPED);
        }
        return;
    }
    if (seen) s->push = fmaxf(s->push, s->slam_along);
    if (c->slam > 0 && s->slam_along >= c->slam && s->slam_along >= SLAM_SHARE * s->slam_total) s->slam = fmaxf(s->slam, s->slam_along);
    if (s->stage == D1C_MAG_MAGNET) {
        if (h->placed && h->owner == MAGAZINE && cm > c->reach + c->leave) {
            s->stage = D1C_MAG_HAND;
            s->held = 0;
            say(s, o, D1C_EV_MAGNET_OFF, s->mag_hand, s->slot, 0);
            return;
        }
        s->along = along;
        s->line = fminf(fmaxf(s->line, along), -RUN_UP);
        float rate = c->settle > 0 ? 1 / c->settle : 1e6f;
        if (s->slam > 0) rate = fmaxf(rate, s->slam / fmaxf(-along, RUN_UP));  // a slam does not wait
        s->blend = fminf(1, s->blend + dt * rate);
        if (s->blend >= 1) {
            s->stage = D1C_MAG_SEATING;  // from here on it goes in: now the old one drops, and not before
            if (g->mag > 0) say(s, o, D1C_EV_OUT, s->gun, s->slot, 0);
        }
        return;
    }
    // On the line: it goes in whatever the hand does. One still on its way may yet slam it in: the magnet leaves it that long.
    s->seating += dt;
    float push = seen && dt > 0 ? clampf((along - s->along) / dt, 0, PUSH_MOST) : 0, near = 1 - clampf(-s->line / fmaxf(c->span, RUN_UP), 0, 1);
    s->along = along;
    int yet = c->slam > 0 && s->slam <= 0 && s->seating <= c->slam_wait && s->slam_total > STILL;
    float pull = yet ? 0 : c->pull_in * (1 + NEARER * near * near);
    s->line += fmaxf(fmaxf(pull, push), s->slam) * dt;
    if (s->line >= 0 || s->seating >= SEAT_MOST) seated(s, g, o);
}

// ---- Whose squeeze is it ----
static int hangs(const D1Carry* s, const D1CarryGame* g, int slot) { return g->has[slot] && g->slot != slot && s->slot >= 0 && s->slot <= D1C_HEAVY; }
static int plan(D1Carry* s, const D1CarryConfig* c, const D1CarryGame* g, D1CarryOut* o, int h, int telling) {
    Hand *a = &s->hand[h], *gun = &s->hand[s->gun];
    int home = h == s->home, has_gun = h == s->gun;
    int may = c->holsters && s->usable && s->want < 0 && s->stage == D1C_MAG_NONE;
    int firing = gun->since_trigger < c->guard && !s->dry, fast = a->speed > c->slow;
    if (a->behind) {
        a->slot = a->side == HOME ? D1C_SPECIAL : D1C_HEAVY;
        if (!may || !hangs(s, g, a->slot) || !(home || has_gun || (c->draw_other && a->side == OFF))) return FREE;
        if (firing || fast) {
            if (telling) explain(o, h, firing ? "that gun is firing, or just did: the game's" : "the hand swings past: the game's");
            return FREE;
        }
        return HOLSTER;
    }
    if (home && may && a->weapon.on && !fast && !firing && hangs(s, g, D1C_PRIMARY)) {
        a->slot = D1C_PRIMARY;
        return HOLSTER;
    }
    // A gun with rounds left wants one nearly all the time. An arm that hangs at the hip would then hardly ever throw a grenade: so that
    // takes the eyes as well.
    int mag = s->dry ? s->wants || g->reserve == 0 : s->wants && (c->top_up >= 2 || s->eyes_down >= 0.5f);
    if (!has_gun && a->magazine.on && !fast && s->stage == D1C_MAG_NONE && mag) return MAGAZINE;
    if (has_gun && c->quick && c->quick_grip && s->dry && s->wants && s->stage == D1C_MAG_NONE && quick_asks(s, c, quick_cm(s, c))) return MAGAZINE;
    if (!a->placed || !gun->placed || s->slot < 0 || (s->stage != D1C_MAG_NONE && s->mag_hand == h)) return FREE;
    if (!has_gun) {
        float grip = len(sub(a->grip.p, gun->grip.p)), fore = to_fore(s, c, a->grip.p);
        if (grip <= c->pass_size && grip <= fore && (c->handover || c->two)) return PASS;
        if (c->two && fore <= c->fore_size) return FORE;
    } else if (c->handover) {
        const Hand* other = &s->hand[1 - h];
        if (other->owner == PASS && other->held >= c->pass_time && len(sub(a->grip.p, other->grip.p)) <= c->pass_size * 1.5f) return GIVE;
    }
    return FREE;
}
static void hold_fore(D1Carry* s, D1CarryOut* o, int h) {
    s->hand[h].owner = FORE;
    s->fore_ref = unit(rot(qconj(s->hand[s->gun].aim.q), sub(s->hand[h].grip.p, s->hand[s->gun].grip.p)), v3(0, 0, -1));
    say(s, o, D1C_EV_TWO, h, s->slot, 0);
}
static void take_magazine(D1Carry* s, const D1CarryConfig* c, const D1CarryGame* g, D1CarryOut* o, int h) {
    Hand* a = &s->hand[h];
    a->owner = MAGAZINE;
    a->maybe = s->eyes_down < 0.5f;
    a->from = a->hip;
    a->went = 0;
    if (s->wants) mag_begin(s, c, g, o, h, h == s->gun);
    else say(s, o, D1C_EV_NOTHING_LEFT, h, s->slot, 0);
}
static void squeeze(D1Carry* s, const D1CarryConfig* c, const D1CarryGame* g, D1CarryOut* o, int h, float dt) {
    Hand* a = &s->hand[h];
    int was = a->armed;
    a->give = fmaxf(0, a->give - dt);
    if (!a->on) { a->armed = FREE; return; }  // asleep or out of range: nothing begins and nothing ends
    if (!a->closed) {
        if (a->owner != FREE && a->owner != GAME && a->owner != HOLSTER && a->open_s < GRIP_GRACE) return;
        if (a->owner == MAGAZINE && a->maybe && a->held <= c->tap && a->went <= TAP_MOVES) {
            // It closed and opened on the spot, the eyes ahead: that was the game's. It gets it now, as long as it was.
            a->give = fmaxf(a->held, PRESS_LEAST);
            if (s->stage != D1C_MAG_NONE && s->mag_hand == h) mag_drop(s, o, D1C_EV_NONE);
            explain(o, h, "it opened again at once where it was, the eyes ahead: not for the magazine; the game gets it now");
        } else if (a->owner == GIVE && s->hand[1 - h].owner == PASS) {
            take_over(s, 1 - h);
            s->hand[1 - h].owner = OURS;
            say(s, o, D1C_EV_HANDED, s->gun, s->slot, 0);
        } else {
            let_go(s, o, h);
        }
        a->owner = FREE;
        a->held = 0;
        a->armed = plan(s, c, g, o, h, 0);
        if (a->armed != was && a->since_near >= NEAR_AGAIN && (a->armed == HOLSTER || (a->armed == MAGAZINE && s->wants))) {
            a->since_near = 0;
            say(s, o, a->armed == HOLSTER ? D1C_EV_REACH : D1C_EV_HIP, h, a->armed == HOLSTER ? a->slot : s->slot, 0);
        }
        return;
    }
    if (a->owner != FREE) {
        a->held += dt;
        // Closed a little too soon on its way to the magazine, with the eyes on it.
        if (a->owner == GAME && a->held <= c->early && h != s->gun && s->wants && a->magazine.on && s->eyes_down >= 0.5f && s->stage == D1C_MAG_NONE)
            take_magazine(s, c, g, o, h);
        // A hand that just loaded the gun and is still closed holds it when it comes to the fore-end.
        else if (a->owner == MAGAZINE && s->stage == D1C_MAG_NONE && s->load != LOAD_NONE && h != s->gun && c->two && a->placed && to_fore(s, c, a->grip.p) <= c->fore_size)
            hold_fore(s, o, h);
        return;
    }
    a->held = 0;
    a->armed = FREE;
    if (was != FREE) was = plan(s, c, g, o, h, 0);  // still so
    switch (was) {
        case HOLSTER:
            a->owner = HOLSTER;
            swap_begin(s, o, a->slot, h);
            break;
        case MAGAZINE: take_magazine(s, c, g, o, h); break;
        case FORE: hold_fore(s, o, h); break;
        case PASS:
            a->owner = PASS;
            say(s, o, D1C_EV_TWO, h, s->slot, 0);
            break;
        case GIVE: a->owner = GIVE; break;
        default:
            a->owner = GAME;
            plan(s, c, g, o, h, 1);
            if (!o->why && s->usable && c->holsters) {
                if (!a->behind && a->outside <= SHORT_OF && hangs(s, g, a->side == HOME ? D1C_SPECIAL : D1C_HEAVY)) explain(o, h, "just short of the holster: the game's");
                else if (h != s->gun && s->wants && !a->magazine.on && a->magazine.cm <= c->mag_size) explain(o, h, "a hand that lies at the magazine, the eyes elsewhere: the game's");
                else if (h == s->home && hangs(s, g, D1C_PRIMARY) && !a->weapon.on && a->weapon.cm <= c->hip_size) explain(o, h, "a hand that lies at the hip, the eyes elsewhere: the game's");
            }
            break;
    }
}
static int ours(int owner) { return owner != FREE && owner != GAME; }

// ---- One step ----
D1Carry* d1_carry_new(void) { return calloc(1, sizeof(D1Carry)); }
void d1_carry_free(D1Carry* s) { free(s); }

static void hand_rests(Hand* a) {
    memset(&a->weapon, 0, sizeof a->weapon);
    memset(&a->magazine, 0, sizeof a->magazine);
    a->weapon.cm = a->magazine.cm = 1e6f;
    a->behind = a->armed = a->maybe = 0;
    a->lost = 1e6f;
    a->speed = a->give = 0;
    a->since_near = a->since_trigger = 1e6f;
    a->outside = 1e6f;
}
static void forget(D1Carry* s, int home) {
    for (int h = 0; h < 2; h++) {
        int owner = s->hand[h].owner, closed = s->hand[h].closed;
        memset(&s->hand[h], 0, sizeof s->hand[h]);
        hand_rests(&s->hand[h]);
        s->hand[h].closed = closed;
        s->hand[h].owner = !closed ? FREE : ours(owner) ? OURS : GAME;
        s->hand[h].grip.q = s->hand[h].aim.q = Q_ONE;
        s->hand[h].side = h == home ? HOME : OFF;
    }
    s->home = s->gun = home;
    s->want = s->slot = -1;
    s->mag = 0;
    s->weapon = 0;
    s->stage = s->load = 0;
    s->filtered = s->sights = 0;
    s->hold = s->sight = s->no_hold = s->dry_s = 0;
    s->delta = Q_ONE;
    s->rack_show = 0;
}
static void weapon_step(D1Carry* s, const D1CarryConfig* c, const D1CarryGame* g, D1CarryOut* o, float dt) {
    int slot = g->known ? g->slot : -1;
    int same = slot == s->slot && g->weapon == s->weapon;
    s->kind = d1_carry_guess(g);
    if (!g->known) s->kind = D1C_UNKNOWN;
    s->usable = slot >= D1C_PRIMARY && slot <= D1C_HEAVY;
    s->by_hand = s->usable && c->reload && g->size > 0 && c->kind[s->kind].feed != D1C_FEED_NONE;
    int dry = s->by_hand && g->mag == 0;
    if (!same) {
        if (s->stage != D1C_MAG_NONE) mag_drop(s, o, D1C_EV_DROPPED);
        s->load = LOAD_NONE;
        s->no_hold = s->dry_s = 0;
    } else if (dry && s->mag > 0 && !g->phase) {
        s->slot = slot;
        say(s, o, D1C_EV_EMPTY, s->gun, slot, 0);
    }
    s->slot = slot;
    s->weapon = g->weapon;
    s->mag = g->mag;
    s->dry = dry;
    s->dry_s = dry && !g->phase && s->stage == D1C_MAG_NONE && s->load == LOAD_NONE ? s->dry_s + dt : 0;
    s->wants = s->by_hand && g->reserve != 0 && !g->phase && s->load == LOAD_NONE && s->want < 0 && (dry || (c->top_up && g->mag < g->size));
}

static void hints(D1Carry* s, const D1CarryConfig* c, const D1CarryGame* g, D1CarryOut* o, float dt) {
    float hip = hip_down(c);
    for (int i = 0; i < 3; i++) {
        float side = i == D1C_HEAVY ? -1.0f : 1.0f;
        V3 at = i == D1C_PRIMARY ? v3(c->hip_out, c->hip_lift - hip, c->hip_ahead) : v3(side * c->shoulder_out, c->shoulder_up, -c->shoulder_back);
        o->holster[i].at = pose_out((P3){body_out(s, at), qlook(v3(0, -1, 0), dir_out(s, v3(0, 0, i == D1C_PRIMARY ? 1.0f : -1.0f)))});
        o->holster[i].has = s->usable && hangs(s, g, i) && c->holsters;
        float near = 0;
        for (int h = 0; h < 2 && o->holster[i].has; h++) {
            const Hand* a = &s->hand[h];
            if (i == D1C_PRIMARY ? h != s->home : a->side != (i == D1C_SPECIAL ? HOME : OFF)) continue;
            if (a->armed == HOLSTER && a->slot == i) near = 1;
            else near = fmaxf(near, clampf(1 - (i == D1C_PRIMARY ? a->weapon.cm - c->hip_size : a->outside) / 15, 0, 0.8f));
        }
        o->holster[i].glow = near;
    }
    // The magazine at the hip: while the gun wants one badly it glows and pulses, steady and brighter when a hand is near.
    float near = 0;
    for (int h = 0; h < 2; h++)
        if (h != s->gun && s->hand[h].placed) near = fmaxf(near, clampf((38 - len(sub(s->hand[h].hip, rack_at(c).grip))) / 18, 0, 1));
    if (s->dry && c->quick) near = fmaxf(near, clampf((38 - quick_cm(s, c)) / 18, 0, 1));
    int show = s->wants && s->stage == D1C_MAG_NONE && (s->dry || near > 0);
    float wave = 0.57f + 0.15f * sinf(s->clock * 2 * PI / RACK_PULSE);
    s->rack_show = toward(s->rack_show, show ? 1.0f : 0.0f, dt / 0.25f);
    if (s->stage != D1C_MAG_NONE) s->rack_show = 0;  // it is gone from there
    s->rack_glow = toward(s->rack_glow, show ? mix(s->dry ? wave : 0.2f, 1, near) : 0, dt / 0.25f);
    o->rack.at = pose_out(rack_out(s, c));
    o->rack.show = s->rack_show;
    o->rack.glow = s->rack_glow;
}
static void magazine_out(D1Carry* s, const D1CarryConfig* c, D1CarryOut* o) {
    o->mag.stage = s->stage;
    o->mag.hand = s->mag_hand;
    o->mag.own = s->own;
    if (s->stage == D1C_MAG_NONE) return;
    Hand* h = &s->hand[s->mag_hand];
    P3 well = well_at(s, c), line = {add(well.p, rot(well.q, v3(0, 0, -s->line))), well.q}, held = {mouth_in(c, h), h->grip.q}, at;
    if (s->own) {
        at = pmix(rack_out(s, c), line, smooth(s->quick_s / QUICK_JUMP));
    } else {
        at = pmix(s->rack_from, held, smooth(s->from_rack));
        float k = s->stage == D1C_MAG_SEATING ? 1 : s->stage == D1C_MAG_MAGNET ? smooth(s->blend) : 0;
        if (k > 0) {
            at = pmix(at, line, k);
            // The hand goes along with it.
            h->off = mul(sub(sub(line.p, rot(h->grip.q, v3(0, 0, -c->mag_hold))), h->grip.p), k);
            h->off_k = 1;
        }
    }
    o->mag.at = pose_out(at);
}

void d1_carry_step(D1Carry* s, const D1CarryConfig* c, const D1CarryIn* in, D1CarryOut* o) {
    memset(o, 0, sizeof *o);
    double since = s->begun ? in->time - s->time : 0;
    float raw = since > 0 && since < 1e6 ? (float)since : 0, dt = fminf(raw, LONG_STEP);
    int home = in->gun == D1C_LEFT ? D1C_LEFT : D1C_RIGHT, gap = !s->begun || in->mode != s->mode || raw > BREAK;
    if (!s->begun || home != s->home) forget(s, home), gap = 1;
    s->begun = 1;
    s->time = in->time;
    s->mode = in->mode;
    s->clock = fmodf(s->clock + dt, 3600);
    if (gap)
        for (int h = 0; h < 2; h++) hand_rests(&s->hand[h]);
    P3 eye[2] = {pose_in(&in->eye[0]), pose_in(&in->eye[1])}, head = pmix(eye[0], eye[1], 0.5f);
    body_step(s, head, dt);
    const D1CarryGame* g = &in->game;

    if (in->mode == D1C_AWAY || !c->on) {
        s->away += raw;
        if (s->away >= AWAY_KEEP || !c->on) forget(s, home);
        s->stage = s->load = 0;
        s->want = -1;
        s->sights = s->filtered = 0;
    } else {
        s->away = 0;
    }
    int play = in->mode == D1C_PLAY && c->on;
    for (int h = 0; h < 2; h++) {
        if (play) {
            follow(s, c, in, h, dt);
            continue;
        }
        // The menu's or the cutscene's squeezes are theirs, but for one that was ours before and is still closed.
        Hand* a = &s->hand[h];
        const D1CarryHand* i = &in->hand[h];
        a->placed = i->placed;
        if (i->placed) a->grip = pose_in(&i->grip), a->aim = pose_in(&i->aim);
        if (i->on) a->closed = i->squeeze >= (a->closed ? c->grip_off : c->grip_on);
        if (!a->closed) {
            let_go(s, o, h);
            a->owner = FREE;
        }
        a->pulses = 0;
    }
    if (play) {
        weapon_step(s, c, g, o, dt);
        if (s->dry && !g->phase && s->load == LOAD_NONE && s->hand[s->gun].pulled) say(s, o, D1C_EV_DRY, s->gun, s->slot, 0);
        swap_step(s, c, g, o, dt);
        if (!s->filtered && s->hand[s->gun].placed) s->at = (P3){s->hand[s->gun].grip.p, s->hand[s->gun].aim.q};
        int first = s->gun;  // it may change hands in between
        squeeze(s, c, g, o, first, dt);
        squeeze(s, c, g, o, 1 - first, dt);
        gun_step(s, c, o, dt);
        mag_step(s, c, g, o, dt);
        load_step(s, c, g, o, dt);
        sights_step(s, c, in, o, head, dt);
        hints(s, c, g, o, dt);
        magazine_out(s, c, o);

        // An empty gun that is loaded by hand: its trigger clicks, and the game does not load it by itself. Not while a hand is lost:
        // then the game may, for there is nobody who could.
        int hands = s->hand[0].on && s->hand[1].on && s->hand[0].unplaced < 1 && s->hand[1].unplaced < 1;
        int mine = s->by_hand && c->hold_auto && g->holds && hands && s->no_hold <= 0 && !(c->patience > 0 && s->dry_s > c->patience);
        o->hold_reload = mine;
        if (s->dry && mine && !g->phase && g->reserve != 0) o->take_trigger[s->gun] = 1;
    }

    // The hands as they are to be drawn
    for (int h = 0; h < 2; h++) {
        Hand* a = &s->hand[h];
        P3 at = a->grip;
        if (a->off_k > 0) {
            at.p = add(at.p, mul(a->off, smooth(a->off_k)));
            a->off_k = fmaxf(0, a->off_k - share(dt, c->back));
        }
        o->hand[h] = pose_out(at);
        o->take_grip[h] = (u8)(a->give <= 0 && (ours(a->owner) || (play && a->armed != FREE)));
        o->give_grip[h] = a->give > 0;
        o->body[h][0] = a->raw.x, o->body[h][1] = a->raw.y, o->body[h][2] = a->raw.z;
        buzz(a, c->haptics, dt, &o->buzz[h].strength, &o->buzz[h].seconds, &o->buzz[h].hz);
    }
    if (!play && s->hand[s->gun].placed) s->at = (P3){s->hand[s->gun].grip.p, s->hand[s->gun].aim.q};
    o->gun = s->gun;
    o->at = pose_out(s->at);
    o->kind = s->kind;
    o->weapon = s->weapon;
    o->eyes_down = s->eyes_down;
    if (!play) {
        o->kick = 1;
        o->rack.at = o->holster[0].at = o->holster[1].at = o->holster[2].at = o->mag.at = (D1VrPose){{0, 0, 0}, {0, 0, 0, 1}};
    }
}

void d1_carry_pad(const D1CarryIn* in, const D1CarryOut* o, float* l1, float* r1, float* l2, float* r2) {
    float squeezed[2], pulled[2];
    for (int h = 0; h < 2; h++) {
        const D1CarryHand* i = &in->hand[h];
        squeezed[h] = o->give_grip[h] ? 1.0f : o->take_grip[h] || !i->on ? 0.0f : i->squeeze;
        pulled[h] = o->take_trigger[h] || !i->on ? 0.0f : i->trigger;
    }
    *r1 = squeezed[o->gun];
    *l1 = squeezed[1 - o->gun];
    *r2 = pulled[o->gun];
    *l2 = o->sights ? 1.0f : pulled[1 - o->gun];
}

// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: head tracking and stereo for D1_VR=2.
//
// How the two eyes are made. The game draws one view a frame, so the eyes take turns: a left frame, then a right one,
// each drawn by the game itself from that eye's own place, with its own culling, shadows and weapon. Two things keep
// a pair from tearing apart:
//   - one head pose, sampled at the left frame, serves both;
//   - the game's clock is held at the start of the right frame, so both show the same instant. The time is not lost: the
//     next left frame gets it. That needs interpolation (d1interp.c), which draws frames between the simulation's ticks.
// The headset is only given whole pairs (d1xr.c), with the pose they were drawn for.
//
// D1_VR=3 needs neither: every frame is a pair. The game draws once, from the middle of the head, and the renderer makes
// both eyes' pictures of the same draws (eyes.h, draw.c).
//
// Head and aim. The aim follows the head: the head's turn goes into the game's own look input (d1mouse.c), so the game's
// camera, its crosshair and what is sent to the server agree. The picture doesn't wait for that. It is drawn from
// where the head is now:
//     drawn yaw = (game yaw - head yaw the aim has followed) + head yaw now
// The bracket is where the stick has turned the body, and recoil. Pitch and roll are the head's alone, so nothing but the
// player's own neck tilts the horizon. The aim's pitch settles back to the head's after recoil.
//
// A game unit is a metre: a Guardian's eyes are 1.6 above the ground and it walks 5.1 a second.
//
// The gun. With a controller in the hand the aim is the hand's (d1vrgun.c): the game's camera and its look go on following the
// head as above, and the first-person model is drawn at the hand instead of before the face.
//
// Not checked in the game yet: the projection matrix's place and layout. The matrix is tested before it is believed, and
// without it the game stays on the flat screen.
#include "d1vr.h"
#include "d1vrroom.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const float k_pi = 3.14159265f, k_deg = 0.017453292f;
static const float k_hold_dt = 1e-5f;           // the held frame's time: not 0, which the game never sees
static const float k_max_carry = 0.1f;
static const float k_pitch_limit = 1.4922565f;  // the game's own stop
static const float k_pitch_settle = 0.3f;       // seconds
static const float k_to_eye = 0.2f;             // seconds: about as long as the game takes to raise a weapon
static const u64 k_pair_ns = 250000000ull;      // a right eye later than this starts a new pair
static const float k_put = 0.26f;               // 15 degrees: further off than this the player has been put elsewhere
static const u64 k_put_ns = 150000000ull;       // ... if it stays so: a tick may be half taken in for a frame
static const float k_steer = 0.15f;             // seconds
static const u64 k_away_ns = 1000000000ull;     // no stereo for this long: the player may be sitting elsewhere by now

enum { PAIRS = 8, FRAMES = 16, FLAT_FRAMES = 4 };  // FLAT_FRAMES: more than the renderer can be behind the game's camera
enum { SCALE, MAX_FOV, TURN, LEAN, SNAP, GUN_PITCH, MUZZLE, GUN_AHEAD, GUN_LEFT, GUN_UP, SIGHT, KNOBS };
typedef struct {
    u32 id;
    D1VrHead head;
    D1VrCam game;
    float base, lean[3];  // the body's yaw; the head's place from the game's camera, game axes, metres
    float tan[2][4];      // per eye, the picture's edges as drawn (as in D1VrHead); all 0: its projection made no sense
    int cut[2];           // d1_vr_frustum gave that eye's view its own edges
    float at_eye;         // 0 to 1: the weapon's way from the middle of the head to the aiming eye
    int armed;            // the gun is drawn at the hand:
    D1VrPose hand;        // the way it points, OpenXR's axes
    D1VrKick kick;
    int both;             // one frame for both eyes; mid: the edges it was drawn with, depth: how its matrices make depth
    float mid[4], depth[2][2];
    float barrel[3];      // armed: the way the model's barrel points, camera axes
    float palm[3], held[3];  // armed: the hand's place, OpenXR's axes; the point of the model that goes there, from the eye, camera axes, metres
    u64 ns;
} Pair;

typedef int (*D1VrMissing)(void);
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static struct {
    Pair pair[PAIRS];
    u32 id;
    int right_next;
    float org[3], base;   // the point of the play space that is the game's camera
    int have_base;
    float last[3];        // d1vrroom.h
    D1VrTurn turn;
    // the way the player's body faces, once all of turn has been shown; have: known. rides: the game's own yaw instead. off_ns: since when
    // the game's is far from it. most, sum, back, frames, was: how the game's yaw went about it, for the log
    struct { int have, rides; float yaw; u64 off_ns; float most, sum, was, step; u32 back, frames; } body;
    struct { int have; float yaw, mouse; D1VrTurn turn; } noted;  // of one moment, for the next view
    int aiming;           // the player holds the aim button, and how far the weapon is at the eye by now
    float at_eye;
    float k, aspect;      // tan(half width) = k * tan(fov / 2); width / height. 0: not known yet
    int bad_said;
    struct { u64 key; u32 tag; } packet[FRAMES], record[FRAMES];
    u32 npacket, nrecord;
    u32 pairs, moved;     // for the log
    u64 log_ns;
    float knob[KNOBS];
    struct { int in_hand; D1VrKick kick; float far; u64 ns; } gun;  // d1_vr_gun's last word
    D1VrKick kick_shown;
    struct { u32 slot, nodes; float pos[3]; } part[8];
    int nparts, parts_said;
    struct { u32 slot, nodes; float at[3], dir[3]; u64 ns; } weapon;  // its first bone, from the eye, camera axes, game units, and the way its barrel points; ns 0: not seen yet
    int have_knobs, own_edges;
    int cut_said;
    u32 flat;             // frames since the last one drawn from the head
    u64 flat_ns, wait_ns;  // when they began; when the player arrived, while the headset waits for the world to be whole
} V;                      // under g_m
static atomic_int g_ready, g_clock_ok, g_hold, g_both, g_settling;
static _Atomic(D1VrMissing) g_missing;
static const u64 k_arrive_ns = 5000000000ull;                                        // flat for longer than this was no menu
static const u64 k_wait_min_ns = 1000000000ull, k_wait_max_ns = 20000000000ull;  // before a second nothing has been asked for yet
static const int k_wait_few = 8;
static _Atomic(D1VrSource) g_source;
static _Atomic(D1VrHandSource) g_hands;
static float g_carry;     // the game's main thread only, as are the next two
static float g_look_pitch;
static int g_have_look, g_snapped;
static atomic_uint g_game_pitch;

static float knob(int i) {  // under g_m
    if (!V.have_knobs) {
        V.knob[SCALE] = d1_vr_env("D1_VR_WORLD_SCALE", 1.0f, 0.05f, 20.0f);  // game units in a metre
        V.knob[MAX_FOV] = d1_vr_env("D1_VR_MAX_FOV", 140.0f, 60.0f, 160.0f);  // degrees across: 16:9 has to be this wide to be high enough
        V.knob[TURN] = d1_vr_env("D1_VR_TURN", 120.0f, 0.0f, 720.0f);         // degrees a second at full stick
        V.knob[LEAN] = d1_vr_env("D1_VR_LEAN", 0.5f, 0.0f, 5.0f);             // metres the head may leave the game's camera by
        const char* e = getenv("D1_VR_FRUSTUM");  // both: straight ahead in the middle, wide enough for both eyes; eye: each eye's own
        V.own_edges = e && !strcmp(e, "eye");
        V.knob[SIGHT] = d1_vr_env("D1_VR_SIGHT_EYE", 2.0f, 0.0f, 2.0f);       // the eye that looks along the sights: 1 left, 2 right, 0 neither
        V.knob[SNAP] = d1_vr_env("D1_VR_SNAP", 0.0f, 0.0f, 90.0f);            // degrees a push of the stick turns at once, from 15; 0: smooth
        if (V.knob[SNAP] > 0 && V.knob[SNAP] < 15) {
            d1_log("[vr] D1_VR_SNAP=%g is less than 15 degrees: turning is smooth", V.knob[SNAP]);
            V.knob[SNAP] = 0;
        }
        V.knob[GUN_PITCH] = d1_vr_env("D1_VR_GUN_PITCH", 0.0f, -60.0f, 60.0f);  // the barrel over the controller's own pointing line, degrees
        V.knob[MUZZLE] = d1_vr_env("D1_VR_MUZZLE", 0.3f, 0.0f, 1.5f);         // from the hand to the barrel's end, metres
        // From the weapon's first bone to the point of the first-person model that lies in the hand: metres ahead, left, up
        static const char* const name[3] = {"D1_VR_GUN_AHEAD", "D1_VR_GUN_LEFT", "D1_VR_GUN_UP"};
        for (int k = 0; k < 3; k++) V.knob[GUN_AHEAD + k] = d1_vr_env(name[k], 0.0f, -1.0f, 1.0f);
        V.have_knobs = 1;
    }
    return V.knob[i];
}
float d1_vr_env(const char* name, float def, float lo, float hi) {
    const char* e = getenv(name);
    if (!e || !*e) return def;
    char* end;
    float v = strtof(e, &end);
    if (*end || !(v >= lo && v <= hi)) {
        d1_log("[xr] %s=%s is not a number from %g to %g: using %g", name, e, lo, hi, def);
        return def;
    }
    return v;
}

static u64 vr_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64)ts.tv_sec * 1000000000ull + (u64)ts.tv_nsec;
}

int d1_vr_wanted(void) {
    const char* e = getenv("D1_VR");
    return e && (!strcmp(e, "2") || !strcmp(e, "3"));
}
int d1_vr_both_wanted(void) {
    const char* e = getenv("D1_VR");
    return e && !strcmp(e, "3");
}
void d1_vr_both_eyes(int can, const char* why) {
    if (!d1_vr_both_wanted()) return;
    atomic_store(&g_both, can);
    if (can) d1_log("[vr] both eyes are drawn in every frame (D1_VR=3)");
    else d1_log("[vr] D1_VR=3 is not possible here (%s): the eyes take turns, as with D1_VR=2", why);
}
void d1_vr_waits_for(int (*missing)(void)) { atomic_store(&g_missing, missing); }
int d1_vr_settling(void) { return atomic_load_explicit(&g_settling, memory_order_relaxed); }
// Under g_m, at each frame drawn from the head: 1: the headset had better not show it as the world yet.
static int settling(u64 now, int* missing) {
    D1VrMissing f = atomic_load(&g_missing);
    if (V.flat && now - V.flat_ns > k_arrive_ns && f) V.wait_ns = now;
    if (!V.wait_ns) return 0;
    *missing = f ? f() : 0;
    u64 t = now - V.wait_ns;
    return t < k_wait_min_ns || (*missing > k_wait_few && t < k_wait_max_ns);
}
int d1_vr_both(void) { return atomic_load_explicit(&g_both, memory_order_relaxed); }
// D1_VR_EYE=<width>x<height>: the size of an eye's picture, in the sixteens the game's tiled targets come in.
int d1_vr_eye_size(u32* w, u32* h) {
    const char* e = getenv("D1_VR_EYE");
    if (!d1_vr_wanted() || !e || !*e || !strcmp(e, "0")) return 0;
    unsigned x = 0, y = 0;
    char rest = 0;
    if (sscanf(e, "%ux%u%c", &x, &y, &rest) != 2 || x < 1280 || x > 4096 || y < 1080 || y > 4096 || (u64)x * y > 3840u * 2400u) {
        d1_log("[vr] D1_VR_EYE=%s: a size such as 2688x2880 is needed, with no more in it than 3840x2400", e);
        return 0;
    }
    *w = x & ~15u;
    *h = y & ~15u;
    return 1;
}
void d1_vr_ready(int clock) {
    if (!d1_vr_wanted()) return;
    atomic_store(&g_clock_ok, clock);
    atomic_store(&g_ready, 1);
    d1_log("[vr] head tracking and stereo are hooked in%s", clock ? "" : ", but the game's clock can't be held: moving things may shimmer");
}
void d1_vr_source(D1VrSource head) { atomic_store(&g_source, head); }
static int headset(D1VrHead* out) {
    D1VrSource s = atomic_load(&g_source);
    return s && s(out);
}
int d1_vr_on(void) { return atomic_load_explicit(&g_ready, memory_order_relaxed); }
void d1_vr_hand_source(D1VrHandSource hands) { atomic_store(&g_hands, hands); }
static int gun_hand(D1VrHand* out, float* kick) {  // the gun's; kick: how much of it is seen
    D1VrHandSource s = atomic_load(&g_hands);
    D1VrHands h;
    if (!s || !s(&h) || !h.hand[h.gun].placed) return 0;
    *out = h.hand[h.gun];
    *kick = h.kick;
    return 1;
}

// ---- axes ----
static void to_game(const float v[3], float yaw, float out[3]) {  // OpenXR's axes to the game's, for a body turned by yaw
    float x = -v[2], y = -v[0], c = cosf(yaw), s = sinf(yaw);
    out[0] = x * c - y * s;
    out[1] = x * s + y * c;
    out[2] = v[1];
}
static void turn(const float q[4], const float v[3], float out[3]) {  // v rotated by q
    float t[3] = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0])};
    out[0] = v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1];
    out[1] = v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2];
    out[2] = v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0];
}
static void face(const float q[4], float yaw, float fwd[3], float up[3]) {
    static const float ahead[3] = {0, 0, -1}, above[3] = {0, 1, 0};
    float v[3];
    turn(q, ahead, v);
    to_game(v, yaw, fwd);
    turn(q, above, v);
    to_game(v, yaw, up);
}
// The middle of the head: between the eyes, and facing between them on headsets whose eyes point outwards
static void middle(const D1VrHead* h, D1VrPose* m) {
    float dot = 0, len = 0;
    for (int i = 0; i < 4; i++) dot += h->eye[0].q[i] * h->eye[1].q[i];
    for (int i = 0; i < 4; i++) {
        m->q[i] = h->eye[0].q[i] + (dot < 0 ? -h->eye[1].q[i] : h->eye[1].q[i]);
        len += m->q[i] * m->q[i];
    }
    len = sqrtf(len);
    for (int i = 0; i < 4; i++) m->q[i] = len > 1e-6f ? m->q[i] / len : i == 3;
    for (int i = 0; i < 3; i++) m->pos[i] = (h->eye[0].pos[i] + h->eye[1].pos[i]) * 0.5f;
}
void d1_vr_between(const D1VrPose* a, const D1VrPose* b, float t, D1VrPose* out) {
    float dot = 0, len = 0, q[4], pos[3];
    for (int i = 0; i < 4; i++) dot += a->q[i] * b->q[i];
    for (int i = 0; i < 4; i++) {
        q[i] = a->q[i] + ((dot < 0 ? -b->q[i] : b->q[i]) - a->q[i]) * t;
        len += q[i] * q[i];
    }
    len = sqrtf(len);
    for (int i = 0; i < 3; i++) pos[i] = a->pos[i] + (b->pos[i] - a->pos[i]) * t;
    for (int i = 0; i < 4; i++) out->q[i] = len > 1e-6f ? q[i] / len : a->q[i];
    memcpy(out->pos, pos, sizeof pos);
}
static float wrap(float a) {
    a = fmodf(a, 2 * k_pi);
    return a > k_pi ? a - 2 * k_pi : a < -k_pi ? a + 2 * k_pi : a;
}
// Straight up or down there is no yaw in the direction faced: the top of the head has it then.
static float yaw_of(const float fwd[3], const float up[3]) {
    if (fabsf(fwd[2]) < 0.995f) return atan2f(fwd[1], fwd[0]);
    float s = fwd[2] > 0 ? -1.0f : 1.0f;
    return atan2f(up[1] * s, up[0] * s);
}
static float pitch_of(const float fwd[3]) { return asinf(fmaxf(-1.0f, fminf(1.0f, fwd[2]))); }
static void head_angles(const D1VrHead* h, float* yaw, float* pitch) {
    D1VrPose m;
    float f[3], u[3];
    middle(h, &m);
    face(m.q, 0, f, u);
    *yaw = yaw_of(f, u);
    *pitch = pitch_of(f);
}
static float radians(float fov) { return fov < 4.0f ? fov : fov * k_deg; }  // the game keeps either, by its size

// ---- the clock ----
float d1_vr_clock(float dt) {
    if (!(dt > 0.0f && dt < 1.0f)) { atomic_store(&g_hold, 0); return dt; }
    if (atomic_exchange(&g_hold, 0) && dt > k_hold_dt) {  // once for each left eye: a missing right one can't stop the game
        g_carry += dt - k_hold_dt;
        if (g_carry > k_max_carry) g_carry = k_max_carry;
        return k_hold_dt;
    }
    dt += g_carry;
    g_carry = 0;
    return dt;
}

// ---- the view ----
void d1_vr_recenter(void) {
    pthread_mutex_lock(&g_m);
    V.have_base = 0;
    pthread_mutex_unlock(&g_m);
}
void d1_vr_recenter_at(const D1VrHead* h, D1VrPose* at) {
    float yaw, pitch;
    head_angles(h, &yaw, &pitch);
    middle(h, at);
    at->q[0] = at->q[2] = 0;
    at->q[1] = sinf(yaw * 0.5f);
    at->q[3] = cosf(yaw * 0.5f);
    pthread_mutex_lock(&g_m);
    to_game(at->pos, 0, V.org);
    memcpy(V.last, V.org, sizeof V.last);
    pthread_mutex_unlock(&g_m);
}

// Under g_m. The head's place from the game's camera. Turning with the stick must turn the world around the player, not
// around the middle of the room, so the room is moved to keep the head where it was. org and last: V's, or copies to only look.
static void head_place(const D1VrPose* mid, float base, int start, float org[3], float last[3], float lean[3]) {
    float c[3], d[3];
    to_game(mid->pos, 0, c);
    if (V.have_base && base != V.base) {
        float a = V.base - base, s = sinf(a), k = cosf(a);
        for (int i = 0; i < 2; i++) d[i] = last[i] - org[i];
        org[0] = last[0] - (d[0] * k - d[1] * s);
        org[1] = last[1] - (d[0] * s + d[1] * k);
    }
    d1_vr_room(org, last, c, start || !V.have_base, knob(LEAN), d);
    float s = sinf(base), k = cosf(base);
    lean[0] = d[0] * k - d[1] * s;
    lean[1] = d[0] * s + d[1] * k;
    lean[2] = d[2];
}

// Under g_m. The gun's axes in a hand that points along q, for a body turned by base.
static void gun_axes(const float q[4], float base, D1VrKick kick, float fwd[3], float up[3]) {
    float f[3], u[3], a = knob(GUN_PITCH) * k_deg + kick.up, c = cosf(a), s = sinf(a), cl = cosf(kick.left), sl = sinf(kick.left);
    face(q, base, f, u);
    float left[3] = {u[1] * f[2] - u[2] * f[1], u[2] * f[0] - u[0] * f[2], u[0] * f[1] - u[1] * f[0]};
    for (int i = 0; i < 3; i++) {
        fwd[i] = (f[i] * c + u[i] * s) * cl + left[i] * sl;
        up[i] = u[i] * c - f[i] * s;
    }
}
float d1_vr_facing(float otherwise) {
    pthread_mutex_lock(&g_m);
    const Pair* p = &V.pair[V.id % PAIRS];
    float yaw = V.body.have && !V.body.rides && V.id && vr_now() - p->ns < k_pair_ns ? V.body.yaw : otherwise;
    pthread_mutex_unlock(&g_m);
    return yaw;
}
void d1_vr_note_facing(float mouse) {
    pthread_mutex_lock(&g_m);
    V.noted.have = 1;
    V.noted.yaw = V.body.yaw;
    V.noted.mouse = mouse;
    V.noted.turn = V.turn;
    pthread_mutex_unlock(&g_m);
}
// Under g_m, for a new view. game: the body's yaw as the game has it, with everything that isn't the player's own doing in it. again: the
// first picture after a while without. The world's yaw in the picture.
static float body_yaw(float game, int again, u64 now) {
    if (!V.noted.have) { V.noted.yaw = V.body.yaw; V.noted.mouse = 0; V.noted.turn = V.turn; }
    V.noted.have = 0;
    float off = wrap(game - V.noted.yaw - V.noted.mouse);
    if (!(fabsf(off) > k_put)) V.body.off_ns = 0;
    else if (!V.body.off_ns) V.body.off_ns = now;
    if (!V.body.have || again || V.body.rides || (V.body.off_ns && now - V.body.off_ns >= k_put_ns)) {
        V.body.have = 1;
        V.body.off_ns = 0;
        V.body.yaw = wrap(V.body.yaw + off);
        V.noted.yaw = wrap(V.noted.yaw + off);
        off = V.body.was = 0;
    }
    float step = off - V.body.was;
    V.body.most = fmaxf(V.body.most, fabsf(off));
    V.body.sum += step * step;
    V.body.back += step * V.body.step < 0;
    V.body.frames++;
    V.body.step = step;
    V.body.was = off;
    return wrap(V.noted.yaw + V.noted.mouse - d1_vr_turn_left(&V.noted.turn, now));
}
int d1_vr_barrel(float base, D1VrKick kick, D1VrBarrel* out) {
    D1VrHead head;
    D1VrHand h;
    D1VrPose hand, mid;
    float share;
    if (!headset(&head) || !gun_hand(&h, &share)) return 0;
    hand = h.aim;
    kick.up *= share;
    kick.left *= share;
    out->kick = kick;
    middle(&head, &mid);
    float d[3], rel[3], up[3], org[3], last[3], lean[3];
    for (int i = 0; i < 3; i++) d[i] = hand.pos[i] - mid.pos[i];
    pthread_mutex_lock(&g_m);
    base -= d1_vr_turn_left(&V.turn, vr_now());  // the player aims by the picture, and it hasn't turned that far yet
    to_game(d, base, rel);
    memcpy(org, V.org, sizeof org);
    memcpy(last, V.last, sizeof last);
    head_place(&mid, base, 0, org, last, lean);
    gun_axes(hand.q, base, kick, out->dir, up);
    for (int i = 0; i < 3; i++) out->muzzle[i] = knob(SCALE) * (lean[i] + rel[i] + out->dir[i] * knob(MUZZLE));
    pthread_mutex_unlock(&g_m);
    return 1;
}
void d1_vr_gun(int in_hand, D1VrKick kick, float far) {
    pthread_mutex_lock(&g_m);
    V.gun.in_hand = in_hand;
    V.gun.kick = kick;
    V.gun.far = far;
    V.gun.ns = vr_now();
    pthread_mutex_unlock(&g_m);
}
float d1_vr_scale(void) {
    pthread_mutex_lock(&g_m);
    float k = knob(SCALE);
    pthread_mutex_unlock(&g_m);
    return k;
}
int d1_vr_first_person(void) {
    pthread_mutex_lock(&g_m);
    int on = V.id && V.pair[V.id % PAIRS].id == V.id && vr_now() - V.pair[V.id % PAIRS].ns < k_pair_ns;
    pthread_mutex_unlock(&g_m);
    return on;
}
int d1_vr_mark(const D1VrPose* aim, const D1VrHead* head, D1VrPose* at, float* size) {
    static const float ahead[3] = {0, 0, -1}, above[3] = {0, 1, 0}, right[3] = {1, 0, 0};
    float f[3], u[3], r[3], d2 = 0;
    D1VrPose mid;
    middle(head, &mid);
    pthread_mutex_lock(&g_m);
    int on = V.gun.in_hand && V.gun.far > 0 && vr_now() - V.gun.ns < k_pair_ns;
    float a = knob(GUN_PITCH) * k_deg + V.kick_shown.up, b = V.kick_shown.left, far = V.gun.far + knob(MUZZLE);
    pthread_mutex_unlock(&g_m);
    if (!on) return 0;
    turn(aim->q, ahead, f);
    turn(aim->q, above, u);
    turn(aim->q, right, r);
    for (int i = 0; i < 3; i++) {
        at->pos[i] = aim->pos[i] + ((f[i] * cosf(a) + u[i] * sinf(a)) * cosf(b) - r[i] * sinf(b)) * far;
        d2 += (at->pos[i] - mid.pos[i]) * (at->pos[i] - mid.pos[i]);
    }
    memcpy(at->q, mid.q, sizeof at->q);  // it faces the player
    *size = sqrtf(d2) * 0.006f;          // a third of a degree, however far
    return 1;
}
// Under g_m. Is this part the weapon, and where is it? The game's animation moves it (sights up, a reload, running): that is taken out, for the
// gun has to stay in the hand, but not at once, so a kick is still seen. The same for the barrel, the bone's x axis: at rest the game
// holds it up to 8 degrees off straight ahead, and it has to point where the shots go. Turned further than 30 it is a reload or a swap: left as it is.
static void weapon_at(u32 slot, u32 nodes, const float bone[3], const float ahead[3]) {
    float k = 1 / knob(SCALE), a = bone[0] * k, l = bone[1] * k, u = bone[2] * k;
    if (!(a > -0.3f && a < 1.3f && fabsf(l) < 0.7f && u > -1.0f && u < 0.4f)) return;  // the arms, or put away
    u64 now = vr_now(), since = now - V.weapon.ns;
    int same = V.weapon.ns && V.weapon.slot == slot && V.weapon.nodes == nodes;
    if (!same && V.weapon.ns && since < 200000000ull) return;  // one at a time: the next when this one is gone
    float to = same && since < 500000000ull ? 1 - expf(-(float)since * 1e-9f / 0.08f) : 1.0f;
    static const float straight[3] = {1, 0, 0};
    const float* dir = ahead[0] > 0.866f && fabsf(ahead[0] * ahead[0] + ahead[1] * ahead[1] + ahead[2] * ahead[2] - 1) < 0.01f ? ahead : straight;
    float len = 0;
    for (int i = 0; i < 3; i++) {
        V.weapon.at[i] += (bone[i] - V.weapon.at[i]) * to;
        V.weapon.dir[i] += (dir[i] - V.weapon.dir[i]) * to;
        len += V.weapon.dir[i] * V.weapon.dir[i];
    }
    for (int i = 0; i < 3; i++) V.weapon.dir[i] /= sqrtf(len);  // (both within 30 degrees of straight ahead: never 0)
    V.weapon.slot = slot;
    V.weapon.nodes = nodes;
    V.weapon.ns = now;
}
int d1_vr_gun_part(u32 slot, u32 nodes, const float pos[3], const float bone[3], const float ahead[3]) {
    if (!d1_vr_on()) return 0;
    int say = 0, fresh = 0;
    pthread_mutex_lock(&g_m);
    weapon_at(slot, nodes, bone, ahead);
    int i = 0;
    while (i < V.nparts && (V.part[i].slot != slot || V.part[i].nodes != nodes)) i++;
    float moved = 0;
    if (i < V.nparts) for (int k = 0; k < 3; k++) moved = fmaxf(moved, fabsf(V.part[i].pos[k] - bone[k]));
    fresh = i == V.nparts;
    if ((i == V.nparts || moved > 0.05f) && V.parts_said < 60) {
        if (i == V.nparts) V.nparts < 8 ? V.nparts++ : (i = (int)(slot % 8));
        V.part[i].slot = slot;
        V.part[i].nodes = nodes;
        memcpy(V.part[i].pos, bone, sizeof V.part[i].pos);
        V.parts_said++;
        say = 1;
    }
    pthread_mutex_unlock(&g_m);
    if (say) d1_log("[vr] first-person model: part %u, %u bones, root %.3f ahead, %.3f left, %.3f up from the eye, first bone %.3f %.3f %.3f, points %.2f %.2f %.2f", slot, nodes,
                    pos[0], pos[1], pos[2], bone[0], bone[1], bone[2], ahead[0], ahead[1], ahead[2]);
    return fresh;
}

// Under g_m. The field of view, in the game's unit, whose picture covers both eyes.
static float cover(const D1VrHead* h, float unit_of) {
    float across = 0, up = 0;
    for (int e = 0; e < 2; e++) {
        across = fmaxf(across, fmaxf(fabsf(h->tan[e][0]), fabsf(h->tan[e][1])));
        up = fmaxf(up, fmaxf(fabsf(h->tan[e][2]), fabsf(h->tan[e][3])));
    }
    across = fmaxf(across, up * V.aspect);
    across = fminf(across, tanf(knob(MAX_FOV) * 0.5f * k_deg));
    float fov = 2 * atanf(across / V.k);
    return unit_of < 4.0f ? fov : fov / k_deg;
}

u32 d1_vr_view(D1VrCam* game, float late_yaw, float ref_yaw, int first_person, D1VrCam* aim, float shift[3]) {
    if (!d1_vr_on()) return 0;
    D1VrHead head;
    D1VrHand hand;
    float share;
    int tracked = first_person && headset(&head), armed = tracked && gun_hand(&hand, &share);
    u64 now = vr_now();
    pthread_mutex_lock(&g_m);
    if (!tracked || V.k == 0) {  // the first view with a headset on is the game's own: its projection is what we learn from
        V.right_next = 0;
        if (!V.flat++) V.flat_ns = now;
        V.wait_ns = 0;
        atomic_store(&g_settling, 0);
        pthread_mutex_unlock(&g_m);
        return 0;
    }
    int missing = 0, waits = d1_vr_both() && settling(now, &missing);
    u64 waited = V.wait_ns && !waits ? now - V.wait_ns : 0;
    if (!waits) V.wait_ns = 0;
    atomic_store(&g_settling, waits);
    V.flat = 0;
    Pair* p = &V.pair[V.id % PAIRS];
    int both = d1_vr_both(), eye = !both && V.right_next && now - p->ns < k_pair_ns;
    if (!eye) {
        u64 since = now - V.pair[V.id % PAIRS].ns;
        int again = since > k_away_ns;
        float step = again ? 1.0f : (float)since * 1e-9f / k_to_eye;
        V.at_eye = V.aiming ? fminf(1.0f, V.at_eye + step) : fmaxf(0.0f, V.at_eye - step);
        p = &V.pair[++V.id % PAIRS];
        memset(p, 0, sizeof *p);
        p->id = V.id;
        p->head = head;
        p->game = *game;
        p->ns = now;
        p->at_eye = V.at_eye * V.at_eye * (3 - 2 * V.at_eye);
        p->base = body_yaw(wrap(yaw_of(game->fwd, game->up) + late_yaw - ref_yaw), again, now);
        D1VrPose mid;
        middle(&head, &mid);
        head_place(&mid, p->base, again, V.org, V.last, p->lean);
        V.base = p->base;
        V.have_base = 1;
        p->armed = armed && V.gun.in_hand && now - V.gun.ns < k_pair_ns;
        if (p->armed) {
            static const float guess[3] = {0.32f, -0.13f, -0.14f};  // of a gun at the hip, until its bone has been seen
            p->hand = hand.aim;
            memcpy(p->palm, hand.grip.pos, sizeof p->palm);
            for (int i = 0; i < 3; i++) {
                p->held[i] = knob(GUN_AHEAD + i) + (V.weapon.ns ? V.weapon.at[i] / knob(SCALE) : guess[i]);
                p->barrel[i] = V.weapon.ns ? V.weapon.dir[i] : i == 0;
            }
        }
        const Pair* last = &V.pair[(V.id - 1) % PAIRS];  // the simulation says how far it kicked, 30 times a second: shown evenly
        float dt = last->id == V.id - 1 ? (float)(now - last->ns) * 1e-9f : 1.0f;
        float to = 1 - expf(-dt / 0.02f);
        V.kick_shown.up += (V.gun.kick.up - V.kick_shown.up) * to;
        V.kick_shown.left += (V.gun.kick.left - V.kick_shown.left) * to;
        p->kick = V.kick_shown;
        p->both = both;
        if (both) V.pairs++;
        else if (atomic_load(&g_clock_ok)) atomic_store(&g_hold, 1);
    } else {
        // Did the clock hold? Counted, not repaired: the right eye keeps the left one's camera either way.
        V.pairs++;
        for (int i = 0; i < 3; i++)
            if (fabsf(p->game.pos[i] - game->pos[i]) > 1e-3f) { V.moved++; break; }
    }
    V.right_next = !both && !eye;

    D1VrPose mid;
    float d[3], scale = knob(SCALE);
    middle(&p->head, &mid);
    *aim = p->game;
    face(mid.q, p->base, aim->fwd, aim->up);
    *game = p->game;
    if (both) { memcpy(game->fwd, aim->fwd, 12); memcpy(game->up, aim->up, 12); }
    else face(p->head.eye[eye].q, p->base, game->fwd, game->up);
    for (int i = 0; i < 3; i++) d[i] = both ? 0 : p->head.eye[eye].pos[i] - mid.pos[i];
    to_game(d, p->base, shift);
    for (int i = 0; i < 3; i++) {
        game->pos[i] = p->game.pos[i] + scale * (p->lean[i] + shift[i]);
        shift[i] *= -scale;
    }
    if (p->armed) {  // the model lies in the hand: turned as the gun is, and moved so that the weapon's bone is where the palm is
        const float *f = aim->fwd, *u = aim->up;
        gun_axes(p->hand.q, p->base, p->kick, aim->fwd, aim->up);
        {  // the shortest turn that brings the model's barrel straight ahead, before the hand's own
            const float *b = p->barrel, k = b[1] / (1 + b[0]);
            float s[3] = {u[1] * f[2] - u[2] * f[1], u[2] * f[0] - u[0] * f[2], u[0] * f[1] - u[1] * f[0]}, fwd[3], up[3];
            for (int i = 0; i < 3; i++) {
                fwd[i] = f[i] * b[0] - s[i] * b[1] - u[i] * b[2];
                up[i] = f[i] * b[2] - s[i] * k * b[2] + u[i] * (b[0] + k * b[1]);
            }
            memcpy(aim->fwd, fwd, sizeof fwd);
            memcpy(aim->up, up, sizeof up);
        }
        float left[3] = {u[1] * f[2] - u[2] * f[1], u[2] * f[0] - u[0] * f[2], u[0] * f[1] - u[1] * f[0]}, held[3];
        for (int i = 0; i < 3; i++) d[i] = p->palm[i] - mid.pos[i];
        to_game(d, p->base, held);
        for (int i = 0; i < 3; i++) shift[i] += scale * (held[i] - f[i] * p->held[0] - left[i] * p->held[1] - u[i] * p->held[2]);
    } else if (knob(SIGHT) > 0 && p->at_eye > 0) {  // sights line up for one eye, not for the point between the two
        for (int i = 0; i < 3; i++) d[i] = p->head.eye[(int)knob(SIGHT) - 1].pos[i] - mid.pos[i];
        float to[3];
        to_game(d, p->base, to);
        for (int i = 0; i < 3; i++) shift[i] += scale * p->at_eye * to[i];
    }
    // One field of view for the world and the weapon: two would put the weapon at a depth of its own. It is also why aiming
    // down sights doesn't zoom.
    game->fov = game->fp_fov = cover(&p->head, p->game.fov);
    u32 tag = p->id * 2 + (u32)eye, pairs = 0, moved = 0;
    float most = 0, steps = 0;
    u32 back = 0;
    if (V.pairs && now - V.log_ns > 10000000000ull) {
        pairs = V.pairs; moved = V.moved;
        V.pairs = V.moved = 0;
        V.log_ns = now;
        if (V.body.frames) most = V.body.most, steps = sqrtf(V.body.sum / (float)V.body.frames), back = 100 * V.body.back / V.body.frames;
        V.body.most = V.body.sum = 0;
        V.body.back = V.body.frames = 0;
    }
    pthread_mutex_unlock(&g_m);
    if (waited) d1_log("[vr] the world is shown in stereo now, %.1f s after arriving; %d pipelines are still being built", waited / 1e9, missing);
    if (pairs) d1_log("[vr] %u pairs drawn, the game moved between the eyes in %u; kept out of the view: the game's own yaw was up to %.2f deg off, in steps of %.3f deg, %u%% of them back again", pairs, moved,
                      most / k_deg, steps / k_deg, back);
    return tag;
}

static Pair* pair_of(u32 tag) {  // under g_m
    Pair* p = &V.pair[d1_vr_pair(tag) % PAIRS];
    return tag && p->id == d1_vr_pair(tag) ? p : NULL;
}

// The game's matrix has x' = m0 x + m8 z, y' = m5 y + m9 z and w' = -z (row vectors): its middle needn't be straight
// ahead, and across and up are separate, so the edges can be any four. The picture keeps its size in pixels.
// Straight ahead in the middle, wide and high enough for both eyes: what is drawn in the middle of the screen (the
// crosshair) must be straight ahead for both of them.
static void edges_both(const D1VrHead* h, float t[4]) {
    float x = 0, y = 0;
    for (int i = 0; i < 2; i++) {
        x = fmaxf(x, fmaxf(fabsf(h->tan[i][0]), fabsf(h->tan[i][1])));
        y = fmaxf(y, fmaxf(fabsf(h->tan[i][2]), fabsf(h->tan[i][3])));
    }
    t[0] = -x; t[1] = x; t[2] = y; t[3] = -y;
}
static int edges_limit(float t[4]) {  // under g_m
    float max = tanf(knob(MAX_FOV) * 0.5f * k_deg);
    for (int i = 0; i < 4; i++) t[i] = fmaxf(-max, fminf(max, t[i]));
    return t[1] - t[0] > 0.1f && t[2] - t[3] > 0.1f;
}
int d1_vr_frustum(u32 tag, float m[16], int weapon) {
    if (!d1_vr_on() || !tag) return 0;
    if (m[1] != 0 || m[2] != 0 || m[3] != 0 || m[4] != 0 || m[6] != 0 || m[7] != 0 || m[11] != -1 || !(m[0] > 0) || !(m[5] > 0)) return 0;
    int e = d1_vr_eye(tag), say = 0;
    float t[4], was[2] = {atanf(1 / m[0]), atanf(1 / m[5])};
    pthread_mutex_lock(&g_m);
    Pair* p = pair_of(tag);
    if (p) {
        // (with one frame for both eyes this is what the game draws, and leaves out, for the two of them)
        if (V.own_edges && !p->both) memcpy(t, p->head.tan[e], sizeof t);
        else edges_both(&p->head, t);
        if (!edges_limit(t)) p = NULL;
    }
    if (p) {
        m[0] = 2 / (t[1] - t[0]);
        m[5] = 2 / (t[2] - t[3]);
        m[8] = (t[1] + t[0]) / (t[1] - t[0]);
        m[9] = (t[2] + t[3]) / (t[2] - t[3]);
        p->cut[e] = 1;
        if (p->both) {
            p->cut[1] = 1;
            memcpy(p->mid, t, sizeof t);
            p->depth[weapon != 0][0] = m[10];
            p->depth[weapon != 0][1] = m[14];
        }
        say = !V.cut_said++;
    }
    pthread_mutex_unlock(&g_m);
    if (say) d1_log("[vr] each eye's picture is %.1f by %.1f degrees (the game's own shape would be %.1f by %.1f)", (atanf(t[1]) - atanf(t[0])) / k_deg,
                    (atanf(t[2]) - atanf(t[3])) / k_deg, 2 * was[0] / k_deg, 2 * was[1] / k_deg);
    return p != NULL;
}

void d1_vr_projection(u32 tag, float fov, const float m[16]) {
    if (!d1_vr_on()) return;
    float x = fabsf(m[0]), y = fabsf(m[5]), t = tanf(radians(fov) * 0.5f);
    float half[2] = {1 / x, 1 / y}, aspect = y / x, k = half[0] / t;
    float edge[4] = {(m[8] - 1) / x, (m[8] + 1) / x, (m[9] + 1) / y, (m[9] - 1) / y};
    int good = isfinite(half[0]) && isfinite(half[1]) && isfinite(k) && half[0] > 0.05f && half[0] < 12 && half[1] > 0.05f && half[1] < 12 &&
               fabsf(m[8]) < 1 && fabsf(m[9]) < 1;
    int say = 0;
    pthread_mutex_lock(&g_m);
    Pair* p = pair_of(tag);
    int cut = p && p->cut[d1_vr_eye(tag)];  // then the shape is ours, and says nothing about the game's
    if (!cut) good = good && aspect > 0.4f && aspect < 4 && k > 0.2f && k < 5;
    if (!good) {
        say = !V.bad_said++;
    } else {
        if (!cut) {
            if (V.k == 0) say = 2;
            V.k = k;
            V.aspect = aspect;
        }
        if (p) memcpy(p->tan[d1_vr_eye(tag)], edge, sizeof edge);
        if (p && p->both) {  // the two pictures have the edges the renderer is told below
            memcpy(p->tan[1], edge, sizeof edge);
            for (int i = 0; V.own_edges && i < 2; i++) {
                memcpy(p->tan[i], p->head.tan[i], sizeof p->tan[i]);
                edges_limit(p->tan[i]);
            }
        }
    }
    pthread_mutex_unlock(&g_m);
    if (say == 1) d1_log("[vr] no stereo: the view's projection makes no sense (%g, %g for a field of view of %g)", m[0], m[5], fov);
    if (say == 2) d1_log("[vr] projection understood: %.1f by %.1f degrees for a field of view of %g",
                         2 * atanf(half[0]) / k_deg, 2 * atanf(half[1]) / k_deg, fov);
}

int d1_vr_edges(u32 tag, float tan[4]) {
    pthread_mutex_lock(&g_m);
    const Pair* p = pair_of(tag);
    int ok = p && p->tan[d1_vr_eye(tag)][1] > p->tan[d1_vr_eye(tag)][0];
    if (ok) memcpy(tan, p->tan[d1_vr_eye(tag)], sizeof p->tan[0]);
    pthread_mutex_unlock(&g_m);
    return ok;
}

int d1_vr_drawn(u32 pair, D1VrPose eye[2], float tan[2][4], u64* ns) {
    pthread_mutex_lock(&g_m);
    const Pair* p = &V.pair[pair % PAIRS];
    int ok = pair && p->id == pair && p->tan[0][1] > p->tan[0][0] && p->tan[1][1] > p->tan[1][0] && p->cut[0] == p->cut[1];
    if (ok) {
        memcpy(eye, p->head.eye, sizeof p->head.eye);
        memcpy(tan, p->tan, sizeof p->tan);
        *ns = p->ns;
    }
    pthread_mutex_unlock(&g_m);
    return ok;
}

int d1_vr_cams(EyeCams* out, int max) {
    int n = 0;
    if (!d1_vr_both()) return 0;
    pthread_mutex_lock(&g_m);
    for (u32 k = 0; V.flat < FLAT_FRAMES && k < PAIRS && n < max && k < V.id; k++) {
        const Pair* p = &V.pair[(V.id - k) % PAIRS];
        if (!p->both || !(p->mid[1] > 0)) continue;
        EyeCams* c = &out[n++];
        D1VrPose mid;
        middle(&p->head, &mid);
        *c = (EyeCams){.id = p->id};
        face(mid.q, p->base, c->fwd, c->up);
        memcpy(c->edge, p->mid, sizeof c->edge);
        memcpy(c->depth, p->depth, sizeof c->depth);
        float in[4] = {-mid.q[0], -mid.q[1], -mid.q[2], mid.q[3]}, scale = knob(SCALE);
        for (int e = 0; e < 2; e++) {
            const D1VrPose* q = &p->head.eye[e];
            float d[3];
            for (int i = 0; i < 3; i++) d[i] = q->pos[i] - mid.pos[i];
            turn(in, d, c->off[e]);  // OpenXR's axes are a camera's: right, up, back
            for (int i = 0; i < 3; i++) {
                float a[3] = {i == 0, i == 1, i == 2};
                c->off[e][i] *= scale;
                turn(q->q, a, d);
                turn(in, d, &c->axes[e][3 * i]);
            }
            memcpy(c->eye_edge[e], V.own_edges ? p->head.tan[e] : p->mid, sizeof c->eye_edge[e]);
            if (V.own_edges) edges_limit(c->eye_edge[e]);
        }
    }
    pthread_mutex_unlock(&g_m);
    return n;
}

// The hands are asked for here and not when the view was made: a moment later, but for the same time of showing.
int d1_vr_body(u32 tag, D1VrBody* out) {
    if (!d1_vr_on() || !tag) return 0;
    D1VrHandSource s = atomic_load(&g_hands);
    D1VrHands h;
    int have = s && s(&h);
    memset(out, 0, sizeof *out);
    pthread_mutex_lock(&g_m);
    const Pair* p = pair_of(tag);
    if (p) {
        D1VrPose mid;
        middle(&p->head, &mid);
        out->base = p->base;
        out->scale = knob(SCALE);
        face(mid.q, p->base, out->ahead, out->up);
        for (int i = 0; i < 3; i++) out->eye[i] = p->game.pos[i] + out->scale * p->lean[i];
        out->armed = p->armed;
        out->gun = have ? h.gun : 1;
        for (int n = 0; have && n < 2; n++) {
            float d[3], v[3];
            const float* q = h.hand[n].shown.q;
            int known = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] > 0.5f;  // (without the weapon logic nobody fills this in)
            const D1VrPose* at = known ? &h.hand[n].shown : &h.hand[n].grip;
            out->hand[n].placed = h.hand[n].placed;
            out->hand[n].holds = known ? h.hand[n].holds == D1VR_GUN || h.hand[n].holds == D1VR_GUN_TOO : -1;
            for (int i = 0; i < 3; i++) d[i] = at->pos[i] - mid.pos[i];
            to_game(d, p->base, v);
            for (int i = 0; i < 3; i++) out->hand[n].at[i] = out->eye[i] + out->scale * v[i];
            face(h.hand[n].aim.q, p->base, out->hand[n].ahead, out->hand[n].up);
            out->hand[n].squeeze = h.hand[n].squeeze;
            out->hand[n].trigger = h.hand[n].trigger;
        }
    }
    pthread_mutex_unlock(&g_m);
    return p != NULL;
}

// ---- which frame a flip shows ----
void d1_vr_packet(u64 packet, u32 tag) {
    if (!d1_vr_on()) return;
    pthread_mutex_lock(&g_m);
    u32 i = V.npacket++ % FRAMES;  // 0 is kept too: a packet used again for a flat frame isn't the old eye
    V.packet[i].key = packet;
    V.packet[i].tag = tag;
    pthread_mutex_unlock(&g_m);
}
static u32 packet_tag(u64 packet) {  // under g_m
    for (u32 k = 1; k <= FRAMES; k++) {
        u32 i = (V.npacket - k) % FRAMES;
        if (packet && V.packet[i].key == packet) return V.packet[i].tag;
    }
    return 0;
}
u32 d1_vr_packet_tag(u64 packet) {
    if (!d1_vr_on()) return 0;
    pthread_mutex_lock(&g_m);
    u32 tag = packet_tag(packet);
    pthread_mutex_unlock(&g_m);
    return tag;
}
int d1_vr_gun_held(void) {
    pthread_mutex_lock(&g_m);
    int held = V.gun.in_hand && vr_now() - V.gun.ns < k_pair_ns;
    pthread_mutex_unlock(&g_m);
    return held;
}
int d1_vr_packet_stereo(u64 packet) {
    if (!d1_vr_on()) return 0;
    pthread_mutex_lock(&g_m);
    int stereo = packet_tag(packet) != 0;
    pthread_mutex_unlock(&g_m);
    return stereo;
}
float d1_vr_packet_apart(u64 packet) {
    if (!d1_vr_on()) return 0;
    float apart = 0, wide = 0;
    pthread_mutex_lock(&g_m);
    u32 tag = packet ? packet_tag(packet) : V.npacket ? V.packet[(V.npacket - 1) % FRAMES].tag : 0;
    const Pair* p = &V.pair[d1_vr_pair(tag) % PAIRS];
    if (tag && p->id == d1_vr_pair(tag) && !p->both) {  // (one picture for both eyes can't be moved apart)
        for (int i = 0; i < 3; i++) {
            float d = p->head.eye[1].pos[i] - p->head.eye[0].pos[i];
            apart += d * d;
        }
        for (int e = 0; e < 2; e++) wide = fmaxf(wide, fmaxf(fabsf(p->head.tan[e][0]), fabsf(p->head.tan[e][1])));
        apart = wide > 0 ? sqrtf(apart) * 0.5f / wide : 0;
        if (d1_vr_eye(tag)) apart = -apart;
    }
    pthread_mutex_unlock(&g_m);
    return apart;
}
int d1_vr_showing(void) {
    if (!d1_vr_on()) return 0;
    pthread_mutex_lock(&g_m);
    int stereo = V.npacket && V.packet[(V.npacket - 1) % FRAMES].tag;
    pthread_mutex_unlock(&g_m);
    return stereo;
}
void d1_vr_record(u64 record, u64 packet) {
    if (!d1_vr_on() || !record) return;
    pthread_mutex_lock(&g_m);
    u32 tag = packet_tag(packet);
    u32 i = V.nrecord++ % FRAMES;
    V.record[i].key = record;
    V.record[i].tag = tag;
    pthread_mutex_unlock(&g_m);
}
u32 d1_vr_flip(u64 record) {
    if (!d1_vr_on() || !record) return 0;
    pthread_mutex_lock(&g_m);
    u32 tag = 0;
    for (u32 k = 1; k <= FRAMES; k++) {
        u32 i = (V.nrecord - k) % FRAMES;
        if (V.record[i].key == record) {
            tag = V.record[i].tag;
            V.record[i].key = 0;  // once
            break;
        }
    }
    pthread_mutex_unlock(&g_m);
    return tag;
}

// ---- the aim ----
void d1_vr_aiming(int aiming) {
    if (!d1_vr_on()) return;
    pthread_mutex_lock(&g_m);
    V.aiming = aiming;
    pthread_mutex_unlock(&g_m);
}
void d1_vr_set_pitch(float pitch) {
    unsigned bits;
    memcpy(&bits, &pitch, 4);
    atomic_store_explicit(&g_game_pitch, bits, memory_order_relaxed);
}
float d1_vr_game_pitch(void) {
    unsigned bits = atomic_load_explicit(&g_game_pitch, memory_order_relaxed);
    float v;
    memcpy(&v, &bits, 4);
    return v;
}

float d1_vr_head_pitch(void) { return g_look_pitch; }  // (the same thread as d1_vr_look)
int d1_vr_look(const D1VrGameLook* game, float* ref_yaw, float dt, float stick_x, D1VrLook* out) {
    D1VrHead h;
    *out = (D1VrLook){0};
    if (!d1_vr_on() || !headset(&h)) { g_have_look = 0; return 0; }
    float yaw, pitch;
    head_angles(&h, &yaw, &pitch);
    if (pitch > k_pitch_limit) pitch = k_pitch_limit;
    if (pitch < -k_pitch_limit) pitch = -k_pitch_limit;
    if (!game->have_ref) *ref_yaw = yaw;  // from here on: the way the player faces now is the way the Guardian does
    out->head = wrap(yaw - *ref_yaw);
    const float dead = 0.2f;
    float s = fabsf(stick_x) <= dead || !game->turns ? 0 : (stick_x - copysignf(dead, stick_x)) / (1 - dead);
    pthread_mutex_lock(&g_m);
    float snap = knob(SNAP);
    out->turn = snap > 0 ? 0 : -s * knob(TURN) * k_deg * dt;
    if (out->turn != 0) d1_vr_turn_add(&V.turn, vr_now(), out->turn, dt);  // (a step isn't spread)
    // Once a push, and the next one only after the stick was back. All of it at once is what the camera code takes it for: like a mouse's
    // turn it is in the next picture whole.
    if (snap > 0 && s != 0 && fabsf(stick_x) > 0.7f && !g_snapped) {
        out->turn = -copysignf(snap, stick_x) * k_deg;
        g_snapped = 1;
    } else if (fabsf(stick_x) < 0.4f) {
        g_snapped = 0;
    }
    V.body.rides = game->rides;
    if (V.body.have && !game->rides && game->turns) {
        // Whatever else has turned the game's look is taken back there: the body the others see, and walking, go by it
        float off = game->have_yaw && game->have_ref && vr_now() - V.pair[V.id % PAIRS].ns < k_pair_ns ? wrap(V.body.yaw + *ref_yaw - game->yaw) : 0;
        if (fabsf(off) < k_put) out->steer = off * (1 - expf(-dt / k_steer));
        V.body.yaw = wrap(V.body.yaw + out->turn + game->mouse);
    }
    pthread_mutex_unlock(&g_m);
    float moved = g_have_look ? pitch - g_look_pitch : 0;
    out->pitch = moved + (pitch - game->pitch - moved) * (1 - expf(-dt / k_pitch_settle));
    g_look_pitch = pitch;
    g_have_look = 1;
    return 1;
}

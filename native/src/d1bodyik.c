// SPDX-License-Identifier: GPL-2.0-or-later
// The player's body under the headset: the pose (d1bodyik.h). Pure sums; tools/body_ik_test.c.
#include "d1bodyik.h"

#include <math.h>
#include <string.h>

static const float k_pi = 3.14159265f, k_deg = 0.017453292f;

// What the numbers below are: the author's choice for a body that looks at ease, tried on made-up movements, not yet in a headset.
static const float k_glance = 25;                       // degrees the head turns before the chest comes along
static const float k_follow = 0.12f, k_settle = 1.5f;   // seconds: after more than that; and under a head that stays aside
static const float k_hands = 0.35f;                     // how much of the way the chest turns to where both hands are
static const float k_waist = 50;                        // degrees between chest and legs, at most
static const float k_hip_share = 0.35f;                 // of a lean: how far the pelvis goes along
static const float k_squat = 0.35f, k_squat_max = 0.2f; // the pelvis goes back as the head goes down
static const float k_low = 0.25f;                       // the pelvis is never lower
// A player who is smaller than the Guardian, or sits, gets a smaller one, not one with bent knees: chest and legs go by how high the neck
// is at ease. Higher counts soon, a little lower after a while, much lower is ducking. The arms stay as long as they are.
static const float k_fit_least = 0.85f, k_fit_most = 1.08f, k_fit_up = 0.5f, k_fit_down = 6, k_duck = 0.12f;
static const float k_easy = 1.04f;                      // ... and no smaller than that asks for: straight legs don't walk
static const float k_feet_free = 0.18f, k_feet_time = 0.15f, k_feet_settle = 2.5f;  // how far the body leaves its feet before they follow; how fast
static const float k_clav = 22;                         // degrees a collarbone gives
static const float k_close = 0.12f;                     // a wrist nearer to the shoulder than this pushes the shoulder away
static const float k_soft = 0.93f, k_straight = 0.985f; // an arm is eased from here on, and is never straighter than this
static const float k_twist_free = 45, k_twist_give = 0.5f, k_roll = 50;  // a wrist's twist, degrees, and what the elbow does about it
static const float k_twist_most = 1200, k_roll_time = 0.2f;              // degrees a second; seconds
static const float k_near = 0.13f, k_far = 0.22f, k_grab = 0.12f;  // metres to take hold of what the game's hand holds, to let go; seconds
static const float k_there = 0.25f, k_gone = 0.32f;                // the same for a hand that is said to hold it
static const float k_lost = 0.25f;                      // a controller may be gone this long before anything is made of it

// ---- vectors and turns ----
static float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float len(const float a[3]) { return sqrtf(dot(a, a)); }
static void cross(const float a[3], const float b[3], float o[3]) {
    float t[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    memcpy(o, t, sizeof t);
}
static void sub(const float a[3], const float b[3], float o[3]) { for (int i = 0; i < 3; i++) o[i] = a[i] - b[i]; }
static void add(const float a[3], const float b[3], float k, float o[3]) { for (int i = 0; i < 3; i++) o[i] = a[i] + b[i] * k; }
static void mix(const float a[3], const float b[3], float t, float o[3]) { for (int i = 0; i < 3; i++) o[i] = a[i] + (b[i] - a[i]) * t; }
static int unit(float v[3]) {
    float l = len(v);
    if (!(l > 1e-6f)) return 0;
    for (int i = 0; i < 3; i++) v[i] /= l;
    return 1;
}
static float clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float wrap(float a) {
    a = fmodf(a, 2 * k_pi);
    return a > k_pi ? a - 2 * k_pi : a < -k_pi ? a + 2 * k_pi : a;
}
static float ease(float t) { t = clamp(t, 0, 1); return t * t * (3 - 2 * t); }
static float part(float dt, float time) { return dt > 0 ? 1 - expf(-dt / time) : 0; }

static void qmul(const float a[4], const float b[4], float o[4]) {
    float t[4] = {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                  a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    memcpy(o, t, sizeof t);
}
static void qinv(const float a[4], float o[4]) { o[0] = -a[0]; o[1] = -a[1]; o[2] = -a[2]; o[3] = a[3]; }
static void qnorm(float q[4]) {
    float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (l > 1e-9f) for (int i = 0; i < 4; i++) q[i] /= l;
    else { q[0] = q[1] = q[2] = 0; q[3] = 1; }
}
static void rot(const float q[4], const float v[3], float o[3]) {
    float t[3], u[3];
    cross(q, v, t);
    cross(q, t, u);
    float r[3] = {v[0] + 2 * (q[3] * t[0] + u[0]), v[1] + 2 * (q[3] * t[1] + u[1]), v[2] + 2 * (q[3] * t[2] + u[2])};
    memcpy(o, r, sizeof r);
}
static void qmix(const float a[4], const float b[4], float t, float o[4]) {
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], r[4];
    for (int i = 0; i < 4; i++) r[i] = a[i] + ((d < 0 ? -b[i] : b[i]) - a[i]) * t;
    qnorm(r);
    memcpy(o, r, sizeof r);
}
static void about(const float axis[3], float a, float o[4]) {
    float s = sinf(a * 0.5f);
    o[0] = axis[0] * s; o[1] = axis[1] * s; o[2] = axis[2] * s; o[3] = cosf(a * 0.5f);
}
static void yaw_turn(float a, float o[4]) { o[0] = o[1] = 0; o[2] = sinf(a * 0.5f); o[3] = cosf(a * 0.5f); }
static void arc(const float a[3], const float b[3], float o[4]) {  // the shortest turn from one direction to another
    float d = dot(a, b);
    if (d < -0.9999f) {  // half a turn: about anything across
        float x[3] = {1, 0, 0}, y[3] = {0, 1, 0}, axis[3];
        cross(a, fabsf(a[0]) < 0.7f ? x : y, axis);
        unit(axis);
        about(axis, k_pi, o);
        return;
    }
    cross(a, b, o);
    o[3] = 1 + d;
    qnorm(o);
}
static void axes(const float x[3], const float y[3], const float z[3], float q[4]) {  // the turn that takes the axes to these
    float m[3][3] = {{x[0], x[1], x[2]}, {y[0], y[1], y[2]}, {z[0], z[1], z[2]}}, tr = m[0][0] + m[1][1] + m[2][2];
    if (tr > 0) {
        float s = sqrtf(tr + 1) * 2;
        q[3] = s / 4; q[0] = (m[1][2] - m[2][1]) / s; q[1] = (m[2][0] - m[0][2]) / s; q[2] = (m[0][1] - m[1][0]) / s;
    } else {
        int i = m[1][1] > m[0][0], j, k;
        if (m[2][2] > m[i][i]) i = 2;
        j = (i + 1) % 3; k = (i + 2) % 3;
        float s = sqrtf(fmaxf(1 + m[i][i] - m[j][j] - m[k][k], 1e-9f)) * 2;
        q[i] = s / 4; q[j] = (m[i][j] + m[j][i]) / s; q[k] = (m[i][k] + m[k][i]) / s; q[3] = (m[j][k] - m[k][j]) / s;
    }
    qnorm(q);
}
static int frame(const float along[3], const float side[3], float q[4]) {  // x along the first, y as near the second as it can be
    float x[3], y[3], z[3];
    memcpy(x, along, 12);
    if (!unit(x)) return 0;
    add(side, x, -dot(side, x), y);
    if (!unit(y)) return 0;
    cross(x, y, z);
    axes(x, y, z, q);
    return 1;
}
static int turn_between(const float a0[3], const float b0[3], const float a1[3], const float b1[3], float q[4]) {  // takes the frame of the first two to that of the others
    float f0[4], f1[4];
    if (!frame(a0, b0, f0) || !frame(a1, b1, f1)) return 0;
    qinv(f0, f0);
    qmul(f1, f0, q);
    return 1;
}
// How far a turn goes about an axis, -pi to pi. sure: 1 for a turn about nothing else, 0 for half a turn across, where that is no question
static float twist_of(const float q[4], const float axis[3], float* sure) {
    float s = q[0] * axis[0] + q[1] * axis[1] + q[2] * axis[2];
    *sure = s * s + q[3] * q[3];
    return wrap(2 * atan2f(s, q[3]));
}

void body_mul(const BodyXf* a, const BodyXf* b, BodyXf* out) {
    BodyXf r;
    float v[3];
    qmul(a->q, b->q, r.q);
    rot(a->q, b->p, v);
    add(a->p, v, a->s, r.p);
    r.s = a->s * b->s;
    *out = r;
}
void body_inv(const BodyXf* a, BodyXf* out) {
    BodyXf r;
    float v[3];
    qinv(a->q, r.q);
    rot(r.q, a->p, v);
    r.s = a->s != 0 ? 1 / a->s : 1;
    for (int i = 0; i < 3; i++) r.p[i] = -v[i] * r.s;
    *out = r;
}
static int finite3(const float v[3]) { return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]); }
int body_sane(const BodyXf* x) {
    float l = x->q[0] * x->q[0] + x->q[1] * x->q[1] + x->q[2] * x->q[2] + x->q[3] * x->q[3];
    return finite3(x->p) && isfinite(x->s) && l > 0.9f && l < 1.1f && x->s > 1e-4f && x->s < 100 && len(x->p) < 1e5f;
}

// ---- the skeleton ----
static uint32_t hash(const char* s) {
    uint32_t h = 0x811C9DC5u;
    for (; *s; s++) h = (h * 0x01000193u) ^ (uint8_t)*s;
    return h;
}
static const char* const k_middle[] = {"b_pedestal", "b_pelvis", "b_spine_1", "b_spine_2", "b_spine_3", "b_neck_1", "b_neck_2", "b_head"};
static const char* const k_sides[] = {"eye", "thigh", "calf", "foot", "toe", "clav", "upperarm", "shoulder_twist_fixup", "forearm", "wrist_twist_fixup", "hand", "grip"};
static const char* const k_fingers[] = {"thumb", "index", "middle", "ring", "pinky"};
uint32_t body_name(int bone) {
    char name[48] = "";
    if (bone < 0 || bone >= B_NAMED) return 0;
    if (bone < B_EYE) return hash(k_middle[bone]);
    int side, n;
    strcpy(name, "b_l_");
    if (bone < B_FINGER) {
        side = (bone - B_EYE) & 1;
        strcat(name, k_sides[(bone - B_EYE) / 2]);
    } else {
        side = (bone - B_FINGER) / 15;
        n = (bone - B_FINGER) % 15;
        strcat(name, k_fingers[n / 3]);
        char end[3] = {'_', (char)('1' + n % 3), 0};
        strcat(name, end);
    }
    if (side == RIGHT) name[2] = 'r';
    return hash(name);
}
static const BodyXf* rest_of(const BodySkeleton* s, int bone) { return &s->rest[s->at[bone]]; }
static float apart(const BodySkeleton* s, int a, int b) {
    float d[3];
    sub(rest_of(s, a)->p, rest_of(s, b)->p, d);
    return len(d);
}
int body_measure(BodySkeleton* s, const char** why) {
    const char* no = NULL;
    for (int i = 0; i < s->count && !no; i++) {
        if (!body_sane(&s->rest[i])) no = "a bone at rest is nowhere";
        if (s->parent[i] >= i) no = "a bone comes before the one it hangs on";
    }
    for (int i = 0; i < B_NAMED && !no; i++) if (s->at[i] < 0 || s->at[i] >= s->count) no = "a bone is missing";
    if (!no) {
        s->upper = apart(s, B_UPPER, B_FORE);
        s->fore = apart(s, B_FORE, B_HAND);
        s->thigh = apart(s, B_THIGH, B_CALF);
        s->calf = apart(s, B_CALF, B_FOOT);
        s->back = apart(s, B_PELVIS, B_NECK1);
        float mid[3], eye[3];
        mix(rest_of(s, B_EYE)->p, rest_of(s, B_EYE + 1)->p, 0.5f, mid);
        sub(mid, rest_of(s, B_HEAD)->p, eye);
        memcpy(s->eye, eye, sizeof eye);
        s->eye_height = mid[2];
        const float *l = rest_of(s, B_UPPER)->p, *r = rest_of(s, B_UPPER + 1)->p, *hip = rest_of(s, B_PELVIS)->p, *neck = rest_of(s, B_NECK1)->p;
        // Standing upright, left on the left, both arms alike, and of a size a body has beside its own eyes
        float k = s->eye_height;
        if (!(k > 0.1f) || neck[2] < hip[2] + 0.1f * k || mid[2] < neck[2]) no = "it doesn't stand upright";
        else if (l[1] - r[1] < 0.05f * k || fabsf(l[2] - r[2]) > 0.05f * k) no = "its shoulders aren't left and right";
        else if (s->upper < 0.05f * k || s->fore < 0.05f * k || s->upper + s->fore > k || s->thigh < 0.1f * k || s->calf < 0.1f * k || s->thigh + s->calf > k) no = "its limbs have no length a limb has";
        else if (fabsf(apart(s, B_UPPER + 1, B_FORE + 1) - s->upper) > 0.05f * k) no = "its arms aren't alike";
    }
    if (why) *why = no;
    return !no;
}
int body_skeleton(BodySkeleton* s, int count, const uint32_t* name, const int16_t* parent, const BodyXf* rest, const char** why) {
    memset(s, 0, sizeof *s);
    if (count < B_NAMED || count > BODY_BONES) {
        if (why) *why = "not as many bones as a Guardian has";
        return 0;
    }
    s->count = count;
    memcpy(s->parent, parent, (size_t)count * sizeof *parent);
    memcpy(s->rest, rest, (size_t)count * sizeof *rest);
    for (int b = 0; b < B_NAMED; b++) {
        uint32_t h = body_name(b);
        s->at[b] = -1;
        for (int i = 0; i < count; i++) if (name[i] == h) { s->at[b] = (int16_t)i; break; }
    }
    return body_measure(s, why);
}

// ---- one frame ----
typedef struct {
    BodyXf src[BODY_BONES];     // the game's pose, world axes
    uint8_t set[BODY_BONES];    // solved here; the others hang on their parent as they do in src
    float spine[4], spine_at[3];  // the chest: its turn from rest, and where spine 3 is
    float body;                   // the size of chest and legs
} Work;

static void place(const BodySkeleton* s, Work* w, BodyXf* out, int bone, const float turn[4], const float at[3], float size) {  // turn: from the rest pose
    int i = s->at[bone];
    qmul(turn, s->rest[i].q, out[i].q);
    memcpy(out[i].p, at, 12);
    out[i].s = size;
    w->set[i] = 1;
}
static void from_rest(const BodySkeleton* s, int from, int to, const float turn[4], float size, const float at[3], float o[3]) {  // where a bone is that hangs from another one as at rest
    float d[3];
    sub(rest_of(s, to)->p, rest_of(s, from)->p, d);
    rot(turn, d, d);
    add(at, d, size, o);
}

static float fit_of(float stand) { return clamp(fmaxf(stand, fminf(stand * k_easy, 1)), k_fit_least, k_fit_most); }
static void torso(BodyState* st, const BodySkeleton* s, const BodyIn* in, Work* w, BodyXf* out) {
    float k = w->body = in->size * (st->live ? fit_of(st->stand) : 1), up[3], left[3], ahead[3], head_q[4], head[3], v[3];
    memcpy(ahead, in->ahead, 12);
    unit(ahead);
    add(in->up, ahead, -dot(in->up, ahead), up);
    unit(up);
    cross(up, ahead, left);
    axes(ahead, left, up, head_q);
    rot(head_q, s->eye, v);
    add(in->eye, v, -k, head);

    // The chest's yaw. The head's is read from its left side: looking straight down is no turn.
    float aim = hypotf(left[0], left[1]) > 0.3f ? atan2f(-left[0], left[1]) : in->base + st->chest;
    if (in->hand[LEFT].seen && in->hand[RIGHT].seen) {
        float m[3];
        mix(in->hand[LEFT].at, in->hand[RIGHT].at, 0.5f, m);
        sub(m, head, m);
        float out_there = hypotf(m[0], m[1]) / k;
        aim += k_hands * ease((out_there - 0.15f) / 0.25f) * clamp(wrap(atan2f(m[1], m[0]) - aim), -60 * k_deg, 60 * k_deg);
    }
    if (!st->live) st->chest = wrap(aim - in->base);
    float off = wrap(aim - in->base - st->chest), free = k_glance * k_deg;
    if (fabsf(off) > free) st->chest += (off - copysignf(free, off)) * part(in->dt, k_follow);
    st->chest = wrap(st->chest + off * part(in->dt, in->speed > 1 ? k_settle * 0.3f : k_settle));
    float yaw = in->base + st->chest, fwd[3] = {cosf(yaw), sinf(yaw), 0}, set[3] = {fwd[0] * in->set_back, fwd[1] * in->set_back, 0.5f * in->set_back};
    add(head, set, -in->size, head);
    st->glance = wrap(aim - yaw);

    // From the head down to the neck's foot: the neck takes part of the head's turn. How the chest leans depends on where that is, so twice.
    float chest[4], neck1[4], neck2[4], at2[3], at1[3], hip[3] = {0};
    yaw_turn(yaw, chest);
    float spine0[3], full = s->back * k;
    sub(rest_of(s, B_NECK1)->p, rest_of(s, B_PELVIS)->p, spine0);
    for (int pass = 0; pass < 2; pass++) {
        qmix(chest, head_q, 0.66f, neck2);
        qmix(chest, head_q, 0.33f, neck1);
        from_rest(s, B_HEAD, B_NECK2, neck2, k, head, at2);
        from_rest(s, B_NECK2, B_NECK1, neck1, k, at2, at1);
        if (!pass) {
            float high = at1[2] / (rest_of(s, B_NECK1)->p[2] * in->size), more = high - st->stand;
            if (!st->live) st->stand = high > k_fit_least && high < k_fit_most ? high : 1;
            else if (more > -k_duck) st->stand += more * part(in->dt, more > 0 ? k_fit_up : k_fit_down);
            if (!st->live) {  // the first time: with the size found just now
                k = w->body = in->size * fit_of(st->stand);
                full = s->back * k;
                add(in->eye, v, -k, head);
                add(head, set, -in->size, head);
                from_rest(s, B_HEAD, B_NECK2, neck2, k, head, at2);
                from_rest(s, B_NECK2, B_NECK1, neck1, k, at2, at1);
            }
        }
        float drop = rest_of(s, B_NECK1)->p[2] * k - at1[2], back = clamp(k_squat * (drop - 0.1f * k), 0, k_squat_max * k);
        float stand[3], still[4], d[3];
        yaw_turn(yaw, still);
        rot(still, spine0, d);                                            // upright, the neck is this far from the pelvis
        for (int i = 0; i < 2; i++) stand[i] = st->feet[i] + k_hip_share * (at1[i] - d[i] * k - st->feet[i]) - back * fwd[i];
        float side[3] = {at1[0] - stand[0], at1[1] - stand[1], 0}, l = len(side), most = 0.85f * full;
        if (l > most) { side[0] *= most / l; side[1] *= most / l; l = most; }
        float high = sqrtf(fmaxf(full * full - l * l, 0));
        if (at1[2] - high < k_low * k) {                                  // near the ground: bent over instead
            high = clamp(at1[2] - k_low * k, 0.2f * full, full);
            float want = sqrtf(fmaxf(full * full - high * high, 0));
            if (l > 0.05f * k) { side[0] *= want / l; side[1] *= want / l; }
            else { side[0] = fwd[0] * want; side[1] = fwd[1] * want; }
        }
        side[2] = high;
        unit(side);
        float lean[4], upright[3];
        memcpy(upright, d, 12);
        unit(upright);
        arc(upright, side, lean);
        qmul(lean, still, chest);
        // The legs face where the game has them. Pelvis and lower spine make up for the difference, as far as a waist goes.
        rot(chest, spine0, d);
        add(at1, d, -k, hip);
    }
    float body = atan2f(2 * (in->turn[3] * in->turn[2] + in->turn[0] * in->turn[1]), 1 - 2 * (in->turn[1] * in->turn[1] + in->turn[2] * in->turn[2]));
    float round = clamp(wrap(body - yaw), -k_waist * k_deg, k_waist * k_deg) * 0.5f, q[4], p[3], below[3];
    static const int chain[4] = {B_SPINE3, B_SPINE2, B_SPINE1, B_PELVIS};
    float axis[3];
    rot(chest, spine0, axis);
    unit(axis);
    memcpy(p, at1, 12);
    for (int i = 0, above = B_NECK1; i < 4; above = chain[i++]) {
        float more[4];
        about(axis, round * (float)i / 3, more);
        qmul(more, chest, q);
        from_rest(s, above, chain[i], q, k, p, below);
        memcpy(p, below, 12);
        place(s, w, out, chain[i], q, p, k);
        if (!i) { memcpy(w->spine, q, 16); memcpy(w->spine_at, p, 12); }
    }
    memcpy(hip, p, 12);
    place(s, w, out, B_NECK1, neck1, at1, k);
    place(s, w, out, B_NECK2, neck2, at2, k);
    place(s, w, out, B_HEAD, head_q, head, k);

    // The feet: the game's, moved along when the body has left them behind.
    float upright[4], d[3];
    yaw_turn(yaw, upright);
    rot(upright, rest_of(s, B_NECK1)->p, d);
    float gone[2] = {at1[0] - d[0] * k - st->feet[0], at1[1] - d[1] * k - st->feet[1]}, far = hypotf(gone[0], gone[1]);
    float room = k_feet_free * k * clamp(1 - in->speed, 0.2f, 1);
    if (!st->live) { st->feet[0] += gone[0]; st->feet[1] += gone[1]; }
    else for (int i = 0; i < 2; i++) st->feet[i] += gone[i] * ((far > room ? 1 - room / far : 0) * part(in->dt, k_feet_time) + part(in->dt, k_feet_settle));

    float over = wrap(body - yaw), fix[4];
    over = fabsf(over) > k_waist * k_deg ? copysignf(k_waist * k_deg, over) - over : 0;
    yaw_turn(over, fix);
    for (int side = 0; side < 2; side++) {
        const BodyXf *g_hip = &w->src[s->at[B_THIGH + side]], *g_knee = &w->src[s->at[B_CALF + side]], *g_foot = &w->src[s->at[B_FOOT + side]];
        float from[3], foot[3], line[3], pole[3], knee_way[3], front[3], a = s->thigh * k, b = s->calf * k;
        from_rest(s, B_PELVIS, B_THIGH + side, q, k, hip, from);
        rot(fix, g_foot->p, foot);
        foot[0] += st->feet[0];
        foot[1] += st->feet[1];
        sub(foot, from, line);
        float l = len(line), longest = 0.995f * (a + b), least = fabsf(a - b) + 0.02f * k;
        if (l > longest || l < least) {                                   // up on the toes; or sitting on the heel
            if (!unit(line)) line[2] = -1;
            l = clamp(l, least, longest);
            add(from, line, l, foot);
        } else for (int i = 0; i < 3; i++) line[i] /= l;
        // The knee: where the game's points, and ahead
        mix(g_hip->p, g_foot->p, 0.5f, knee_way);
        sub(g_knee->p, knee_way, knee_way);
        rot(fix, knee_way, knee_way);
        rot(fix, (float[3]){cosf(body), sinf(body), 0}, front);
        for (int i = 0; i < 3; i++) pole[i] = knee_way[i] / (0.1f * k) + front[i] * 0.6f;
        add(pole, line, -dot(pole, line), pole);
        if (!unit(pole)) { memcpy(pole, front, 12); }
        float c = clamp((a * a + l * l - b * b) / (2 * a * l), -1, 1), knee[3], t0[3], c0[3], t1[3], c1[3], n0[3], n1[3], turn[4];
        add(from, line, a * c, knee);
        add(knee, pole, a * sqrtf(1 - c * c), knee);
        sub(rest_of(s, B_CALF + side)->p, rest_of(s, B_THIGH + side)->p, t0);
        sub(rest_of(s, B_FOOT + side)->p, rest_of(s, B_CALF + side)->p, c0);
        cross((float[3]){1, 0, 0}, t0, n0);                                // the hinge at rest: across, the knee ahead
        sub(knee, from, t1);
        sub(foot, knee, c1);
        cross(pole, line, n1);
        if (turn_between(t0, n0, t1, n1, turn)) place(s, w, out, B_THIGH + side, turn, from, k);
        if (turn_between(c0, n0, c1, n1, turn)) place(s, w, out, B_CALF + side, turn, knee, k);
        int i = s->at[B_FOOT + side];
        qmul(fix, g_foot->q, out[i].q);
        memcpy(out[i].p, foot, 12);
        out[i].s = g_foot->s;
        w->set[i] = 1;
    }
}

typedef struct { float p[3], q[4]; } Goal;  // of a hand's bone

static void grip_goal(const BodySkeleton* s, const BodyHand* h, int side, float k, Goal* g) {  // the hand whose grip is the controller's
    float y[3], z[3], x[3], q[4], back[4], d[3];
    memcpy(x, h->ahead, 12);
    unit(x);
    add(h->up, x, -dot(h->up, x), z);
    if (!unit(z)) { z[0] = z[1] = 0; z[2] = 1; }
    cross(z, x, y);
    axes(x, y, z, q);
    const BodyXf *grip = rest_of(s, B_GRIP + side), *hand = rest_of(s, B_HAND + side);
    qinv(grip->q, back);
    qmul(q, back, q);                 // from rest to now
    qmul(q, hand->q, g->q);
    sub(hand->p, grip->p, d);
    rot(q, d, d);
    add(h->at, d, k, g->p);
}
static void grip_place(const BodySkeleton* s, const BodyXf* hand, int side, float k, float o[3]) {  // where the grip is of a hand that is somewhere
    float back[4], turn[4], d[3];
    qinv(rest_of(s, B_HAND + side)->q, back);
    qmul(hand->q, back, turn);
    sub(rest_of(s, B_GRIP + side)->p, rest_of(s, B_HAND + side)->p, d);
    rot(turn, d, d);
    add(hand->p, d, k, o);
}
static void at_ease(const BodySkeleton* s, const Work* w, int side, float k, Goal* g) {  // an arm nobody holds: by the side
    float shoulder[3], down[3] = {0.12f, side ? -0.1f : 0.1f, -1}, along[3], turn[4];
    from_rest(s, B_SPINE3, B_UPPER + side, w->spine, w->body, w->spine_at, shoulder);
    rot(w->spine, down, down);
    unit(down);
    add(shoulder, down, 0.94f * (s->upper + s->fore) * k, g->p);
    sub(rest_of(s, B_HAND + side)->p, rest_of(s, B_FORE + side)->p, along);
    rot(w->spine, along, along);
    unit(along);
    arc(along, down, turn);
    qmul(turn, w->spine, turn);
    qmul(turn, rest_of(s, B_HAND + side)->q, g->q);
}

// Which way the elbow goes, for a reach (a direction, and how far) of a chest turned like this: right for a hand held low before the body, and
// from there carried along with the reach. The one direction where that has no answer is up and behind the shoulder.
static void elbow_way(const float chest[4], int side, const float reach[3], float far, float o[3]) {
    float s = side ? -1.0f : 1.0f, r0[3] = {0.75f, 0, -0.66f}, e0[3] = {-0.25f, 0.55f * s, -0.8f}, q[4], to[3];
    unit(r0);
    add(e0, r0, -dot(e0, r0), e0);
    unit(e0);
    rot(chest, r0, r0);
    rot(chest, e0, e0);
    for (int i = 0; i < 3; i++) to[i] = reach[i] * far + r0[i] * 0.15f;  // close to the shoulder a direction means little
    if (!unit(to)) memcpy(to, r0, 12);
    arc(r0, to, q);
    rot(q, e0, o);
    add(o, reach, -dot(o, reach), o);
    unit(o);
}

static void arm(BodyState* st, const BodySkeleton* s, Work* w, BodyXf* out, int side, const Goal* g, float k, float dt) {
    float joint[3], v0[3], to[3], shoulder[3], turn[4], clav[4], v[3], a = s->upper * k, b = s->fore * k;
    // The collarbone
    from_rest(s, B_SPINE3, B_CLAV + side, w->spine, w->body, w->spine_at, joint);
    sub(rest_of(s, B_UPPER + side)->p, rest_of(s, B_CLAV + side)->p, v0);
    rot(w->spine, v0, v0);
    add(joint, v0, w->body, shoulder);
    sub(g->p, shoulder, v);
    float need = len(v) / (a + b);
    sub(g->p, joint, to);
    memcpy(turn, (float[4]){0, 0, 0, 1}, 16);
    if (unit(v0) && unit(to)) {
        float above[3], between = acosf(clamp(dot(v0, to), -1, 1)), give = ease((need - 0.7f) / 0.35f) * k_clav * k_deg;
        rot(w->spine, (float[3]){0, 0, 1}, above);
        give *= 1 - ease((-dot(above, to) - 0.5f) / 0.35f);  // an arm that hangs pulls nothing down
        if (between > 1e-3f) {
            float whole[4], axis[3];
            cross(v0, to, axis);
            if (unit(axis)) { about(axis, fminf(give, between), whole); memcpy(turn, whole, 16); }
        }
    }
    qmul(turn, w->spine, clav);
    place(s, w, out, B_CLAV + side, clav, joint, w->body);
    from_rest(s, B_CLAV + side, B_UPPER + side, clav, w->body, joint, v);
    sub(v, shoulder, st->clav[side]);
    memcpy(shoulder, v, 12);

    // Two bones and the hand where it is. Towards straight the bones grow a little, so that the elbow never snaps.
    float line[3], way[3];
    sub(g->p, shoulder, line);
    float l = len(line);
    if (!unit(line)) memcpy(line, (float[3]){0, 0, -1}, 12);
    float close = fmaxf(k_close * k, fabsf(a - b) + 0.02f * k);
    if (l < close) {
        l = close / 2 + l * l / (2 * close);
        add(g->p, line, -l, shoulder);
        sub(shoulder, v, line);
        add(st->clav[side], line, 1, st->clav[side]);
        sub(g->p, shoulder, line);
        unit(line);
    }
    float x = l / (a + b), soft = x < k_soft ? x : k_soft + (k_straight - k_soft) * (1 - expf(-(x - k_soft) / (k_straight - k_soft)));
    float grow = x / soft;
    a *= grow; b *= grow;
    st->stretch[side] = grow;
    elbow_way(w->spine, side, line, l / k, way);
    float c = clamp((a * a + l * l - b * b) / (2 * a * l), -1, 1), high = sqrtf(1 - c * c), hand_turn[4], back[4];
    float u0[3], f0[3], n0[3], elbow[3], u1[3], f1[3], n1[3], upper[4], fore[4], axis[3], rel[4], twist = 0, sure;
    qinv(rest_of(s, B_HAND + side)->q, back);
    qmul(g->q, back, hand_turn);
    sub(rest_of(s, B_FORE + side)->p, rest_of(s, B_UPPER + side)->p, u0);
    sub(rest_of(s, B_HAND + side)->p, rest_of(s, B_FORE + side)->p, f0);
    cross(u0, f0, n0);
    memcpy(axis, f0, 12);
    unit(axis);
    for (int pass = 0; pass < 2; pass++) {
        if (pass) {  // the elbow goes out of its place for a wrist that is twisted far
            float most = fabsf(twist) - k_twist_free * k_deg, want = most > 0 ? copysignf(fminf(most * k_twist_give, k_roll * k_deg), twist) : 0;
            if (!st->live) st->roll[side] = want;
            st->roll[side] += (want - st->roll[side]) * part(dt, k_roll_time);
            about(line, st->roll[side], turn);
            rot(turn, way, way);
        }
        add(shoulder, line, a * c, elbow);
        add(elbow, way, a * high, elbow);
        sub(elbow, shoulder, u1);
        sub(g->p, elbow, f1);
        cross(u1, f1, n1);
        if (!turn_between(u0, n0, u1, n1, upper)) memcpy(upper, clav, 16);
        if (!turn_between(f0, n0, f1, n1, fore)) memcpy(fore, upper, 16);
        qinv(fore, rel);
        qmul(rel, hand_turn, rel);
        twist = twist_of(rel, axis, &sure);
        // Past half a turn it goes on the way it was going, a little
        if (st->live) {
            float was = st->swing[side];
            if (twist - was > k_pi) twist -= 2 * k_pi;
            if (twist - was < -k_pi) twist += 2 * k_pi;
            if (fabsf(twist) > 215 * k_deg) twist = wrap(twist);
            twist = was + (twist - was) * ease(sure / 0.2f);
        }
    }
    if (st->live) twist = clamp(twist, st->swing[side] - k_twist_most * k_deg * dt, st->swing[side] + k_twist_most * k_deg * dt);
    st->swing[side] = twist;
    place(s, w, out, B_UPPER + side, upper, shoulder, k);
    place(s, w, out, B_FORE + side, fore, elbow, k);
    int h = s->at[B_HAND + side];
    memcpy(out[h].q, g->q, 16);
    memcpy(out[h].p, g->p, 12);
    out[h].s = k;
    w->set[h] = 1;
    // The two bones that keep skin from wringing: the shoulder's goes with the arm but doesn't turn about it, the wrist's turns with the hand
    rot(clav, u0, v);
    unit(v);
    unit(u1);
    arc(v, u1, turn);
    qmul(turn, clav, turn);
    from_rest(s, B_UPPER + side, B_SHOULDER_TWIST + side, upper, k, shoulder, v);
    place(s, w, out, B_SHOULDER_TWIST + side, turn, v, k);
    about(axis, twist, turn);
    qmul(fore, turn, turn);
    from_rest(s, B_HAND + side, B_WRIST_TWIST + side, turn, k, g->p, v);
    place(s, w, out, B_WRIST_TWIST + side, turn, v, k);
}

static void fingers(const BodyState* st, const BodySkeleton* s, const BodyIn* in, Work* w, BodyXf* out, int side) {
    const BodyXf *hand = rest_of(s, B_HAND + side), *held = in->held[side];
    const BodyXf now = out[s->at[B_HAND + side]];
    const BodyHand* h = &st->last[side];
    float along[3], across[3], palm[3], hinge[3], t = ease(st->hold[side]);
    int index = B_FINGER + 15 * side + 3, middle = index + 3, pinky = index + 9;
    sub(rest_of(s, middle)->p, hand->p, along);
    sub(rest_of(s, index)->p, rest_of(s, pinky)->p, across);
    if (side) cross(across, along, palm);
    else cross(along, across, palm);
    cross(along, palm, hinge);
    unit(hinge);
    static const float bend[3] = {50, 65, 40};
    BodyXf grip, held_back;
    if (held) body_inv(&held[s->at[B_HAND + side]], &held_back);
    for (int f = 0; f < 5; f++) {
        float curl = st->had[side] ? f == 1 ? h->trigger : h->squeeze : 0.1f, turn[4] = {0, 0, 0, 1}, at[3] = {0};
        for (int j = 0; j < 3; j++) {
            int b = B_FINGER + 15 * side + 3 * f + j, i = s->at[b];
            const BodyXf* r = &s->rest[i];
            // In the hand at rest: each joint turned about the hinge on top of the one before
            float d[3], q[4], more[4];
            sub(r->p, j ? s->rest[s->at[b - 1]].p : hand->p, d);
            rot(turn, d, d);
            add(at, d, 1, at);
            about(hinge, (0.1f + 0.9f * clamp(curl, 0, 1)) * bend[j] * k_deg * (f ? 1 : 0.3f), more);
            qmul(more, turn, turn);
            BodyXf x = {.s = 1};
            qinv(hand->q, q);
            rot(q, at, x.p);
            qmul(q, turn, x.q);
            qmul(x.q, r->q, x.q);
            if (held) {
                body_mul(&held_back, &held[i], &grip);
                mix(x.p, grip.p, t, x.p);
                qmix(x.q, grip.q, t, x.q);
            }
            body_mul(&now, &x, &out[i]);
            w->set[i] = 1;
        }
    }
}

static void hand_state(BodyState* st, const BodySkeleton* s, const BodyIn* in, int side) {
    const BodyHand* h = &in->hand[side];
    float back[4], way[4];
    yaw_turn(-in->base, back);
    yaw_turn(in->base, way);
    if (h->seen && finite3(h->at) && finite3(h->ahead) && finite3(h->up)) {
        BodyHand* l = &st->last[side];
        *l = *h;
        sub(h->at, in->eye, l->at);
        rot(back, l->at, l->at);
        rot(back, h->ahead, l->ahead);
        rot(back, h->up, l->up);
        st->had[side] = 1;
        st->lost[side] = 0;
    } else st->lost[side] += in->dt;
    int how = in->holds[side], want = how == HOLDS;
    if (!in->held[side]) want = 0;
    else if (!st->had[side] || st->lost[side] > k_lost) want = 1;  // nobody's hand: the game's
    else if (how == HOLDS_NEAR || how == HOLDS_THERE) {
        float p[3], q[3];
        grip_place(s, &in->held[side][s->at[B_HAND + side]], side, in->size, p);
        rot(way, st->last[side].at, q);
        add(q, in->eye, 1, q);
        sub(p, q, q);
        want = len(q) < (st->hold[side] > 0.5f ? how == HOLDS_NEAR ? k_far : k_gone : how == HOLDS_NEAR ? k_near : k_there) * in->size;
    }
    if (!st->live) st->hold[side] = (float)want;
    st->hold[side] = clamp(st->hold[side] + (want ? 1.0f : -1.0f) * in->dt / k_grab, 0, 1);
}

static void arms(BodyState* st, const BodySkeleton* s, const BodyIn* in, Work* w, BodyXf* out, float dt) {
    float way[4];
    yaw_turn(in->base, way);
    for (int side = 0; side < 2; side++) {
        Goal g;
        const BodyXf* held = in->held[side] ? &in->held[side][s->at[B_HAND + side]] : NULL;
        if (held && !body_sane(held)) held = NULL;
        if (st->had[side]) {
            BodyHand h = st->last[side];
            rot(way, h.at, h.at);
            add(h.at, in->eye, 1, h.at);
            rot(way, h.ahead, h.ahead);
            rot(way, h.up, h.up);
            grip_goal(s, &h, side, in->size, &g);
        } else at_ease(s, w, side, in->size, &g);
        if (held) {
            float t = ease(st->hold[side]);
            mix(g.p, held->p, t, g.p);
            qmix(g.q, held->q, t, g.q);
        }
        arm(st, s, w, out, side, &g, in->size, dt);
        fingers(st, s, in, w, out, side);
    }
}

// What isn't solved hangs on its parent, as it does in the game's pose (toes, a face), or, on the arms, as at rest.
static void hang(const BodySkeleton* s, const Work* w, const uint8_t* only, BodyXf* out) {
    for (int i = 0; i < s->count; i++) {
        int p = s->parent[i];
        if (w->set[i] || (only && !only[i])) continue;
        BodyXf up, rel;
        const BodyXf* from = only ? s->rest : w->src;
        if (p < 0) { out[i] = w->src[i]; continue; }
        body_inv(&from[p], &up);
        body_mul(&up, &from[i], &rel);
        body_mul(&out[p], &rel, &out[i]);
    }
}
static int fill(const BodySkeleton* s, const BodyIn* in, Work* w) {
    memset(w->set, 0, sizeof w->set);
    BodyXf root = {.s = in->size};
    memcpy(root.q, in->turn, sizeof root.q);
    if (!body_sane(&root) || !finite3(in->eye) || !finite3(in->ahead) || !finite3(in->up) || !isfinite(in->base + in->set_back) || !(in->dt >= 0 && in->dt < 10)) return 0;
    if (!(len(in->ahead) > 0.5f) || !(len(in->up) > 0.5f)) return 0;
    for (int i = 0; i < s->count; i++) {
        const BodyXf* g = in->game && body_sane(&in->game[i]) ? &in->game[i] : &s->rest[i];
        body_mul(&root, g, &w->src[i]);
    }
    return 1;
}
int body_ik_step(BodyState* st, const BodySkeleton* s, const BodyIn* in, BodyXf* out) {
    Work w;
    if (!fill(s, in, &w)) return 0;
    BodyIn now = *in;
    now.dt = fminf(in->dt, 0.1f);
    torso(st, s, &now, &w, out);
    for (int side = 0; side < 2; side++) hand_state(st, s, &now, side);
    arms(st, s, &now, &w, out, now.dt);
    hang(s, &w, NULL, out);
    st->live = 1;
    for (int i = 0; i < s->count; i++) if (!body_sane(&out[i])) return 0;
    return 1;
}
void body_ik_arms(BodyState* st, const BodySkeleton* s, const BodyIn* in, BodyXf* out) {
    Work w;
    if (!fill(s, in, &w)) return;
    const BodyXf* chest = &out[s->at[B_SPINE3]];
    float back[4];
    qinv(rest_of(s, B_SPINE3)->q, back);
    qmul(chest->q, back, w.spine);
    memcpy(w.spine_at, chest->p, 12);
    w.body = chest->s;
    arms(st, s, in, &w, out, 0);
    // What hangs on an arm goes with it
    uint8_t on[BODY_BONES] = {0};
    for (int i = 0; i < s->count; i++) on[i] = i == s->at[B_CLAV] || i == s->at[B_CLAV + 1] || (s->parent[i] >= 0 && on[s->parent[i]]);
    hang(s, &w, on, out);
}
// The gun's own middle is the plane through the right hand's grip, along the barrel and up. The skeleton at rest is its own mirror image, so
// a hand's turn from rest, seen in the mirror, is the other hand's.
void body_ik_swap_hands(const BodySkeleton* s, BodyXf* bones) {
    static const int which[17] = {B_HAND, B_GRIP, B_FINGER, B_FINGER + 1, B_FINGER + 2, B_FINGER + 3, B_FINGER + 4, B_FINGER + 5, B_FINGER + 6, B_FINGER + 7,
                                  B_FINGER + 8, B_FINGER + 9, B_FINGER + 10, B_FINGER + 11, B_FINGER + 12, B_FINGER + 13, B_FINGER + 14};
    const BodyXf gun = bones[s->at[B_GRIP + RIGHT]];
    float back[4];
    qinv(gun.q, back);
    for (int n = 0; n < 17; n++) {
        int at[2] = {s->at[which[n]], s->at[which[n] + (n < 2 ? 1 : 15)]};
        const BodyXf was[2] = {bones[at[0]], bones[at[1]]};
        for (int side = 0; side < 2; side++) {
            const BodyXf* from = &was[!side];
            float q[4], d[3];
            qinv(s->rest[at[!side]].q, q);
            qmul(from->q, q, q);
            qmul(back, q, q);
            q[0] = -q[0]; q[2] = -q[2];
            qmul(gun.q, q, q);
            qmul(q, s->rest[at[side]].q, bones[at[side]].q);
            sub(from->p, gun.p, d);
            rot(back, d, d);
            d[1] = -d[1];
            rot(gun.q, d, d);
            add(gun.p, d, 1, bones[at[side]].p);
            bones[at[side]].s = from->s;
        }
    }
}
void body_ik_headless(const BodySkeleton* s, const BodyXf* in, BodyXf* out) {
    if (out != in) memcpy(out, in, (size_t)s->count * sizeof *out);
    float back[4], turn[4];
    const BodyXf* chest = &in[s->at[B_SPINE3]];
    qinv(rest_of(s, B_SPINE3)->q, back);
    qmul(chest->q, back, turn);
    uint8_t head[BODY_BONES] = {0};
    static const int neck[2] = {B_NECK1, B_NECK2};
    for (int n = 0; n < 2; n++) {
        int i = s->at[neck[n]];
        from_rest(s, B_SPINE3, neck[n], turn, chest->s, chest->p, out[i].p);
        qmul(turn, s->rest[i].q, out[i].q);
    }
    for (int i = 0; i < s->count; i++) {
        head[i] = i == s->at[B_HEAD] || (s->parent[i] >= 0 && head[s->parent[i]]);
        if (!head[i]) continue;
        memcpy(out[i].p, out[s->at[B_NECK2]].p, 12);
        out[i].s = chest->s * 0.001f;
    }
}

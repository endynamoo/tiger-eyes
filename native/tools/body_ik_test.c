// SPDX-License-Identifier: GPL-2.0-or-later
// The player's body under the headset (src/d1bodyik.c) on a made-up skeleton: whole numbers, the names the game's has.
#include "../src/d1bodyik.c"

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "body_made_up.h"

static BodySkeleton S;
static BodyXf g_out[BODY_BONES];

static void make(float size) {
    const char* why;
    made_up_body(size);
    assert(body_skeleton(&S, g_count, g_name, g_parent, g_rest, &why));
}

// ---- looking at a pose ----
static const BodyXf* at(int b) { return &g_out[S.at[b]]; }
static float gap(const float a[3], const float b[3]) {
    float d[3];
    sub(a, b, d);
    return len(d);
}
static float turned(const float a[4], const float b[4]) {  // degrees between two turns
    float i[4], r[4];
    qinv(a, i);
    qmul(i, b, r);
    return 2 * atan2f(sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]), fabsf(r[3])) / k_deg;
}
static float chest_yaw(void) {
    float back[4], t[4], x[3];
    qinv(rest_of(&S, B_SPINE3)->q, back);
    qmul(at(B_SPINE3)->q, back, t);
    rot(t, (float[3]){0, 1, 0}, x);
    return atan2f(-x[0], x[1]);
}
static void grip_of(int side, float p[3], float ahead[3], float up[3]) {
    rot(at(B_GRIP + side)->q, (float[3]){1, 0, 0}, ahead);
    rot(at(B_GRIP + side)->q, (float[3]){0, 0, 1}, up);
    memcpy(p, at(B_GRIP + side)->p, 12);
}

static BodyIn still(void) {  // standing, looking ahead, no hands
    BodyIn in = {.dt = 1.0f / 90, .ahead = {1, 0, 0}, .up = {0, 0, 1}, .turn = {0, 0, 0, 1}, .size = 1, .game = g_rest, .holds = {HOLDS_NEAR, HOLDS_NEAR}};
    mix(rest_of(&S, B_EYE)->p, rest_of(&S, B_EYE + 1)->p, 0.5f, in.eye);
    return in;
}
static void look(BodyIn* in, float yaw, float pitch) {
    in->ahead[0] = cosf(yaw) * cosf(pitch); in->ahead[1] = sinf(yaw) * cosf(pitch); in->ahead[2] = sinf(pitch);
    in->up[0] = -cosf(yaw) * sinf(pitch); in->up[1] = -sinf(yaw) * sinf(pitch); in->up[2] = cosf(pitch);
}
static void hold_at(BodyHand* h, float x, float y, float z) {
    *h = (BodyHand){.seen = 1, .at = {x, y, z}, .ahead = {1, 0, 0}, .up = {0, 0, 1}};
}
static float frand(float lo, float hi) { return lo + (hi - lo) * (float)rand() / (float)RAND_MAX; }

static void test_at_rest(void) {
    BodyState st = {0};
    BodyIn in = still();
    assert(body_ik_step(&st, &S, &in, g_out));
    static const int same[] = {B_PELVIS, B_SPINE1, B_SPINE2, B_SPINE3, B_NECK1, B_NECK2, B_HEAD, B_EYE, B_EYE + 1, B_FOOT, B_FOOT + 1, B_TOE, B_CLAV, B_CLAV + 1};
    for (unsigned i = 0; i < sizeof same / sizeof *same; i++) {
        assert(gap(at(same[i])->p, rest_of(&S, same[i])->p) < 0.012f);
        assert(turned(at(same[i])->q, rest_of(&S, same[i])->q) < 3.5f);
    }
    for (int side = 0; side < 2; side++) {
        assert(gap(at(B_CALF + side)->p, rest_of(&S, B_CALF + side)->p) < 0.05f);  // the knee, near enough: legs are all but straight
        assert(turned(at(B_THIGH + side)->q, rest_of(&S, B_THIGH + side)->q) < 10 && turned(at(B_CALF + side)->q, rest_of(&S, B_CALF + side)->q) < 10);
        assert(at(B_HAND + side)->p[2] < 0.65f * S.eye_height && fabsf(at(B_HAND + side)->p[1]) > 0.09f * S.eye_height);  // an arm nobody holds hangs down
    }
    // A bone nobody knows stays where the game has it
    assert(gap(g_out[2].p, g_rest[2].p) < 1e-5f);
}

static void test_lengths(const BodyState* st) {  // nothing but an arm that is reached for ever gets longer
    static const int pair[][2] = {{B_PELVIS, B_SPINE1}, {B_SPINE1, B_SPINE2}, {B_SPINE2, B_SPINE3}, {B_SPINE3, B_NECK1}, {B_NECK1, B_NECK2}, {B_NECK2, B_HEAD}, {B_SPINE3, B_CLAV},
                                  {B_CLAV, B_UPPER}, {B_PELVIS, B_THIGH}, {B_THIGH, B_CALF}, {B_CALF, B_FOOT}, {B_FOOT, B_TOE}, {B_CLAV + 1, B_UPPER + 1}, {B_THIGH + 1, B_CALF + 1}, {B_CALF + 1, B_FOOT + 1}};
    for (unsigned i = 0; i < sizeof pair / sizeof *pair; i++) {
        int side = pair[i][0] - B_CLAV;
        if ((side == 0 || side == 1) && gap(at(B_UPPER + side)->p, at(B_HAND + side)->p) < k_close + 0.01f) continue;  // (a wrist at the shoulder pushes that away)
        float size = pair[i][0] == B_FOOT || pair[i][0] == B_FOOT + 1 ? 1 : fit_of(st->stand);  // (the foot is the game's)
        assert(fabsf(gap(at(pair[i][0])->p, at(pair[i][1])->p) - size * apart(&S, pair[i][0], pair[i][1])) < 2e-3f);
    }
}

static void test_hands_are_exact(void) {
    BodyState st = {0};
    BodyIn in = still();
    srand(7);
    float worst = 0, longest = 1;
    for (int n = 0; n < 20000; n++) {
        if (n % 50 == 0) look(&in, frand(-3, 3), frand(-1.4f, 1.4f));
        for (int side = 0; side < 2; side++) {
            float yaw = in.base + st.chest, x = frand(-0.3f, 0.7f), y = frand(-0.7f, 0.7f), z = frand(-0.8f, 0.6f), a[3] = {frand(-1, 1), frand(-1, 1), frand(-1, 1)}, u[3] = {frand(-1, 1), frand(-1, 1), frand(-1, 1)};
            hold_at(&in.hand[side], in.eye[0] + x * cosf(yaw) - y * sinf(yaw), in.eye[1] + x * sinf(yaw) + y * cosf(yaw), in.eye[2] - 0.2f + z);
            if (unit(a)) memcpy(in.hand[side].ahead, a, 12);
            add(u, a, -dot(u, a), u);
            if (unit(u)) memcpy(in.hand[side].up, u, 12);
        }
        assert(body_ik_step(&st, &S, &in, g_out));
        for (int side = 0; side < 2; side++) {
            float p[3], x[3], z[3];
            grip_of(side, p, x, z);
            worst = fmaxf(worst, gap(p, in.hand[side].at));
            assert(dot(x, in.hand[side].ahead) > 0.99999f && dot(z, in.hand[side].up) > 0.99999f);
            // The arm is one arm: each bone ends where the next begins, stretched only when it has to be
            float u = gap(at(B_UPPER + side)->p, at(B_FORE + side)->p) / S.upper, f = gap(at(B_FORE + side)->p, at(B_HAND + side)->p) / S.fore;
            assert(fabsf(u - f) < 2e-3f || gap(at(B_UPPER + side)->p, at(B_HAND + side)->p) < 0.05f);
            float need = gap(at(B_UPPER + side)->p, at(B_HAND + side)->p) / (S.upper + S.fore);
            if (need < 0.9f && need > 0.1f) assert(u < 1.001f);
            if (need < 1.0f) longest = fmaxf(longest, u);
        }
        if (n % 97 == 0) test_lengths(&st);
    }
    printf("hands: at most %.5f m off, an arm in reach at most %.1f %% longer\n", worst, (longest - 1) * 100);
    assert(worst < 2e-4f && longest < 1.04f);
}

static void test_fingers(void) {  // a squeezed hand closes around its grip
    for (int side = 0; side < 2; side++) {
        float tip[2][5];
        for (int closed = 0; closed < 2; closed++) {
            BodyState st = {0};
            BodyIn in = still();
            hold_at(&in.hand[side], 0.4f, side ? -0.2f : 0.2f, 1.2f);
            in.hand[side].squeeze = in.hand[side].trigger = (float)closed;
            assert(body_ik_step(&st, &S, &in, g_out));
            for (int f = 1; f < 5; f++) tip[closed][f] = gap(at(B_FINGER + 15 * side + 3 * f + 2)->p, at(B_GRIP + side)->p);
        }
        for (int f = 1; f < 5; f++) assert(tip[1][f] < tip[0][f] - 0.02f);
    }
}

static void test_elbows(void) {
    // Held out before the body: under the line from shoulder to hand, and not inside of it
    for (int side = 0; side < 2; side++) {
        float y = side ? -1.0f : 1.0f;
        static const float where[][3] = {{0.4f, 0.2f, 1.2f}, {0.35f, 0.05f, 1.35f}, {0.3f, 0.25f, 1.05f}, {0.45f, 0.2f, 1.45f}, {0.25f, 0.1f, 1.5f}};
        for (unsigned i = 0; i < sizeof where / sizeof *where; i++) {
            BodyState st = {0};
            BodyIn in = still();
            hold_at(&in.hand[side], where[i][0], where[i][1] * y, where[i][2]);
            assert(body_ik_step(&st, &S, &in, g_out));
            float m[3];
            mix(at(B_UPPER + side)->p, at(B_HAND + side)->p, S.upper / (S.upper + S.fore), m);
            assert(at(B_FORE + side)->p[2] < m[2] - 0.02f);
            assert(at(B_FORE + side)->p[1] * y > m[1] * y - 0.02f);
        }
    }
    // Hands that wander about before the body, up over the shoulder, to the other side and to the hip: the elbow moves as an elbow, never at once
    float worst = 0, spin = 0, wring = 0;
    BodyState st = {0};
    BodyIn in = still();
    BodyXf was[BODY_BONES];
    for (int n = 0; n < 90 * 60; n++) {
        float t = (float)n / 90;
        look(&in, 0.5f * sinf(t * 0.7f), 0.6f * sinf(t * 0.9f));
        for (int side = 0; side < 2; side++) {
            float y = side ? -1.0f : 1.0f, p = t + (float)side * 1.3f;
            hold_at(&in.hand[side], 0.3f + 0.22f * sinf(p * 1.1f), y * (0.15f + 0.3f * sinf(p * 0.8f + 1)), 1.25f + 0.35f * sinf(p * 1.7f));
            float a = 1.2f * sinf(p * 0.6f), b = 0.8f * sinf(p * 0.5f + 2), r = 1.4f * sinf(p * 0.9f), f[3] = {cosf(a) * cosf(b), sinf(a) * cosf(b), sinf(b)}, u[3] = {-cosf(a) * sinf(b), -sinf(a) * sinf(b), cosf(b)}, q[4];
            about(f, r, q);
            rot(q, u, u);
            memcpy(in.hand[side].ahead, f, 12);
            memcpy(in.hand[side].up, u, 12);
        }
        assert(body_ik_step(&st, &S, &in, g_out));
        if (n) for (int side = 0; side < 2; side++) {
            if (gap(at(B_UPPER + side)->p, at(B_HAND + side)->p) < 0.15f) continue;  // no wrist gets there
            float moved = gap(at(B_FORE + side)->p, was[S.at[B_FORE + side]].p) * 90;
            worst = fmaxf(worst, moved);
            for (int b = 0; b < 4; b++) {
                static const int which[4] = {B_UPPER, B_FORE, B_SHOULDER_TWIST, B_WRIST_TWIST};
                float *most = b == 3 ? &wring : &spin;  // (the skin at a wrist that is turned further than one goes)
                *most = fmaxf(*most, turned(at(which[b] + side)->q, was[S.at[which[b] + side]].q));
            }
        }
        memcpy(was, g_out, sizeof was);
    }
    printf("elbows: at most %.1f m/s for hands of up to %.1f m/s, no bone more than %.1f degrees between two frames, a wrist's skin %.1f\n", worst, 0.8f, spin, wring);
    assert(worst < 3.0f && spin < 8 && wring < 20);
    // The wrist's own bone has all of the hand's turning about the forearm, so the skin wrings along the arm and not at the hand
    for (int n = 0; n < 50; n++) {
        BodyState a = {0};
        in = still();
        hold_at(&in.hand[n & 1], 0.4f, n & 1 ? -0.2f : 0.2f, 1.2f);
        float q[4], back[4], hand[4], wrist[4], axis[3], sure;
        about((float[3]){1, 0, 0}, frand(-1.5f, 1.5f), q);
        rot(q, in.hand[n & 1].up, in.hand[n & 1].up);
        assert(body_ik_step(&a, &S, &in, g_out));
        qinv(rest_of(&S, B_HAND + (n & 1))->q, back);
        qmul(at(B_HAND + (n & 1))->q, back, hand);
        qinv(rest_of(&S, B_WRIST_TWIST + (n & 1))->q, back);
        qmul(at(B_WRIST_TWIST + (n & 1))->q, back, wrist);
        qinv(wrist, wrist);
        qmul(wrist, hand, q);
        sub(rest_of(&S, B_HAND + (n & 1))->p, rest_of(&S, B_FORE + (n & 1))->p, axis);
        unit(axis);
        assert(fabsf(twist_of(q, axis, &sure)) < 0.5f * k_deg);
    }
    // A wrist turned far is met half way by the elbow
    for (int way = -1; way < 2; way += 2) {
        BodyState a = {0};
        in = still();
        hold_at(&in.hand[RIGHT], 0.4f, -0.2f, 1.2f);
        float q[4];
        about((float[3]){1, 0, 0}, 100 * k_deg * (float)way, q);
        assert(body_ik_step(&a, &S, &in, g_out));
        float before = a.swing[RIGHT];
        rot(q, in.hand[RIGHT].up, in.hand[RIGHT].up);
        for (int n = 0; n < 90; n++) assert(body_ik_step(&a, &S, &in, g_out));
        assert(fabsf(a.swing[RIGHT] - before) < 95 * k_deg && a.roll[RIGHT] * (a.swing[RIGHT]) > 0);
    }
}

static void test_chest(void) {
    BodyState st = {0};
    BodyIn in = still();
    assert(body_ik_step(&st, &S, &in, g_out));
    look(&in, 20 * k_deg, 0);  // a glance
    for (int n = 0; n < 18; n++) body_ik_step(&st, &S, &in, g_out);
    assert(fabsf(chest_yaw()) < 4 * k_deg);
    look(&in, 90 * k_deg, 0);  // a turn
    for (int n = 0; n < 45; n++) body_ik_step(&st, &S, &in, g_out);
    assert(chest_yaw() > 60 * k_deg && chest_yaw() < 90 * k_deg);
    for (int n = 0; n < 900; n++) body_ik_step(&st, &S, &in, g_out);
    assert(fabsf(chest_yaw() - 90 * k_deg) < 2 * k_deg);
    // Straight down is no turn, whichever way it is passed
    in = still();
    st = (BodyState){0};
    for (int n = 0; n < 200; n++) {
        look(&in, 0, -(60 + 0.2f * (float)n) * k_deg);
        assert(body_ik_step(&st, &S, &in, g_out));
        assert(fabsf(chest_yaw()) < 1 * k_deg);
    }
    // The stick turns the whole player: the chest doesn't lag behind that
    in = still();
    st = (BodyState){0};
    body_ik_step(&st, &S, &in, g_out);
    in.base = 45 * k_deg;
    look(&in, 45 * k_deg, 0);
    body_ik_step(&st, &S, &in, g_out);
    assert(fabsf(chest_yaw() - 45 * k_deg) < 1 * k_deg);
    // Both hands to the left take it along some way
    in = still();
    st = (BodyState){0};
    hold_at(&in.hand[LEFT], 0.1f, 0.5f, 1.2f);
    hold_at(&in.hand[RIGHT], 0.3f, 0.4f, 1.2f);
    for (int n = 0; n < 500; n++) body_ik_step(&st, &S, &in, g_out);
    assert(chest_yaw() > 12 * k_deg && chest_yaw() < 40 * k_deg);
}

static void test_crouch_and_lean(void) {
    BodyIn in = still();
    float eye[3];
    memcpy(eye, in.eye, 12);
    for (int down = 0; down <= 110; down += 5) {
        BodyState st = {0};
        in.eye[2] = eye[2] - 0.01f * (float)down;
        st.live = 1;  // standing until now, and down at once: no smaller player
        st.stand = 1;
        assert(body_ik_step(&st, &S, &in, g_out));
        test_lengths(&st);
        for (int side = 0; side < 2; side++) {
            assert(gap(at(B_FOOT + side)->p, rest_of(&S, B_FOOT + side)->p) < (down < 80 ? 0.03f : 0.06f));  // the feet stay
            if (down <= 80) assert(at(B_CALF + side)->p[0] > at(B_FOOT + side)->p[0]);                        // the knees go ahead
        }
        assert(at(B_PELVIS)->p[2] > k_low - 0.02f && at(B_PELVIS)->p[2] < at(B_NECK1)->p[2]);
        float want[3], q[4], back[4];
        qinv(rest_of(&S, B_HEAD)->q, back);
        qmul(at(B_HEAD)->q, back, q);
        rot(q, S.eye, want);
        add(at(B_HEAD)->p, want, 1, want);
        assert(gap(want, in.eye) < 1e-4f);  // and the eyes are the player's
    }
    BodyState st = {0};
    in = still();
    body_ik_step(&st, &S, &in, g_out);
    float hip = at(B_PELVIS)->p[0];
    in.eye[0] += 0.15f;  // leaning: the feet stay, the pelvis goes along a little
    for (int n = 0; n < 45; n++) body_ik_step(&st, &S, &in, g_out);
    assert(fabsf(at(B_FOOT)->p[0] - rest_of(&S, B_FOOT)->p[0]) < 0.05f);
    assert(at(B_PELVIS)->p[0] - hip > 0.02f && at(B_PELVIS)->p[0] - hip < 0.12f);
    float last = at(B_FOOT)->p[0], most = 0;
    for (int n = 0; n < 180; n++) {
        if (n < 40) in.eye[0] += 0.01f;  // a step: they come after it, without a jump
        body_ik_step(&st, &S, &in, g_out);
        most = fmaxf(most, fabsf(at(B_FOOT)->p[0] - last));
        last = at(B_FOOT)->p[0];
    }
    assert(last - rest_of(&S, B_FOOT)->p[0] > 0.3f && most < 0.02f);
    test_lengths(&st);
}

static void test_smaller_player(void) {  // one who is smaller, or sits: a smaller Guardian who stands
    for (int sits = 0; sits < 2; sits++) {
        BodyState st = {0};
        BodyIn in = still();
        float full = in.eye[2];
        if (sits) for (int n = 0; n < 90; n++) body_ik_step(&st, &S, &in, g_out);
        in.eye[2] = 0.91f * full;
        for (int n = 0; n < (sits ? 90 * 30 : 1); n++) assert(body_ik_step(&st, &S, &in, g_out));
        assert(fabsf(at(B_SPINE3)->s - 0.946f) < 0.01f && at(B_HAND)->s == 1 && at(B_UPPER)->s == 1);
        test_lengths(&st);
        for (int side = 0; side < 2; side++) {  // on their feet, the knees all but straight
            assert(gap(at(B_FOOT + side)->p, rest_of(&S, B_FOOT + side)->p) < 0.03f);
            assert(gap(at(B_THIGH + side)->p, at(B_FOOT + side)->p) > 0.88f * at(B_THIGH + side)->s * (S.thigh + S.calf));
        }
        // They duck: the knees do it, and the size stays. Nodding is neither
        float size = at(B_SPINE3)->s;
        in.eye[2] = 0.65f * full;
        for (int n = 0; n < 900; n++) assert(body_ik_step(&st, &S, &in, g_out));
        assert(fabsf(at(B_SPINE3)->s - size) < 1e-3f && gap(at(B_THIGH)->p, at(B_FOOT)->p) < 0.7f * (S.thigh + S.calf));
    }
}

static void test_set_back(void) {  // the body a little behind its place: all of it, whichever way the player faces, and the hands where they are
    for (int turned_round = 0; turned_round < 2; turned_round++) {
        float yaw = turned_round ? 2.0f : 0, neck[2][3];
        for (int back = 0; back < 2; back++) {
            BodyState st = {0};
            BodyIn in = still();
            in.set_back = 0.06f * (float)back;
            look(&in, yaw, -0.4f);
            hold_at(&in.hand[RIGHT], 0.3f * cosf(yaw), 0.3f * sinf(yaw), 1.2f);
            for (int n = 0; n < 5; n++) assert(body_ik_step(&st, &S, &in, g_out));
            memcpy(neck[back], at(B_NECK1)->p, 12);
            assert(gap(at(B_GRIP + RIGHT)->p, in.hand[RIGHT].at) < 1e-4f);
        }
        float moved[3], want[3] = {-0.06f * cosf(yaw), -0.06f * sinf(yaw), -0.03f};
        sub(neck[1], neck[0], moved);
        assert(gap(moved, want) < 5e-3f);
    }
}

static void test_a_lost_hand(void) {
    BodyState st = {0};
    BodyIn in = still();
    BodyXf held[BODY_BONES], was[BODY_BONES];
    for (int i = 0; i < S.count; i++) { held[i] = S.rest[i]; held[i].p[0] += 0.1f; }
    hold_at(&in.hand[LEFT], 0.4f, 0.1f, 1.4f);
    hold_at(&in.hand[RIGHT], 0.4f, -0.1f, 1.4f);
    in.held[LEFT] = in.held[RIGHT] = held;
    for (int n = 0; n < 30; n++) body_ik_step(&st, &S, &in, g_out);
    assert(st.hold[LEFT] == 0);  // far from what the game's hand holds
    memcpy(was, g_out, sizeof was);
    in.hand[LEFT].seen = 0;
    int n = 0;
    float most = 0;
    for (; n < 90; n++) {
        body_ik_step(&st, &S, &in, g_out);
        most = fmaxf(most, gap(at(B_HAND)->p, was[S.at[B_HAND]].p));
        if (n < 20) assert(gap(at(B_HAND)->p, was[S.at[B_HAND]].p) < 1e-3f);  // kept as it was
        memcpy(was, g_out, sizeof was);
    }
    assert(st.hold[LEFT] == 1 && gap(at(B_HAND)->p, held[S.at[B_HAND]].p) < 1e-4f && most < 0.08f);  // then the game's, without a jump
    assert(turned(at(B_FINGER + 4)->q, held[S.at[B_FINGER + 4]].q) < 0.1f);                            // with its fingers
    in.hand[LEFT].seen = 1;
    for (n = 0; n < 30; n++) body_ik_step(&st, &S, &in, g_out);
    float p[3], x[3], z[3];
    grip_of(LEFT, p, x, z);
    assert(st.hold[LEFT] == 0 && gap(p, in.hand[LEFT].at) < 1e-4f);
    // Close to it the hand takes hold, and lets go only when it is well away
    float g[3];
    grip_place(&S, &held[S.at[B_HAND]], LEFT, 1, g);
    memcpy(in.hand[LEFT].at, g, 12);
    in.hand[LEFT].at[1] += k_near - 0.01f;
    for (n = 0; n < 30; n++) body_ik_step(&st, &S, &in, g_out);
    assert(st.hold[LEFT] == 1);
    in.hand[LEFT].at[1] = g[1] + k_far - 0.01f;
    for (n = 0; n < 30; n++) body_ik_step(&st, &S, &in, g_out);
    assert(st.hold[LEFT] == 1);
    in.holds[LEFT] = HOLDS_NOT;  // unless somebody else says so
    for (n = 0; n < 30; n++) body_ik_step(&st, &S, &in, g_out);
    assert(st.hold[LEFT] == 0);
    in.holds[LEFT] = HOLDS_NEAR;
    in.hand[LEFT].at[1] = g[1] + k_far + 0.01f;
    for (n = 0; n < 30; n++) body_ik_step(&st, &S, &in, g_out);
    assert(st.hold[LEFT] == 0);
    // Said to hold it: from further away, but not to where the game's hand has gone meanwhile
    in.holds[LEFT] = HOLDS_THERE;
    for (n = 0; n < 30; n++) body_ik_step(&st, &S, &in, g_out);
    assert(st.hold[LEFT] == 1);
    in.hand[LEFT].at[1] = g[1] + k_gone + 0.01f;
    for (n = 0; n < 30; n++) body_ik_step(&st, &S, &in, g_out);
    assert(st.hold[LEFT] == 0);
    // No controller at all, nothing held: arms that hang
    st = (BodyState){0};
    in = still();
    assert(body_ik_step(&st, &S, &in, g_out) && at(B_HAND)->p[2] < 1.1f);
}

static void test_again(void) {  // the arms a second time: the same, or where the held hand has gone, and time stands still
    BodyState st = {0};
    BodyIn in = still();
    BodyXf held[BODY_BONES], first[BODY_BONES];
    memcpy(held, S.rest, sizeof held);
    hold_at(&in.hand[LEFT], 0.4f, 0.2f, 1.3f);
    hold_at(&in.hand[RIGHT], 0.4f, -0.2f, 1.3f);
    in.held[RIGHT] = held;
    in.holds[RIGHT] = HOLDS;
    look(&in, 0.4f, -0.3f);
    for (int n = 0; n < 40; n++) body_ik_step(&st, &S, &in, g_out);
    memcpy(first, g_out, sizeof first);
    body_ik_arms(&st, &S, &in, g_out);
    for (int i = 0; i < S.count; i++) assert(gap(first[i].p, g_out[i].p) < 2e-4f && turned(first[i].q, g_out[i].q) < 0.2f);
    for (int i = 0; i < S.count; i++) held[i].p[2] += 0.02f;
    body_ik_arms(&st, &S, &in, g_out);
    assert(gap(at(B_HAND + RIGHT)->p, held[S.at[B_HAND + RIGHT]].p) < 1e-5f);
    assert(gap(at(B_FINGER + 15 + 5)->p, held[S.at[B_FINGER + 15 + 5]].p) < 1e-4f);
    assert(gap(at(B_HAND)->p, first[S.at[B_HAND]].p) < 1e-4f && gap(at(B_PELVIS)->p, first[S.at[B_PELVIS]].p) == 0);
}

static void test_other_bodies(void) {  // larger, turned, walking: the same body, only elsewhere
    BodyState a = {0}, b = {0};
    BodyIn in = still(), other;
    BodyXf walk[BODY_BONES], here[BODY_BONES];
    float size = 1.08f, yaw = 2.1f, q[4];
    yaw_turn(yaw, q);
    for (int n = 0; n < 200; n++) {
        float t = (float)n / 90;
        memcpy(walk, S.rest, sizeof walk);
        for (int side = 0; side < 2; side++) {
            BodyXf* f = &walk[S.at[B_FOOT + side]];
            f->p[0] += 0.3f * sinf(t * 6 + (float)side * k_pi);
            f->p[2] += 0.08f * fmaxf(0, cosf(t * 6 + (float)side * k_pi));
        }
        in.game = walk;
        in.speed = 3;
        hold_at(&in.hand[LEFT], 0.35f, 0.2f + 0.1f * sinf(t), 1.2f);
        hold_at(&in.hand[RIGHT], 0.4f, -0.2f, 1.2f + 0.1f * sinf(t * 2));
        assert(body_ik_step(&a, &S, &in, here));
        for (int side = 0; side < 2; side++)
            assert(gap(here[S.at[B_FOOT + side]].p, walk[S.at[B_FOOT + side]].p) < 0.05f || here[S.at[B_FOOT + side]].p[2] >= walk[S.at[B_FOOT + side]].p[2]);
        other = in;
        other.size = size;
        other.base = yaw;
        memcpy(other.turn, q, 16);
        rot(q, in.eye, other.eye);
        for (int k = 0; k < 3; k++) other.eye[k] *= size;
        rot(q, in.ahead, other.ahead);
        rot(q, in.up, other.up);
        for (int side = 0; side < 2; side++) {
            rot(q, in.hand[side].at, other.hand[side].at);
            for (int k = 0; k < 3; k++) other.hand[side].at[k] *= size;
            rot(q, in.hand[side].ahead, other.hand[side].ahead);
            rot(q, in.hand[side].up, other.hand[side].up);
        }
        assert(body_ik_step(&b, &S, &other, g_out));
        for (int i = 0; i < S.count; i++) {
            float p[3];
            rot(q, here[i].p, p);
            for (int k = 0; k < 3; k++) p[k] *= size;
            assert(gap(p, g_out[i].p) < 2e-3f && fabsf(g_out[i].s - size) < 1e-4f);
        }
    }
    make(1.4f);  // and a skeleton of other measures
    test_at_rest();
    make(1);
}

static void test_headless(void) {
    BodyState st = {0};
    BodyIn in = still();
    BodyXf own[BODY_BONES];
    look(&in, 0, -1.2f);
    assert(body_ik_step(&st, &S, &in, g_out));
    body_ik_headless(&S, g_out, own);
    for (int i = 0; i < S.count; i++) {
        int head = i == S.at[B_HEAD] || i == S.at[B_EYE] || i == S.at[B_EYE + 1];
        if (head) assert(own[i].s < 0.01f && gap(own[i].p, own[S.at[B_NECK2]].p) < 1e-6f);
        else if (i != S.at[B_NECK1] && i != S.at[B_NECK2]) assert(!memcmp(&own[i], &g_out[i], sizeof own[i]));
    }
    // The collar goes with the chest, not with the nod
    float back[4], chest[4], neck[4];
    qinv(rest_of(&S, B_SPINE3)->q, back);
    qmul(own[S.at[B_SPINE3]].q, back, chest);
    qinv(rest_of(&S, B_NECK1)->q, back);
    qmul(own[S.at[B_NECK1]].q, back, neck);
    assert(turned(chest, neck) < 0.1f);
}

static void test_nonsense(void) {
    BodyState st = {0};
    BodyIn in = still(), bad;
    assert(body_ik_step(&st, &S, &in, g_out));
    for (int n = 0; n < 9; n++) {
        bad = in;
        if (n == 0) bad.eye[1] = NAN;
        if (n == 1) bad.ahead[0] = 0;
        if (n == 2) bad.up[2] = 0;
        if (n == 3) bad.turn[3] = 0;
        if (n == 4) bad.size = 0;
        if (n == 5) bad.dt = -1;
        if (n == 6) bad.base = INFINITY;
        if (n == 7) bad.dt = NAN;
        if (n == 8) bad.eye[0] = INFINITY;
        assert(!body_ik_step(&st, &S, &bad, g_out));
    }
    in.hand[LEFT] = (BodyHand){.seen = 1, .at = {NAN, 0, 0}, .ahead = {1, 0, 0}, .up = {0, 0, 1}};  // a hand that is no place: none
    assert(body_ik_step(&st, &S, &in, g_out) && isfinite(st.chest));
    srand(3);
    st = (BodyState){0};
    for (int n = 0; n < 20000; n++) {  // whatever a headset may say, the bones stay bones
        in = still();
        in.dt = frand(0, 0.2f);
        in.base = frand(-3, 3);
        look(&in, frand(-3, 3), frand(-1.57f, 1.57f));
        for (int k = 0; k < 3; k++) in.eye[k] += frand(-1.5f, 1.5f);
        for (int side = 0; side < 2; side++) {
            hold_at(&in.hand[side], frand(-2, 2), frand(-2, 2), frand(-1, 3));
            in.hand[side].seen = rand() & 1;
            if (n % 7 == 0) memcpy(in.hand[side].at, in.eye, 12);
            if (n % 11 == 0) memcpy(in.hand[side].up, in.hand[side].ahead, 12);
        }
        assert(body_ik_step(&st, &S, &in, g_out));
        assert(isfinite(st.chest) && isfinite(st.swing[0] + st.swing[1] + st.roll[0] + st.roll[1] + st.feet[0] + st.feet[1]));
    }
    // A skeleton that isn't one
    const char* why = NULL;
    BodySkeleton s;
    uint32_t name[BODY_BONES];
    memcpy(name, g_name, sizeof name);
    name[S.at[B_FORE]] = 1;
    assert(!body_skeleton(&s, g_count, name, g_parent, g_rest, &why) && why);
    BodyXf rest[BODY_BONES];
    memcpy(rest, g_rest, sizeof rest);
    rest[S.at[B_UPPER]].p[1] *= -1;
    assert(!body_skeleton(&s, g_count, g_name, g_parent, rest, &why) && why);
    assert(!body_skeleton(&s, 25, g_name, g_parent, g_rest, &why));
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    make(1);
    test_at_rest();
    test_hands_are_exact();
    test_fingers();
    test_elbows();
    test_chest();
    test_crouch_and_lean();
    test_smaller_player();
    test_set_back();
    test_a_lost_hand();
    test_again();
    test_other_bodies();
    test_headless();
    test_nonsense();
    printf("body_ik_test: ok\n");
    return 0;
}

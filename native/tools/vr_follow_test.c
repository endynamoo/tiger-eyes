// SPDX-License-Identifier: GPL-2.0-or-later AND MIT
// A picture that floats before the player and comes along (src/d1vrscreen.h), played at the headset's rates. The cases are those of
// RubiconVR's tests/panel_follow_selftest.cpp (MIT, Copyright (c) 2026 endynamoo; the licence's text is in d1vrscreen.h).
#include "../src/d1vrscreen.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>

static float g_dt = 1 / 90.0f;
static const float k_narrow = 0;

static D1VrPose at_(float yaw, float pitch, float x, float y, float z) {  // degrees: to the left, up
    float a = yaw * VRF_DEG / 2, b = pitch * VRF_DEG / 2;
    return (D1VrPose){{x, y, z}, {cosf(a) * sinf(b), sinf(a) * cosf(b), -sinf(a) * sinf(b), cosf(a) * cosf(b)}};
}
static D1VrPose facing(float yaw) { return at_(yaw, 0, 0, 1.6f, 0); }
static D1VrFollow placed(void) {
    D1VrFollow f = {0};
    D1VrPose h = facing(0);
    assert(d1_vr_follow(&f, &h, k_narrow, g_dt, 0) == FOLLOW_PLACED);
    return f;
}
typedef struct { int came, there, past; float from, to, most, first; } Seen;  // seconds until it came and was there; degrees a second
static Seen hold(D1VrFollow* f, D1VrPose head, float seconds, float reach, int pinned) {
    Seen s = {.from = -1, .to = -1};
    float yaw = 0, was = 0;
    int faces = d1_vr_heading(&head, &yaw);
    if (faces) was = d1_vr_wrap(f->yaw - yaw);
    for (int i = 1; (float)i * g_dt <= seconds + g_dt / 2; i++) {
        float before = f->yaw;
        int e = d1_vr_follow(f, &head, reach, g_dt, pinned);
        float v = fabsf(d1_vr_wrap(f->yaw - before)) / g_dt / VRF_DEG, off = d1_vr_wrap(f->yaw - yaw);
        if (e == FOLLOW_COMES) { s.came++; s.from = (float)i * g_dt; s.first = v; }
        if (e == FOLLOW_THERE) { s.there++; s.to = (float)i * g_dt; }
        s.most = fmaxf(s.most, v);
        if (faces && off * was < 0 && fabsf(off) > 1e-5f) s.past = 1;
        if (fabsf(off) > 1e-5f) was = off;
    }
    return s;
}
static float off(const D1VrFollow* f, float yaw) { return fabsf(d1_vr_wrap(f->yaw - yaw * VRF_DEG)) / VRF_DEG; }
static int same(const D1VrFollow* a, const D1VrFollow* b) { return a->yaw == b->yaw && a->at[0] == b->at[0] && a->at[1] == b->at[1] && a->at[2] == b->at[2]; }

static void test_heading(void) {
    float yaw;
    for (int p = -80; p <= 80; p += 40)
        for (int y = -170; y <= 170; y += 20) {
            D1VrPose h = at_((float)y, (float)p, 0, 0, 0);
            assert(d1_vr_heading(&h, &yaw) && fabsf(d1_vr_wrap(yaw - (float)y * VRF_DEG)) < 1e-3f);  // however far up or down
        }
    D1VrPose up = at_(30, 89.9f, 0, 0, 0);
    assert(!d1_vr_heading(&up, &yaw));
}
static void test_place(void) {
    D1VrFollow f = {0};
    D1VrPose up = at_(0, 90, 0, 0, 0), h = at_(90, 25, 1, 1.7f, -2);
    assert(d1_vr_follow(&f, &up, k_narrow, g_dt, 0) == FOLLOW_STAYS && !f.placed);  // no way to face yet
    assert(d1_vr_follow(&f, &h, k_narrow, g_dt, 0) == FOLLOW_PLACED);
    D1VrPose p = d1_vr_before(&f, 2.5f, 0);  // to the left is -x
    assert(fabsf(p.pos[0] - (1 - 2.5f)) < 1e-4f && fabsf(p.pos[1] - 1.7f) < 1e-6f && fabsf(p.pos[2] + 2) < 1e-4f);
    assert(p.q[0] == 0 && p.q[2] == 0 && fabsf(p.q[1] - sinf(45 * VRF_DEG)) < 1e-4f && fabsf(p.q[3] - cosf(45 * VRF_DEG)) < 1e-4f);  // level
    // further down: as far away as before, and still facing the eye
    for (int d = 0; d < 360; d += 45) {
        f.yaw = d1_vr_wrap((float)d * VRF_DEG);
        p = d1_vr_before(&f, 1.4f, 8 * VRF_DEG);
        const float* q = p.q;
        float to[3] = {f.at[0] - p.pos[0], f.at[1] - p.pos[1], f.at[2] - p.pos[2]};
        float z[3] = {2 * (q[0] * q[2] + q[3] * q[1]), 2 * (q[1] * q[2] - q[3] * q[0]), 1 - 2 * (q[0] * q[0] + q[1] * q[1])};
        assert(fabsf(p.pos[1] - (1.7f - 1.4f * sinf(8 * VRF_DEG))) < 1e-5f);
        for (int i = 0; i < 3; i++) assert(fabsf(to[i] - 1.4f * z[i]) < 1e-5f);
        D1VrPose mid = d1_vr_before(&f, 0, 8 * VRF_DEG);
        for (int i = 0; i < 3; i++) assert(mid.pos[i] == f.at[i]);
        for (int i = 0; i < 4; i++) assert(mid.q[i] == p.q[i]);
    }
}
static void test_stays(void) {
    D1VrFollow f = placed(), was = f;
    static const float look[] = {10, -20, 29, -29};
    for (int i = 0; i < 4; i++) assert(!hold(&f, facing(look[i]), 3, k_narrow, 0).came && same(&f, &was));
    hold(&f, facing(60), 0.4f, k_narrow, 0);  // a glance over the shoulder
    hold(&f, facing(0), 1, k_narrow, 0);
    hold(&f, facing(-60), 0.4f, k_narrow, 0);
    assert(same(&f, &was));
    // a wide screen's own edge is no reason to go: 45 degrees to the side is still on it
    f = placed(), was = f;
    assert(!hold(&f, facing(44), 5, 45 * VRF_DEG, 0).came && same(&f, &was) && hold(&f, facing(47), 5, 45 * VRF_DEG, 0).came == 1);
    // up and down, tilted, leaning, walking a step
    f = placed(), was = f;
    hold(&f, at_(0, 70, 0, 1.6f, 0), 2, k_narrow, 0);
    hold(&f, at_(0, 90, 0, 1.6f, 0), 2, k_narrow, 0);
    hold(&f, at_(0, 0, 0.5f, 1.5f, 0.3f), 3, k_narrow, 0);
    assert(same(&f, &was));
}
static void test_comes(void) {
    D1VrFollow f = placed();
    Seen s = hold(&f, facing(60), 0.45f, k_narrow, 0);
    assert(!s.came && f.yaw == 0);
    s = hold(&f, facing(60), 1.2f, k_narrow, 0);
    assert(s.came == 1 && s.from < 0.08f && s.there == 1 && s.to - s.from < 1.0f && !s.past && s.most < 120.5f && off(&f, 60) <= 3);
    printf("%3.0f Hz: 60 deg away: it comes %.2f s after, takes %.2f s, begins at %.0f deg/s, at most %.0f, and rests %.1f deg off\n",
           1 / g_dt, 0.45f + s.from, s.to - s.from, s.first, s.most, off(&f, 60));
    assert(s.first < 20);
    D1VrFollow was = f;
    assert(!hold(&f, facing(60), 3, k_narrow, 0).came && same(&f, &was));
    static const float turn[] = {170, -170, 95, 180};
    for (int i = 0; i < 4; i++) {  // the shorter way round
        f = placed();
        hold(&f, facing(turn[i]), 0.6f, k_narrow, 0);
        assert(turn[i] == 180 || f.yaw * turn[i] > 0);
        s = hold(&f, facing(turn[i]), 3, k_narrow, 0);
        assert(s.there == 1 && !s.past && s.most < 120.5f && off(&f, turn[i]) <= 3);
    }
    // the player turns on, and back, while it comes
    f = placed();
    hold(&f, facing(45), 0.6f, k_narrow, 0);
    for (float a = 45; a < 90; a += 90 * g_dt) hold(&f, facing(a), g_dt, k_narrow, 0);
    s = hold(&f, facing(90), 2, k_narrow, 0);
    assert(off(&f, 90) <= 3 && s.most < 120.5f);
    f = placed();
    hold(&f, facing(90), 0.8f, k_narrow, 0);
    s = hold(&f, facing(0), 2, k_narrow, 0);
    assert(off(&f, 0) <= 3 && !s.past && s.most < 120.5f);
    f = placed();
    hold(&f, facing(90), 0.8f, k_narrow, 0);  // at full speed, and the player stops just ahead of it
    assert(fabsf(f.speed) > 100 * VRF_DEG);
    float stop = f.yaw / VRF_DEG + 4;
    s = hold(&f, facing(stop), 2, k_narrow, 0);
    assert(!s.past && off(&f, stop) <= 3);
}
static void test_walks(void) {
    D1VrFollow f = placed();
    D1VrPose there = at_(0, 0, 1, 1.6f, 0);
    Seen s = hold(&f, there, 3, k_narrow, 0);
    assert(s.came == 1 && s.there == 1 && fabsf(f.at[0] - 1) < 0.05f && fabsf(f.at[2]) < 0.05f && fabsf(f.yaw) < 1e-4f);
    // higher or lower: slowly, and without turning
    f = placed();
    hold(&f, at_(0, 0, 0, 1.48f, 0), 3, k_narrow, 0);
    assert(f.at[1] == 1.6f);
    hold(&f, at_(0, 0, 0, 1.2f, 0), 0.6f, k_narrow, 0);
    float a = f.at[1];
    hold(&f, at_(0, 0, 0, 1.2f, 0), 0.5f, k_narrow, 0);
    assert(a < 1.6f && f.at[1] < a && (a - f.at[1]) / 0.5f < 0.27f);
    hold(&f, at_(0, 0, 0, 1.2f, 0), 6, k_narrow, 0);
    assert(fabsf(f.at[1] - 1.2f) < 0.011f && f.yaw == 0 && !f.rising);
}
static void test_odd(void) {
    D1VrFollow f = placed(), was = f;  // pinned
    assert(!hold(&f, at_(170, 0, 3, 0.4f, 2), 4, k_narrow, 1).came && same(&f, &was));
    f.placed = 0;                      // recentred
    D1VrPose h = at_(90, 0, 3, 0.4f, 2);
    assert(d1_vr_follow(&f, &h, k_narrow, g_dt, 1) == FOLLOW_PLACED && off(&f, 90) < 0.01f && f.at[0] == 3 && f.at[1] == 0.4f);
    f = placed(), was = f;             // a clock that says nothing, or nonsense
    h = facing(100);
    for (int i = 0; i < 500; i++) d1_vr_follow(&f, &h, k_narrow, i & 1 ? 0 : NAN, 0);
    assert(same(&f, &was));
    // the game hung for half a minute: that isn't half a minute of looking away, and what is on its way doesn't leap
    assert(d1_vr_follow(&f, &h, k_narrow, 30, 0) == FOLLOW_STAYS && !f.coming);
    D1VrFollow g = placed();
    D1VrPose far = at_(0, 0, 3, 1.6f, 0);
    hold(&g, far, 0.6f, k_narrow, 0);
    float x = g.at[0];
    d1_vr_follow(&g, &far, k_narrow, 30, 0);
    assert(g.coming && g.at[0] - x < 0.38f);
    hold(&f, facing(100), 0.6f, k_narrow, 0);
    float before = f.yaw;
    d1_vr_follow(&f, &h, k_narrow, 30, 0);
    assert(f.yaw >= before && off(&f, 100) < 100 && f.yaw <= 100 * VRF_DEG + 1e-4f && isfinite(f.speed));
}

int main(void) {
    static const float hz[] = {72, 90, 120};
    for (int i = 0; i < 3; i++) {
        g_dt = 1 / hz[i];
        test_heading();
        test_place();
        test_stays();
        test_comes();
        test_walks();
        test_odd();
    }
    puts("vr_follow_test: ok");
    return 0;
}

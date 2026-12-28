// SPDX-License-Identifier: GPL-2.0-or-later AND MIT
// d1native: how a picture that floats before the player comes along: the screen of menus and films, and the interface in stereo.
// No OpenXR and no clock in here: tools/vr_follow_test.c plays it.
//
// It stays where it is while the player looks around, as a real screen would: glued to the head it makes people sick. Only when they
// have turned well away from it, or walked, and stay so for half a second, it glides round to the front: gently off, never past
// them, and out again. It turns about the upright axis only, so the horizon stays level.
//
// The rule and its numbers come from RubiconVR's src/xr/PanelFollow.h (docs/FLOATING-PANELS.md there), written anew in C:
//
//   MIT License. Copyright (c) 2026 endynamoo
//
//   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files
//   (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge,
//   publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do
//   so, subject to the following conditions: The above copyright notice and this permission notice shall be included in all copies or
//   substantial portions of the Software.
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
//   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE
//   FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
//   WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#pragma once
#include <math.h>
#include "d1vr.h"

#define VRF_DEG 0.017453292f
static const float k_follow_from = 30 * VRF_DEG;    // the head may look this far past the middle, and nothing moves
static const float k_follow_wait = 0.5f;            // seconds beyond it before it comes
static const float k_follow_fast = 120 * VRF_DEG;   // a second, at most
static const float k_follow_pull = 8;               // how hard: a spring, damped so that it just doesn't swing
static const float k_follow_there = 3 * VRF_DEG, k_follow_slow = 6 * VRF_DEG;  // it has arrived: so near, and slower than that
static const float k_follow_walk = 0.75f;           // metres from where it was placed
static const float k_follow_high = 0.15f;           // the head higher or lower by this: it comes along too, slowly and by itself

enum { FOLLOW_STAYS, FOLLOW_PLACED, FOLLOW_COMES, FOLLOW_THERE };
typedef struct {
    int placed;         // 0: put straight before the player at the next look, at once
    float at[3], yaw;   // the point it stands around, where the head was; the way it lies from there
    float speed;        // radians a second, while it comes
    int coming, rising;
    float away, low;    // seconds beyond the limit
} D1VrFollow;

static inline float d1_vr_wrap(float a) { return a - 6.2831853f * roundf(a / 6.2831853f); }
// The way a pose faces, about the upright axis: 0 is -z, to the left is positive. 0: it looks straight up or down, and has none
static inline int d1_vr_heading(const D1VrPose* p, float* yaw) {
    const float* q = p->q;
    float x = -2 * (q[0] * q[2] + q[3] * q[1]), z = -1 + 2 * (q[0] * q[0] + q[1] * q[1]), len = sqrtf(x * x + z * z);
    if (!(len > 0.05f)) return 0;
    *yaw = atan2f(-x, -z);
    return 1;
}

// Once a headset frame that shows it. reach: how far to the side its own edge lies, radians: looking at that is not looking away.
// pinned: it is placed, and then stays.
static inline int d1_vr_follow(D1VrFollow* f, const D1VrPose* head, float reach, float dt, int pinned) {
    float yaw = 0;
    int faces = d1_vr_heading(head, &yaw);
    if (!(dt > 0)) dt = 0;
    if (dt > 0.25f) dt = 0.25f;  // the game or the headset hung: no leap
    if (!f->placed) {
        if (!faces) return FOLLOW_STAYS;
        *f = (D1VrFollow){.placed = 1, .yaw = yaw, .at = {head->pos[0], head->pos[1], head->pos[2]}};
        return FOLLOW_PLACED;
    }
    if (pinned) return FOLLOW_STAYS;
    int said = FOLLOW_STAYS;
    float dx = head->pos[0] - f->at[0], dz = head->pos[2] - f->at[2], limit = reach > k_follow_from ? reach : k_follow_from;
    if (!f->coming) {
        int off = (faces && fabsf(d1_vr_wrap(yaw - f->yaw)) > limit) || dx * dx + dz * dz > k_follow_walk * k_follow_walk;
        f->away = off ? f->away + dt : 0;
        if (f->away >= k_follow_wait) {
            f->coming = 1;
            f->speed = 0;
            said = FOLLOW_COMES;
        }
    }
    if (f->coming) {
        if (faces) {  // one step of the spring. The error it feels is held down, so it never wants to be faster than it may
            float e = d1_vr_wrap(f->yaw - yaw), most = 2 * k_follow_fast / k_follow_pull, felt = fmaxf(-most, fminf(most, e)), ex = expf(-k_follow_pull * dt);
            float t = (f->speed + k_follow_pull * felt) * dt, to = e + (felt + t) * ex - felt;
            f->speed = fmaxf(-k_follow_fast, fminf(k_follow_fast, (f->speed - k_follow_pull * t) * ex));
            if (to * e < 0) to = f->speed = 0;
            f->yaw = d1_vr_wrap(yaw + to);
        }
        // the point it stands around comes with the head meanwhile, so it keeps its distance
        float k = 1 - expf(-dt / 0.25f), far = sqrtf(dx * dx + dz * dz) * k, step = 1.5f * dt;
        if (far > step) k *= step / far;
        f->at[0] += dx * k;
        f->at[2] += dz * k;
        dx = head->pos[0] - f->at[0], dz = head->pos[2] - f->at[2];
        if (faces && fabsf(d1_vr_wrap(f->yaw - yaw)) <= k_follow_there && fabsf(f->speed) <= k_follow_slow && dx * dx + dz * dz < 0.05f * 0.05f) {
            f->coming = 0;
            f->away = f->speed = 0;
            said = FOLLOW_THERE;
        }
    }
    float dy = head->pos[1] - f->at[1];
    if (!f->rising) {
        f->low = fabsf(dy) > k_follow_high ? f->low + dt : 0;
        f->rising = f->low >= k_follow_wait;
    }
    if (f->rising) {
        float step = dy * (1 - expf(-dt)), most = 0.25f * dt;
        f->at[1] += fmaxf(-most, fminf(most, step));
        if (fabsf(head->pos[1] - f->at[1]) < 0.01f) { f->rising = 0; f->low = 0; }
    }
    return said;
}

// Its middle, facing the player: dist metres ahead of the point, and tilt radians further down. dist 0: the point itself, turned the same way.
static inline D1VrPose d1_vr_before(const D1VrFollow* f, float dist, float tilt) {
    float sy = sinf(f->yaw * 0.5f), cy = cosf(f->yaw * 0.5f), sx = sinf(-tilt * 0.5f), cx = cosf(-tilt * 0.5f), flat = cosf(tilt) * dist;
    return (D1VrPose){{f->at[0] - sinf(f->yaw) * flat, f->at[1] - sinf(tilt) * dist, f->at[2] - cosf(f->yaw) * flat}, {cy * sx, sy * cx, -sy * sx, cy * cx}};
}

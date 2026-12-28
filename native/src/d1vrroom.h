// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: what the picture in the headset may do besides following the head (d1vr.c): turn with the stick, evenly, and
// let the player move about in the room. tools/vr_warp_test.c measures both.
#pragma once
#include <math.h>
#include <string.h>
#include "d1.h"

// The stick's turn. The game takes it once a tick, 30 times a second: shown as it is taken, 120 degrees a second are jumps
// of 4 degrees between frames that stand still. So each tick's turn is shown over the time to the next one, and half as
// long again: ticks don't come evenly, and a turn that had run out would stop for a frame. Costs the stick about 40 ms.
typedef struct { u64 ns; float left, span; } D1VrTurn;  // the turn still to be shown at ns, radians, and the seconds it takes
static inline float d1_vr_turn_left(const D1VrTurn* t, u64 now) {
    float s = (float)(now - t->ns) * 1e-9f;
    return s < t->span ? t->left * (1 - s / t->span) : 0;
}
static inline void d1_vr_turn_add(D1VrTurn* t, u64 now, float turn, float tick) {
    t->left = d1_vr_turn_left(t, now) + turn;
    t->span = tick * 1.5f;
    t->ns = now;
}

// The point of the play space that is the game's camera. It starts under the head, wherever the headset was put on. A head
// that goes further from it than allowed takes it along: held at a limit instead, the picture would no longer answer the
// head, and the world would seem to hang on it.
// org: that point; last: the head's place at the last call; head: now, all in the game's axes, metres. start: there is no
// point yet, or the player was away from the stereo picture. out: from the game's camera to the head.
static inline void d1_vr_room(float org[3], float last[3], const float head[3], int start, float max, float out[3]) {
    float jump = 0, len = 0;
    for (int i = 0; i < 3; i++) jump += (head[i] - last[i]) * (head[i] - last[i]);
    if (start) memcpy(org, head, 12);
    else if (jump > 0.3f * 0.3f)  // no head is that fast: the headset has moved its play space (its own recentre)
        for (int i = 0; i < 3; i++) org[i] += head[i] - last[i];
    memcpy(last, head, 12);
    for (int i = 0; i < 3; i++) { out[i] = head[i] - org[i]; len += out[i] * out[i]; }
    len = sqrtf(len);
    if (len <= max) return;
    for (int i = 0; i < 3; i++) {
        out[i] *= max / len;
        org[i] = head[i] - out[i];
    }
}

// Between the flat screen and stereo the headset stays dark for as long as an eye blinks: cut hard, a world appears around
// the player in one frame, or is gone, and that is felt as a jolt. 1: show this frame.
typedef struct { int seen, stereo; u64 until; } D1VrBlink;
static inline int d1_vr_blink(D1VrBlink* b, int stereo, u64 now) {
    if (b->seen && stereo != b->stereo) b->until = now + 120000000ull;
    b->seen = 1;
    b->stereo = stereo;
    return now >= b->until;
}

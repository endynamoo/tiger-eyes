// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: a headset's two controllers as the one DualShock 4 the game knows. The rules only: OpenXR is in d1xrinput.c.
//
// Touch controllers have five buttons fewer than a DualShock 4. Every button they share is in its own place; the rest is
// under a held right stick click (the layout's table is in README.md):
//   - The stick click alone, short: R3. It goes to the game when it is let go, because until then it may be one of these:
//   - held for a while: the view is recentred;
//   - held, with the left stick: the d-pad; with X: the touchpad; with Y: R3 for as long as Y is held.
// Whoever presses first decides. A button that went down in a chord does nothing else until it is up again, and one that was
// down before the chord keeps its own meaning. So neither ever does both.
//
// Not on the menu button: a long press of that is Virtual Desktop's own, which takes the button away after 1.2 s.
//
// In a Guardian's own eyes, with the gun in the hand, the grips are for holding things (d1carry.c) and press nothing. That is the second
// layout, `hands`: the other hand's trigger is the grenade, a click of the turning stick the melee, both at once the
// super, and the same stick held up aims for as long as the gun isn't raised to the eye. The click counts when it is let go, for
// until then it may be one of those above; with the grenade's trigger held it counts at once. R3 alone is left to Y, and all the rest
// is the same. d1vrcarry.c says when it is in force;
// menus, vehicles and everything seen from outside have the first one. What is held while they change means nothing until it is let go.
#pragma once
#include <math.h>
#include <string.h>
#include "d1.h"

enum {  // the game's pad (scePadRead)
    D1VP_L3 = 0x2, D1VP_R3 = 0x4, D1VP_OPTIONS = 0x8, D1VP_UP = 0x10, D1VP_RIGHT = 0x20, D1VP_DOWN = 0x40, D1VP_LEFT = 0x80,
    D1VP_L2 = 0x100, D1VP_R2 = 0x200, D1VP_L1 = 0x400, D1VP_R1 = 0x800, D1VP_TRIANGLE = 0x1000, D1VP_CIRCLE = 0x2000,
    D1VP_CROSS = 0x4000, D1VP_SQUARE = 0x8000, D1VP_TOUCHPAD = 0x100000
};
enum { D1VP_RECENTER_MS = 800, D1VP_TAP_MS = 500, D1VP_PULSE_MS = 100, D1VP_CHORD_MS = 200 };
// PULSE: three of the game's 30 Hz looks at its pad. CHORD: the stick click may be an accident of the turning thumb just as the
// other one strafes through the middle of its stick: a d-pad press takes a click of at least this long.

// The controllers as OpenXR gives them: sticks -1 to 1, right and up positive; triggers and grips 0 to 1. Named after a
// right-handed player's; a left-handed one has both controllers' parts the other way round (d1xrinput.c).
typedef struct {
    float lx, ly, rx, ry, l2, r2, l1, r1;
    u8 a, b, x, y, menu, l3, r3;
    u8 hands;  // the second layout is in force
} D1VrControls;

typedef struct {
    int wait;             // what was held before the controllers were ours is ignored until all of it is up
    u8 grip[2];
    u8 x, y, stick;       // D1VP_FREE, OWN or CHORD
    u8 dpad;              // this push of the left stick has been a d-pad press
    u32 dir;              // the d-pad's direction pressed now
    u64 r3_at, menu_at;   // when they went down; 0: up
    u8 chorded, turned, spent;  // this stick click: was part of a chord; the stick it is on was pushed; has recentred
    u64 dir_until, r3_until, options_until;  // pressed at least, or only, until then
    // the second layout
    u8 hands;             // it was in force
    u8 stale;             // held since the first one took over again: 1 the trigger, 2 and 4 the grips
    u8 lever;             // the turning stick: D1VP_MID, TURN or UP
    u8 click;             // this stick click: D1VP_OPEN, HIT (the super's half, until it is up) or DEAD (is nothing by itself any more)
    u8 act[2];            // the grenade and the melee: D1VP_NOT, WAIT, ON, BOTH or SPENT
    u64 act_at[2], from[2], until[2], both_until;  // since when; a tap's own press; the super's
} D1VrPad;
enum { D1VP_FREE, D1VP_OWN, D1VP_CHORD };
enum { D1VP_MID, D1VP_TURN, D1VP_LEVER_UP };
enum { D1VP_OPEN, D1VP_HIT, D1VP_DEAD };
enum { D1VP_NOT, D1VP_WAIT, D1VP_ON, D1VP_BOTH, D1VP_SPENT };
// The first of grenade and melee waits this long for the other: together they are the super, and neither is thrown away for it. A tap that
// ends sooner counts when it ends. (Ours, not the game's: what it forgives itself isn't known.)
enum { D1VP_SUPER_MS = 150 };

static inline PadState d1vp_rest(void) { return (PadState){0, 0x80, 0x80, 0x80, 0x80, 0, 0}; }
static inline void d1vp_reset(D1VrPad* p) { memset(p, 0, sizeof *p); p->wait = 1; }

// A round dead zone, the rest stretched from 0 to full. The length; 0 inside it.
static inline float d1vp_stick(float* x, float* y) {
    const float dead = 0.12f, full = 0.95f;
    float m = sqrtf(*x * *x + *y * *y);
    if (!(m > dead)) { *x = *y = 0; return 0; }  // also when it isn't a number
    float to = m >= full ? 1.0f : (m - dead) / (full - dead);
    *x *= to / m;
    *y *= to / m;
    return to;
}
static inline u8 d1vp_axis(float v) { return (u8)lrintf(127.5f + fmaxf(-1.0f, fminf(1.0f, v)) * 127.5f); }  // rest: 128, as the pad's
static inline u8 d1vp_trigger(float v) {
    const float dead = 0.05f;
    return v > dead ? (u8)lrintf(fminf(1.0f, (v - dead) / (1 - dead)) * 255.0f) : 0;
}
static inline u8 d1vp_grip(u8 was, float v) { return v >= (was ? 0.4f : 0.6f); }  // more than a hand that just holds it
static inline u8 d1vp_owner(u8 was, int down, int layer) { return !down ? D1VP_FREE : was ? was : layer ? D1VP_CHORD : D1VP_OWN; }

// The turning stick in the second layout. A push up is one that comes from the middle, goes far and stays clear of the sides: a
// turn never becomes one, however the thumb slides, before the stick was back in the middle. While it is one, nothing turns.
static inline void d1vp_lever(D1VrPad* p, float x, float y, int clicked) {
    if (fabsf(x) < 0.35f && fabsf(y) < 0.35f) p->lever = D1VP_MID;
    else if (p->lever == D1VP_MID && (clicked || fabsf(x) > 0.42f)) p->lever = D1VP_TURN;
    else if (p->lever == D1VP_MID && y >= 0.75f) p->lever = D1VP_LEVER_UP;
    else if (p->lever == D1VP_LEVER_UP && y < 0.5f) p->lever = D1VP_TURN;
}
// Grenade (0) and melee (1), as L1 and R1. Both within SUPER_MS: both are pressed in the same moment. Later, with the first still held: both
// are pressed from there on, as on a pad, and the game takes that for the super. Taps, one after the other: never both at once.
static inline u32 d1vp_acts(D1VrPad* p, const int on[2], u64 now) {
    for (int i = 0; i < 2; i++) {
        if (on[i]) {
            if (p->act[i] == D1VP_NOT) p->act[i] = D1VP_WAIT, p->act_at[i] = now;
            continue;
        }
        if (p->act[i] == D1VP_WAIT) {  // a tap
            p->from[i] = now > p->until[1 - i] ? now : p->until[1 - i];
            p->until[i] = p->from[i] + D1VP_PULSE_MS;
        }
        if (p->act[i] == D1VP_BOTH) p->act[1 - i] = D1VP_SPENT;
        p->act[i] = D1VP_NOT;
    }
    if ((p->act[0] == D1VP_WAIT || p->act[0] == D1VP_ON) && (p->act[1] == D1VP_WAIT || p->act[1] == D1VP_ON)) {
        p->act[0] = p->act[1] = D1VP_BOTH;
        p->both_until = now + D1VP_PULSE_MS;
        p->until[0] = p->until[1] = 0;
    }
    for (int i = 0; i < 2; i++)
        if (p->act[i] == D1VP_WAIT && now - p->act_at[i] >= D1VP_SUPER_MS && now >= p->until[1 - i]) p->act[i] = D1VP_ON;
    if (p->act[0] == D1VP_BOTH || now < p->both_until) return D1VP_L1 | D1VP_R1;
    u32 out = 0;
    for (int i = 0; i < 2; i++)
        if (p->act[i] == D1VP_ON || (now >= p->from[i] && now < p->until[i])) out |= i ? D1VP_R1 : D1VP_L1;
    return out;
}

// One look at the controllers. now: ms, never 0. 1: recentre the view.
static inline int d1vp_step(D1VrPad* p, const D1VrControls* in, u64 now, PadState* out) {
    D1VrControls h = *in;
    int recenter = 0;
    for (int i = 0; i < 2; i++) p->grip[i] = d1vp_grip(p->grip[i], i ? h.r1 : h.l1);
    if (p->wait) {
        if (h.a | h.b | h.x | h.y | h.menu | h.l3 | h.r3 | (!h.hands && (p->grip[0] | p->grip[1])) || h.l2 > 0.3f || h.r2 > 0.3f) {
            h.a = h.b = h.x = h.y = h.menu = h.l3 = h.r3 = p->grip[0] = p->grip[1] = 0;
            h.l2 = h.r2 = 0;
        } else {
            p->wait = 0;
        }
    }
    if (h.hands != p->hands) {
        // (what the first layout has down is let go by itself: none of it is asked for any more)
        if (h.hands) p->act[0] = h.l2 >= 0.3f ? D1VP_SPENT : D1VP_NOT, p->act[1] = D1VP_NOT, p->lever = D1VP_TURN;
        else p->stale = (u8)((h.l2 >= 0.1f) | p->grip[0] << 1 | p->grip[1] << 2);
        p->until[0] = p->until[1] = p->both_until = 0;
        if (p->r3_at) p->click = D1VP_DEAD;
        p->hands = h.hands;
    }
    u32 acts = 0;
    int up = 0, tap = 0, on[2] = {0, 0};
    if (h.hands) {
        d1vp_lever(p, h.rx, h.ry, h.r3);
        on[0] = h.l2 >= (p->act[0] ? 0.3f : 0.5f);
        up = p->lever == D1VP_LEVER_UP;
        if (up) h.rx = 0;
        h.ry = h.l2 = 0;
        p->stale = 0;
    } else if (p->stale) {
        p->stale &= (u8)((h.l2 >= 0.1f) | p->grip[0] << 1 | p->grip[1] << 2);
        if (p->stale & 1) h.l2 = 0;
    }
    float pushed = d1vp_stick(&h.lx, &h.ly), turning = d1vp_stick(&h.rx, &h.ry);

    // The right stick click and what belongs to it
    int let_go = !h.r3 && p->r3_at;
    u64 held = p->r3_at ? now - p->r3_at : 0;
    if (h.r3 && !p->r3_at) {
        p->r3_at = now;
        p->chorded = p->turned = p->spent = 0;
        p->click = D1VP_OPEN;
    }
    int layer = h.r3 && !p->spent;
    p->x = d1vp_owner(p->x, h.x, layer);
    p->y = d1vp_owner(p->y, h.y, layer);
    p->stick = d1vp_owner(p->stick, pushed > 0, layer);
    if (p->stick != D1VP_CHORD) p->dpad = 0;
    if (p->dir && pushed < 0.4f && now >= p->dir_until) p->dir = 0;
    if (p->stick == D1VP_CHORD && !p->dir && pushed >= 0.6f && layer && held >= D1VP_CHORD_MS) {
        p->dir = fabsf(h.lx) > fabsf(h.ly) ? (h.lx > 0 ? D1VP_RIGHT : D1VP_LEFT) : (h.ly > 0 ? D1VP_UP : D1VP_DOWN);
        p->dir_until = now + D1VP_PULSE_MS;
        p->dpad = p->chorded = 1;
    }
    if (p->stick == D1VP_CHORD && !p->dpad && !layer) p->stick = D1VP_OWN;  // the click was too short for a chord: the player walks
    if (layer && (p->x == D1VP_CHORD || p->y == D1VP_CHORD)) p->chorded = 1;
    if (h.r3) {
        if (turning > 0.5f) p->turned = 1;
        if (!p->chorded && !p->turned && !p->spent && held >= D1VP_RECENTER_MS) p->spent = 1, recenter = 1;
    } else if (let_go) {
        if (!p->chorded && !p->spent && held < D1VP_RECENTER_MS && p->click == D1VP_OPEN) {
            if (h.hands) tap = 1;
            else p->r3_until = now + D1VP_PULSE_MS;
        }
        p->r3_at = 0;
    }
    if (h.hands) {
        if (h.r3 && on[0] && p->act[0] != D1VP_SPENT && p->click == D1VP_OPEN && !p->chorded && !p->spent) p->click = D1VP_HIT, p->spent = 1;
        on[1] = tap || (h.r3 && p->click == D1VP_HIT);
        acts = d1vp_acts(p, on, now);
        if (tap) on[1] = 0, acts = d1vp_acts(p, on, now);  // a click that is over
    }

    // The menu button, when it is let go: a long press is not for the game
    if (h.menu && !p->menu_at) p->menu_at = now;
    else if (!h.menu && p->menu_at) {
        if (now - p->menu_at < D1VP_TAP_MS) p->options_until = now + D1VP_PULSE_MS;
        p->menu_at = 0;
    }

    *out = d1vp_rest();
    if (p->stick == D1VP_OWN) { out->lx = d1vp_axis(h.lx); out->ly = d1vp_axis(-h.ly); }
    out->rx = d1vp_axis(h.rx);
    out->ry = d1vp_axis(-h.ry);
    out->l2 = up ? 255 : d1vp_trigger(h.l2);
    out->r2 = d1vp_trigger(h.r2);
    if (!h.hands) acts = (p->grip[0] && !(p->stale & 2) ? D1VP_L1 : 0) | (p->grip[1] && !(p->stale & 4) ? D1VP_R1 : 0);
    out->buttons = (out->l2 >= 128 ? D1VP_L2 : 0) | (out->r2 >= 128 ? D1VP_R2 : 0) | acts |
                   (h.a ? D1VP_CROSS : 0) | (h.b ? D1VP_CIRCLE : 0) | (h.l3 ? D1VP_L3 : 0) | p->dir |
                   (p->x == D1VP_OWN ? D1VP_SQUARE : p->x == D1VP_CHORD ? D1VP_TOUCHPAD : 0) |
                   (p->y == D1VP_OWN ? D1VP_TRIANGLE : p->y == D1VP_CHORD ? D1VP_R3 : 0) |
                   (now < p->r3_until ? D1VP_R3 : 0) | (now < p->options_until ? D1VP_OPTIONS : 0);
    return recenter;
}

// Beside a real pad, the keyboard and the mouse: every button of both, and each stick and trigger from where it is pushed further.
static inline void d1vp_mix(PadState* s, const PadState* add) {
#define FURTHER(f) if (abs((int)add->f - 128) > abs((int)s->f - 128)) s->f = add->f;
    FURTHER(lx) FURTHER(ly) FURTHER(rx) FURTHER(ry)
#undef FURTHER
    if (add->l2 > s->l2) s->l2 = add->l2;
    if (add->r2 > s->r2) s->r2 = add->r2;
    s->buttons |= add->buttons;
}
// Somebody is using it, more than a hand on the stick
static inline int d1vp_held(const PadState* s) {
    return s->buttons || s->l2 > 100 || s->r2 > 100 || abs((int)s->lx - 128) > 62 || abs((int)s->ly - 128) > 62 || abs((int)s->rx - 128) > 62 || abs((int)s->ry - 128) > 62;
}

// The pad's two motors (0 to 255) as each hand's strength, 0 to 1. The gun's hand (1) feels all of it, the other one only the large
// motor, half as strong. Too little for a motor to start isn't felt here either.
static inline void d1vp_rumble(u8 large, u8 small, float strength, float hand[2]) {
    float l = large < 8 ? 0 : large / 255.0f, s = small < 8 ? 0 : small / 255.0f * 0.6f;
    hand[0] = fminf(1.0f, l * 0.5f * strength);
    hand[1] = fminf(1.0f, fmaxf(l, s) * strength);
}

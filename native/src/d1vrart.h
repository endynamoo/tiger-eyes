// SPDX-License-Identifier: GPL-2.0-or-later AND MIT
// d1native: the buttons of a headset's controllers as pictures, for the game's prompts (d1prompts.c). Lines, circles and letters
// drawn anew for every size: no picture files and nobody else's artwork.
//
// The shapes and most of the pictures come from RubiconVR's src/ui/ButtonArt.h, in C and with chords added:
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
//
// A picture's name says what the player presses (d1_xrin_shows, d1xrinput.c). A part is its hand, L or R, and:
//   A B X Y  that button; without a hand where only one controller has it (Touch)
//   T G M P  trigger, grip, menu button, trackpad
//   S        the stick; then ! for its click, ^ v < > for a direction, | for up and down
// and _ if it is held (the stick's click, that is).
// Two parts with a + between them: the first is held while the second is used. "RS_+X" is what gives the game its touchpad.
//
// An L or an R is the hand. A trigger is on top of its handle and a grip at the inner side, each with an arrow that pushes it. A
// stick's top is filled for its click, and whatever is held is filled as a whole.
#pragma once
#include <math.h>
#include <string.h>
#include "d1.h"

typedef struct { float x, y; } VrPt;
enum { VRA_LINE, VRA_BOW, VRA_BOX, VRA_TRIANGLE };
typedef struct { u8 kind, cut; VrPt p[3]; float half, round; } VrShape;  // cut: out of what is there already
enum { VRA_SHAPES = 24 };
typedef struct {
    VrShape s[VRA_SHAPES];
    int n, full;         // full: more shapes than there is room for, a mistake in here
    float line, stroke;  // half an outline, half a letter's stroke
} VrArt;
#define VRA_REACH 0.92f  // no shape goes further out than this, in a square from -1 to 1, y down

static inline float vra_clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float vra_segment(VrPt p, VrPt a, VrPt b) {
    float px = p.x - a.x, py = p.y - a.y, bx = b.x - a.x, by = b.y - a.y, all = bx * bx + by * by;
    float t = all > 0 ? vra_clamp((px * bx + py * by) / all, 0, 1) : 0;
    return hypotf(px - bx * t, py - by * t);
}
static inline float vra_distance(const VrShape* s, VrPt p) {  // below 0 inside
    const VrPt *a = &s->p[0], *b = &s->p[1], *c = &s->p[2];
    switch (s->kind) {
    case VRA_LINE: return vra_segment(p, *a, *b) - s->half;
    case VRA_BOW:  // the right half of a circle's line
        return (p.x >= a->x ? fabsf(hypotf(p.x - a->x, p.y - a->y) - s->round) : hypotf(p.x - a->x, fabsf(p.y - a->y) - s->round)) - s->half;
    case VRA_BOX: {
        float x = fabsf(p.x - a->x) - b->x + s->round, y = fabsf(p.y - a->y) - b->y + s->round;
        return hypotf(fmaxf(x, 0), fmaxf(y, 0)) + fminf(fmaxf(x, y), 0) - s->round;
    }
    default: {
        float d = fminf(vra_segment(p, *a, *b), fminf(vra_segment(p, *b, *c), vra_segment(p, *c, *a)));
#define SIDE(s, e) (((e)->x - (s)->x) * (p.y - (s)->y) - ((e)->y - (s)->y) * (p.x - (s)->x))
        float u = SIDE(a, b), v = SIDE(b, c), w = SIDE(c, a);
#undef SIDE
        return ((u >= 0 && v >= 0 && w >= 0) || (u <= 0 && v <= 0 && w <= 0) ? -d : d) - s->half;
    }
    }
}

static inline void vra_put(VrArt* v, VrShape s) { if (v->n < VRA_SHAPES) v->s[v->n++] = s; else v->full = 1; }
static inline void vra_line(VrArt* v, VrPt a, VrPt b, float half, int cut) { vra_put(v, (VrShape){VRA_LINE, (u8)cut, {a, b}, half, 0}); }
static inline void vra_bow(VrArt* v, VrPt mid, float r, float half, int cut) { vra_put(v, (VrShape){VRA_BOW, (u8)cut, {mid}, half, r}); }
static inline void vra_disc(VrArt* v, VrPt mid, float r, int cut) { vra_line(v, mid, mid, r, cut); }
static inline void vra_box(VrArt* v, VrPt mid, VrPt half, float round, int cut) { vra_put(v, (VrShape){VRA_BOX, (u8)cut, {mid, half}, 0, round}); }
static inline void vra_triangle(VrArt* v, VrPt a, VrPt b, VrPt c) { vra_put(v, (VrShape){VRA_TRIANGLE, 0, {a, b, c}, 0.03f, 0}); }
// Outlines, by their outer edge; empty inside
static inline void vra_ring(VrArt* v, VrPt mid, float outer) {
    vra_disc(v, mid, outer, 0);
    vra_disc(v, mid, outer - 2 * v->line, 1);
}
static inline void vra_frame(VrArt* v, VrPt mid, VrPt outer, float round) {
    vra_box(v, mid, outer, round, 0);
    vra_box(v, mid, (VrPt){outer.x - 2 * v->line, outer.y - 2 * v->line}, fmaxf(round - 2 * v->line, 0.02f), 1);
}
// One letter, `tall` between the middles of its strokes; half: half a stroke
static inline void vra_letter(VrArt* v, char what, VrPt at, float tall, float half, int cut) {
#define P(X, Y) ((VrPt){at.x + (X) * tall, at.y + (Y) * tall})
    switch (what) {
    case 'A':
        vra_line(v, P(0, -0.5f), P(-0.40f, 0.5f), half, cut);
        vra_line(v, P(0, -0.5f), P(0.40f, 0.5f), half, cut);
        vra_line(v, P(-0.27f, 0.20f), P(0.27f, 0.20f), half, cut);
        break;
    case 'B':
        vra_line(v, P(-0.30f, -0.5f), P(-0.30f, 0.5f), half, cut);
        vra_line(v, P(-0.30f, -0.5f), P(0.06f, -0.5f), half, cut);
        vra_line(v, P(-0.30f, -0.02f), P(0.06f, -0.02f), half, cut);
        vra_line(v, P(-0.30f, 0.5f), P(0.08f, 0.5f), half, cut);
        vra_bow(v, P(0.06f, -0.26f), 0.24f * tall, half, cut);
        vra_bow(v, P(0.08f, 0.24f), 0.26f * tall, half, cut);
        break;
    case 'X':
        vra_line(v, P(-0.36f, -0.5f), P(0.36f, 0.5f), half, cut);
        vra_line(v, P(0.36f, -0.5f), P(-0.36f, 0.5f), half, cut);
        break;
    case 'Y':
        vra_line(v, P(-0.38f, -0.5f), P(0, 0.04f), half, cut);
        vra_line(v, P(0.38f, -0.5f), P(0, 0.04f), half, cut);
        vra_line(v, P(0, 0.04f), P(0, 0.5f), half, cut);
        break;
    case 'L':
        vra_line(v, P(-0.28f, -0.5f), P(-0.28f, 0.5f), half, cut);
        vra_line(v, P(-0.28f, 0.5f), P(0.30f, 0.5f), half, cut);
        break;
    case 'R':
        vra_line(v, P(-0.29f, -0.5f), P(-0.29f, 0.5f), half, cut);
        vra_line(v, P(-0.29f, -0.5f), P(0.04f, -0.5f), half, cut);
        vra_line(v, P(-0.29f, 0.03f), P(0.04f, 0.03f), half, cut);
        vra_bow(v, P(0.04f, -0.235f), 0.265f * tall, half, cut);
        vra_line(v, P(0.02f, 0.03f), P(0.33f, 0.5f), half, cut);
        break;
    }
#undef P
}

// The hand's letter on a small disc in the upper corner of its side, cut free of what is under it
static inline void vra_badge(VrArt* v, int right) {
    VrPt at = {right ? 0.50f : -0.50f, -0.50f};
    vra_disc(v, at, 0.54f, 1);
    vra_disc(v, at, 0.42f, 0);
    vra_letter(v, right ? 'R' : 'L', at, 0.42f, fmaxf(v->stroke * 0.65f, 0.068f), 1);
}
static inline void vra_arrow(VrArt* v, char way, float tip, float foot, float wide) {
    float x = way == '<' ? -1 : way == '>', y = way == '^' ? -1 : way == 'v';
    vra_triangle(v, (VrPt){x * tip, y * tip}, (VrPt){x * foot - y * wide, y * foot + x * wide}, (VrPt){x * foot + y * wide, y * foot - x * wide});
}

// One part of a name, which it goes past. 0: no such part.
static inline int vra_part(VrArt* v, const char** name) {
    const char* s = *name;
    int hand = -1;  // 0 left, 1 right
    if ((*s == 'L' || *s == 'R') && s[1] && s[1] != '+') hand = *s++ == 'R';
    char what = *s, letter = hand == 1 ? 'R' : 'L', way = 0;
    if (!what) return 0;
    s++;
    if (*s && strchr(what == 'S' ? "!_^v<>|" : "_", *s)) way = *s++;
    int held = way == '_';
    *name = s;
    float m = hand == 1 ? -1.0f : 1.0f;
    switch (what) {
    case 'A': case 'B': case 'X': case 'Y': {
        VrPt at = hand < 0 ? (VrPt){0, 0} : (VrPt){0.15f * m, 0.15f};
        if (held) vra_disc(v, at, hand < 0 ? VRA_REACH : 0.77f, 0);
        else vra_ring(v, at, hand < 0 ? VRA_REACH : 0.77f);
        vra_letter(v, what, at, hand < 0 ? 0.82f : 0.70f, v->stroke, held);
        if (hand >= 0) vra_badge(v, hand);
        return 1;
    }
    case 'T':  // the controller's handle, and on top of it what the index finger pulls
        vra_box(v, (VrPt){0, 0.35f}, (VrPt){0.70f, 0.57f}, 0.26f, 0);
        vra_letter(v, letter, (VrPt){0, 0.33f}, 0.66f, v->stroke, 1);
        vra_box(v, (VrPt){0, -0.42f}, (VrPt){0.56f, 0.13f}, 0.10f, 0);
        vra_triangle(v, (VrPt){0, -0.62f}, (VrPt){-0.30f, -0.89f}, (VrPt){0.30f, -0.89f});
        return 1;
    case 'G':  // at its inner side, what the other fingers squeeze
        vra_box(v, (VrPt){-0.36f * m, 0}, (VrPt){0.56f, 0.82f}, 0.28f, 0);
        vra_letter(v, letter, (VrPt){-0.36f * m, 0}, 0.86f, v->stroke * 1.1f, 1);
        vra_box(v, (VrPt){0.41f * m, 0}, (VrPt){0.13f, 0.52f}, 0.10f, 0);
        vra_triangle(v, (VrPt){0.62f * m, 0}, (VrPt){0.89f * m, -0.30f}, (VrPt){0.89f * m, 0.30f});
        return 1;
    case 'S':
        if (way == '!') {
            vra_ring(v, (VrPt){0, 0}, VRA_REACH);
            vra_disc(v, (VrPt){0, 0}, 0.68f, 0);
            vra_letter(v, letter, (VrPt){0, 0}, 0.68f, v->stroke, 1);
        } else if (held) {
            vra_disc(v, (VrPt){0, 0}, VRA_REACH, 0);
            vra_letter(v, letter, (VrPt){0, 0}, 0.92f, v->stroke * 1.15f, 1);
        } else if (way == '|') {
            vra_ring(v, (VrPt){0, 0}, 0.62f);
            vra_letter(v, letter, (VrPt){0, 0}, 0.54f, v->stroke, 0);
            vra_arrow(v, '^', 0.89f, 0.71f, 0.38f);
            vra_arrow(v, 'v', 0.89f, 0.71f, 0.38f);
        } else if (way) {  // the top moves out of the arrow's way, so that both are as large as they can be
            VrPt at = {way == '<' ? 0.25f : way == '>' ? -0.25f : 0, way == '^' ? 0.25f : way == 'v' ? -0.25f : 0};
            vra_ring(v, at, 0.67f);
            vra_letter(v, letter, at, 0.58f, v->stroke, 0);
            vra_arrow(v, way, 0.88f, 0.56f, 0.40f);
        } else {
            vra_ring(v, (VrPt){0, 0}, 0.70f);
            vra_letter(v, letter, (VrPt){0, 0}, 0.62f, v->stroke, 0);
            for (const char* w = "^v<>"; *w; w++) vra_arrow(v, *w, 0.89f, 0.78f, 0.24f);
        }
        return 1;
    case 'M':
        if (held) vra_disc(v, (VrPt){0.15f * m, 0.15f}, 0.77f, 0);
        else vra_ring(v, (VrPt){0.15f * m, 0.15f}, 0.77f);
        for (int i = -1; i <= 1; i++) vra_line(v, (VrPt){0.15f * m - 0.28f, 0.15f + 0.26f * (float)i}, (VrPt){0.15f * m + 0.28f, 0.15f + 0.26f * (float)i}, 0.075f, held);
        if (hand >= 0) vra_badge(v, hand);
        return 1;
    case 'P':  // a firm press on it
        vra_frame(v, (VrPt){0.22f * m, 0.06f}, (VrPt){0.54f, 0.86f}, 0.54f);
        vra_box(v, (VrPt){0.22f * m, 0.06f}, (VrPt){0.30f, 0.62f}, 0.30f, 0);
        if (hand >= 0) vra_badge(v, hand);
        return 1;
    }
    return 0;
}

// A whole picture. Its height is 2 * VRA_REACH; a chord is wider than high in a line of text, and square where only a square is free.
typedef struct {
    VrArt art[3];                     // the parts, and a chord's plus
    struct { float x, y, k; } at[3];  // where the part's own square is, and its size
    int parts;
    float half_w, px;                 // of its height; pixels a unit
} VrPicture;
#define VRA_CHORD_W 1.42f  // of its height: as wide as the game's own touchpad

static inline int vra_picture(VrPicture* p, const char* name, float px, int square) {
    int chord = strchr(name, '+') != NULL, last = 0;
    memset(p, 0, sizeof *p);
    p->px = px;
    p->half_w = chord && !square ? VRA_CHORD_W : 1;
    p->at[0].k = 1;
    if (chord) {  // the held one above on the left, over its edge the other one, and the plus in the corner that is left
        float k = square ? 0.62f : 0.78f;
        p->at[1].x = VRA_REACH * (p->half_w - k);
        p->at[1].y = VRA_REACH * (1 - k);
        p->at[0].x = -p->at[1].x;
        p->at[0].y = -p->at[1].y;
        p->at[2].x = square ? 0.62f : 0.25f;
        p->at[2].y = square ? -0.64f : -0.70f;
        p->at[0].k = p->at[1].k = k;
        p->at[2].k = 1;
    }
    for (; !last; name++) {
        if (p->parts == 2) return 0;
        VrArt* v = &p->art[p->parts];
        float own = px * p->at[p->parts++].k;  // lines never get thinner than the eye can use
        v->line = fmaxf(0.075f, 0.80f / own);
        v->stroke = fmaxf(0.105f, 0.95f / own);
        if (!vra_part(v, &name) || v->full || (*name && *name != '+')) return 0;
        last = !*name;
    }
    if (chord) {
        VrArt* v = &p->art[p->parts++];
        float half = fmaxf(0.075f, 0.70f / px), r = 0.215f - half;
        vra_line(v, (VrPt){-r, 0}, (VrPt){r, 0}, half, 0);
        vra_line(v, (VrPt){0, -r}, (VrPt){0, r}, half, 0);
    }
    return 1;
}
// How much of the pixel at x, y is drawn, and how far it is from the picture's own area, in pixels (below 0: in it)
static inline float vra_look(const VrPicture* p, float x, float y, float* away) {
    float drawn = 0;
    *away = 1e9f;
    for (int i = 0; i < p->parts; i++) {
        VrPt q = {(x - p->at[i].x) / p->at[i].k, (y - p->at[i].y) / p->at[i].k};
        float d = 1e9f, whole = 1e9f, own = p->px * p->at[i].k;
        for (int k = 0; k < p->art[i].n; k++) {
            const VrShape* s = &p->art[i].s[k];
            float at = vra_distance(s, q);
            d = s->cut ? fmaxf(d, -at) : fminf(d, at);
            if (!s->cut) whole = fminf(whole, at);
        }
        float free = vra_clamp(whole * own - fmaxf(0.5f, 0.05f * p->px), 0, 1);  // each stands free of the one before
        drawn = fmaxf(drawn * free, vra_clamp(0.5f - d * own, 0, 1));
        *away = fminf(*away, whole * own);
    }
    return drawn;
}

// In a line of text: its width in pixels for a height, 0 if there is no such picture; and the picture, one byte a pixel.
static inline int d1_vrart_width(const char* name, int h) {
    VrPicture p;
    return vra_picture(&p, name, 10, 0) ? (int)lrintf(p.half_w * (float)h) : 0;
}
static inline void d1_vrart_text(const char* name, int w, int h, u8* cover) {
    VrPicture p;
    float px = (float)h / 2 / VRA_REACH, away;
    int ok = vra_picture(&p, name, px, 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            cover[y * w + x] = ok ? (u8)lrintf(vra_look(&p, ((float)x + 0.5f - (float)w / 2) / px, ((float)y + 0.5f - (float)h / 2) / px, &away) * 255) : 0;
}
// In place of a picture of the pad's button, n*n RGBA, straight alpha: light lines on dark, with a thin dark hem for a bright background.
// VRA_PRESSED: the other way round; VRA_OFF: dim, for a button that does nothing now.
enum { VRA_READY, VRA_PRESSED, VRA_OFF };
static inline void d1_vrart_button(const char* name, int n, int state, u8* rgba) {
    static const float lines[3] = {240, 40, 128}, area[3] = {48, 255, 48}, edges[3] = {32, 255, 32};
    VrPicture p;
    float hem = fmaxf(1.0f, (float)n * 0.03f), px = ((float)n / 2 - hem) / VRA_REACH, away;
    int ok = vra_picture(&p, name, px, 1);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            u8* q = rgba + (y * n + x) * 4;
            float in = ok ? vra_look(&p, ((float)x + 0.5f - (float)n / 2) / px, ((float)y + 0.5f - (float)n / 2) / px, &away) : 0;
            float fill = ok ? vra_clamp(0.5f - away, 0, 1) : 0, edge = ok ? 0.8f * vra_clamp((hem - away) / hem, 0, 1) : 0;
            float a = fmaxf(fill, edge), v = edges[state] + (area[state] - edges[state]) * fill;
            q[0] = q[1] = q[2] = (u8)lrintf(v + (lines[state] - v) * in);
            q[3] = (u8)lrintf(a * 255);
        }
}

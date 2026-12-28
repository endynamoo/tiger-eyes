// SPDX-License-Identifier: GPL-2.0-or-later
// Both eyes from one drawn frame (D1_VR=3): the arithmetic, without Vulkan and without the game.
//
// The game draws one picture, from the middle of the head, wide enough for both eyes. The renderer records each of its
// draws once and lets the GPU make two pictures of it (multiview, draw.c). The two differ only in the matrices that lead
// to the picture or back from it, and those are found in the constant buffers a draw reads, by what they do:
//   - to the picture:   M = A * P, where A ends in the camera's axes (world to picture, a light's volume to picture ...).
//                       The eye's is A * T^-1 * Pe.
//   - from the picture: M = P^-1 * A, or N * P^-1 * A where N turns pixels into the picture's -1..1 (depth buffer to
//                       position, in the camera's, the world's or a light's axes). The eye's is Pe^-1 * T * A, or N * that.
// P is the middle camera's projection, Pe the eye's, T the eye's place in the middle camera's axes. So everything between
// the two kinds stays as the game made it: positions, lights and shadows are the middle camera's, for both eyes, and
// nothing else in the buffers has to be understood.
//
// Highlights and reflections depend on where the light goes to. The view's constants say where the camera is: the eye's
// place goes there (eye_here). The deferred lights measure places from the camera instead, so their matrix is made to
// measure from the eye, and what else is measured from the camera moves with it; which constants those are is read
// out of each shader (eye_trace.h). A shader that isn't understood keeps the highlights the middle of the head sees.
//
// Which projection is the player's is learnt from the constants of the view itself: world to picture in rows 0 to 3,
// camera to world in rows 4 to 7 (read from the shaders of 56578 and from eboot+0x831070, which fills them). The two
// together give the projection, and the camera's direction and angles say whether it is the player's or another view:
// a shadow map's, a mirror's, the menu's.
//
// Matrices are as the game keeps them: row vectors, four rows of four floats.
#pragma once
#include <math.h>
#include <string.h>
#include "gcn_translate.h"

// What the camera code knows about a frame (d1vr.c). Axes of a camera: right, up, back; in game units.
typedef struct {
    unsigned id;
    float fwd[3], up[3];  // the middle camera, in the world's axes
    float edge[4];        // its picture's edges, tangents: left, right, up, down (left and down negative); straight ahead is in the middle
    float eye_edge[2][4];
    float off[2][3];      // each eye's place
    float axes[2][9];     // each eye's own right, up and back
    float depth[2][2];    // c and d of the world's and the weapon's projection, as the game's camera has them; 0: not known
} EyeCams;

typedef struct { double m[4][4]; } EyeM4;

static inline EyeM4 eye_mul(const EyeM4* a, const EyeM4* b) {
    EyeM4 r;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            double s = 0;
            for (int k = 0; k < 4; k++) s += a->m[i][k] * b->m[k][j];
            r.m[i][j] = s;
        }
    return r;
}

// x' = sx x + ox z, y' = sy y + oy z, w' = -z (z is behind); and z' = c z + d, the same for the middle and the eyes
typedef struct { double sx, sy, ox, oy; } EyeLens;
static inline EyeLens eye_lens(const float t[4]) {
    double x = (double)t[1] - t[0], y = (double)t[2] - t[3];
    return (EyeLens){2 / x, 2 / y, ((double)t[1] + t[0]) / x, ((double)t[2] + t[3]) / y};
}

// One of the player's projections (the world's and the weapon's differ in c and d), and each eye's.
typedef struct {
    double c, d;
    EyeLens mid, lens[2];
    EyeM4 place[2], back[2];  // the eye's axes to the middle camera's, and the other way
    unsigned id;              // the EyeCams it was made with
} EyeView;

static inline EyeView eye_view_make(const EyeCams* cam, double c, double d) {
    EyeView v = {.c = c, .d = d, .mid = eye_lens(cam->edge), .id = cam->id};
    for (int e = 0; e < 2; e++) {
        EyeM4 *t = &v.place[e], *b = &v.back[e];
        v.lens[e] = eye_lens(cam->eye_edge[e]);
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) t->m[i][j] = b->m[j][i] = cam->axes[e][3 * i + j];
            t->m[3][i] = cam->off[e][i];
        }
        t->m[3][3] = b->m[3][3] = 1;
        for (int j = 0; j < 3; j++)
            for (int k = 0; k < 3; k++) b->m[3][j] -= t->m[3][k] * b->m[k][j];
    }
    return v;
}

// Are these a view's constants (rows: at least 8)? 0: no. 1: the player's, seen through one of cams; c and d are its
// projection's. 2: another view's.
static inline int eye_scope(const float (*r)[4], const EyeCams* cams, int ncams, int* which, double* c, double* d) {
    // camera to world: three axes at right angles and a place
    if (!(fabsf(r[7][3] - 1) < 1e-6f) || !(fabsf(r[4][3]) < 1e-6f) || !(fabsf(r[5][3]) < 1e-6f) || !(fabsf(r[6][3]) < 1e-6f)) return 0;
    for (int i = 4; i < 7; i++)
        for (int j = i; j < 7; j++) {
            float s = r[i][0] * r[j][0] + r[i][1] * r[j][1] + r[i][2] * r[j][2];
            if (!(fabsf(s - (i == j)) < 2e-3f)) return 0;
        }
    EyeM4 cw, wp;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) { cw.m[i][j] = r[4 + i][j]; wp.m[i][j] = r[i][j]; }
    EyeM4 p = eye_mul(&cw, &wp);  // the projection alone
    if (!(fabs(p.m[0][1]) < 2e-3) || !(fabs(p.m[1][0]) < 2e-3) || !(p.m[0][0] > 0) || !(p.m[1][1] > 0)) return 0;
    if (!(fabs(p.m[2][3] + 1) < 2e-3) || !(fabs(p.m[0][3]) < 2e-3) || !(fabs(p.m[1][3]) < 2e-3)) return 2;  // no perspective, or none we know
    for (int k = 0; k < ncams; k++) {
        const EyeCams* m = &cams[k];
        double sx = 2 / ((double)m->edge[1] - m->edge[0]), sy = 2 / ((double)m->edge[2] - m->edge[3]);
        if (fabs(p.m[0][0] - sx) > 2e-3 * sx || fabs(p.m[1][1] - sy) > 2e-3 * sy) continue;
        float f = 0, u = 0;
        for (int i = 0; i < 3; i++) { f -= r[6][i] * m->fwd[i]; u += r[5][i] * m->up[i]; }
        if (f < 0.99999f || u < 0.99999f) continue;
        *which = k;
        *c = p.m[2][2];
        *d = p.m[3][2];
        // Far from the world's origin the product above has lost most of d. The game's camera has it whole; its depth is
        // turned round for the GPU or not (z' = w' - z', eboot+0x81338d).
        double best = 0.05;
        for (int q = 0; q < 4; q++) {
            double qc = m->depth[q >> 1][0], qd = m->depth[q >> 1][1];
            if (qd == 0) continue;
            if (q & 1) { qc = -1 - qc; qd = -qd; }
            double off = fabs(p.m[2][2] - qc) + fabs(p.m[3][2] - qd);
            if (off < best) { best = off; *c = qc; *d = qd; }
        }
        return *d != 0;
    }
    return 2;
}

enum { EYE_M_NONE, EYE_M_TO, EYE_M_FROM, EYE_M_PIXELS };
// What the four rows at r do, as seen by one of the player's projections. EYE_M_PIXELS: w and h are the picture's size.
static inline int eye_matrix(const float (*r)[4], const EyeView* v, double* w, double* h) {
    double c = v->c, d = v->d;
    // to the picture: z' and w' come from the same distance, whatever stands before the projection
    double slack = 2e-3 * fabs(d) + 4e-7 * (fabs(r[3][2]) + fabs(c * r[3][3]));  // a float's own rounding far from the origin
    if (fabs(r[3][2] + c * r[3][3] - d) < slack) {
        double n = 0, x = 0, off = 0;
        for (int i = 0; i < 3; i++) {
            n += (double)r[i][3] * r[i][3];
            x += (double)r[i][0] * r[i][0];
            off = fmax(off, fabs(r[i][2] + c * r[i][3]));
        }
        if (n > 1e-12 && x > 1e-12 && off < 1e-5 * sqrt(n)) return EYE_M_TO;
    }
    // from the picture: w is what the depth buffer's value says about the distance, and nothing across or up changes it
    if (fabs(r[2][3] * d - 1) < 2e-3 && fabs(r[3][3] * d - c) < 2e-3 && fabs(r[0][3] * d) < 1e-6 && fabs(r[1][3] * d) < 1e-6) {
        double n0 = 0, n1 = 0, s0 = 0, s1 = 0;
        for (int i = 0; i < 3; i++) {
            n0 += (double)r[0][i] * r[0][i];
            n1 += (double)r[1][i] * r[1][i];
            // where the camera itself is comes in through w, by c / d: out with it
            double at = r[3][i] - c * r[2][i];
            s0 += at * r[0][i];
            s1 += at * r[1][i];
        }
        if (!(n0 > 0) || !(n1 > 0)) return EYE_M_NONE;
        // the middle of the picture is at 0, 0, or half a picture away in pixels: how far, in steps of rows 0 and 1
        double x = -2 * s0 / n0, y = -2 * s1 / n1;
        if (fabs(x) < 0.5 && fabs(y) < 0.5) return EYE_M_FROM;
        if (x > 8 && y > 8 && x < 20000 && y < 20000) { *w = x; *h = y; return EYE_M_PIXELS; }
    }
    return EYE_M_NONE;
}
// Of a matrix from the picture: what it does after the projection is undone. Its first three rows are the middle camera's axes
// in the axes the places are in, the fourth is where the camera is there.
static inline EyeM4 eye_after(int kind, const float (*r)[4], const EyeView* v, double w, double h) {
    const EyeLens* p = &v->mid;
    EyeM4 a;
    for (int j = 0; j < 4; j++) {
        double X = r[0][j], Y = r[1][j], Z = r[2][j], W = r[3][j];
        if (kind == EYE_M_PIXELS) { X *= w / 2; Y *= -h / 2; W += X - Y; }
        a.m[0][j] = p->sx * X;
        a.m[1][j] = p->sy * Y;
        a.m[2][j] = p->ox * X + p->oy * Y + v->c * Z - W;
        a.m[3][j] = v->d * Z;
    }
    return a;
}
// Are the places measured from the camera?
static inline int eye_centred(const EyeM4* a) { return fabs(a->m[3][0]) < 1e-4 && fabs(a->m[3][1]) < 1e-4 && fabs(a->m[3][2]) < 1e-4 && fabs(a->m[3][3] - 1) < 1e-2; }
// How far each eye is from the camera in those axes: 1. -1: these rows lead to places measured from somewhere else, which
// are the same for both eyes. 0: to none.
static inline int eye_offset(const float (*r)[4], const EyeView* v, double w, double h, double off[2][3]) {
    double pw = 0, ph = 0;
    int kind = eye_matrix(r, v, &pw, &ph);
    if (kind != EYE_M_FROM && kind != EYE_M_PIXELS) return 0;
    if (w > 0 && h > 0 && fabs(pw - w) < 0.05 * w && fabs(ph - h) < 0.05 * h) { pw = w; ph = h; }
    EyeM4 a = eye_after(kind, r, v, pw, ph);
    if (!eye_centred(&a)) return -1;
    for (int e = 0; e < 2; e++)
        for (int j = 0; j < 3; j++) {
            off[e][j] = 0;
            for (int k = 0; k < 3; k++) off[e][j] += v->place[e].m[3][k] * a.m[k][j];
        }
    return 1;
}
// The same four rows for eye e. own: places measured from the camera are then measured from the eye.
static inline void eye_matrix_for(int kind, const float (*r)[4], const EyeView* v, int e, double w, double h, int own, float (*out)[4]) {
    const EyeLens *p = &v->mid, *q = &v->lens[e];
    EyeM4 a, m;
    if (kind == EYE_M_TO) {
        for (int i = 0; i < 4; i++) {  // A, without the depth's column: what was there is known better
            double z = -(double)r[i][3];
            a.m[i][0] = (r[i][0] - p->ox * z) / p->sx;
            a.m[i][1] = (r[i][1] - p->oy * z) / p->sy;
            a.m[i][2] = z;
            a.m[i][3] = i == 3;
        }
        a = eye_mul(&a, &v->back[e]);
        for (int i = 0; i < 4; i++) {
            double z = a.m[i][2];
            m.m[i][0] = q->sx * a.m[i][0] + q->ox * z;
            m.m[i][1] = q->sy * a.m[i][1] + q->oy * z;
            m.m[i][2] = v->c * z + v->d * a.m[i][3];
            m.m[i][3] = -z;
        }
    } else {
        EyeM4 mid = eye_after(kind, r, v, w, h);
        a = eye_mul(&v->place[e], &mid);
        if (own && eye_centred(&mid)) memcpy(a.m[3], mid.m[3], sizeof mid.m[3]);
        for (int j = 0; j < 4; j++) {
            double X = a.m[0][j] / q->sx, Y = a.m[1][j] / q->sy, Z = a.m[3][j] / v->d;
            double W = q->ox * X + q->oy * Y - a.m[2][j] + v->c * Z;
            if (kind == EYE_M_PIXELS) { W += Y - X; X *= 2 / w; Y *= -2 / h; }
            m.m[0][j] = X; m.m[1][j] = Y; m.m[2][j] = Z; m.m[3][j] = W;
        }
    }
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) out[i][j] = (float)m.m[i][j];
}

enum { EYE_VIEW = 1, EYE_OTHER = 2, EYE_TO = 4, EYE_FROM = 8 };  // what a buffer held
// Looks for matrices of the player's views in rows rows of constants, and writes each eye's version of the buffer when
// there are any: left and right already hold a copy. w, h: the size of the picture being drawn, 0 if unknown. own: as above.
static inline unsigned eye_patch(const float (*r)[4], int rows, const EyeView* views, int nviews, double w, double h, int own, float (*left)[4], float (*right)[4]) {
    unsigned found = 0;
    for (int i = 0; i + 4 <= rows; i++)
        for (int k = 0; k < nviews; k++) {
            double pw = 0, ph = 0;
            int kind = eye_matrix(r + i, &views[k], &pw, &ph);
            if (!kind) continue;
            if (kind == EYE_M_PIXELS && w > 0 && h > 0 && fabs(pw - w) < 0.05 * w && fabs(ph - h) < 0.05 * h) { pw = w; ph = h; }
            eye_matrix_for(kind, r + i, &views[k], 0, pw, ph, own, left + i);
            eye_matrix_for(kind, r + i, &views[k], 1, pw, ph, own, right + i);
            found |= kind == EYE_M_TO ? EYE_TO : EYE_FROM;
            i += 3;
            break;
        }
    return found;
}
// The view's own constants r (eye_scope) say where the camera is: where eye e is.
static inline void eye_here(const float (*r)[4], const EyeView* v, int e, float (*out)[4]) {
    for (int j = 0; j < 3; j++) {
        double s = r[7][j];
        for (int k = 0; k < 3; k++) s += v->place[e].m[3][k] * r[4 + k][j];
        out[7][j] = (float)s;
    }
}
// A constant of a shader whose places are measured from the eye now, off further on than before. rows: how many there are.
static inline int eye_move(const GcnEyeRule* q, const double off[3], int rows, float (*out)[4]) {
    float* c = &out[0][0];
    if (q->dw >= rows * 4) return 0;
    double s = c[q->dw];
    if (q->kind == GCN_EYE_POINT) s += q->sign * off[q->axis];
    else {
        int step = q->kind == GCN_EYE_ROW ? 4 : 1, first = q->dw - 3 * step;
        if (first < 0) return 0;
        for (int i = 0; i < 3; i++) s += off[i] * c[first + i * step];
    }
    c[q->dw] = (float)s;
    return 1;
}

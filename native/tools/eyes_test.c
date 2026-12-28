// SPDX-License-Identifier: GPL-2.0-or-later
// Both eyes from one drawn frame (src/eyes.h): the matrices found in made-up constant buffers, and each eye's version of
// them, against eye cameras built here on their own. No GPU, headset or game needed.
#include "../src/eyes.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static double rnd(double lo, double hi) {
    static unsigned s = 4711;
    s = s * 1103515245u + 12345u;
    return lo + (hi - lo) * ((s >> 8) & 0xFFFF) / 65535.0;
}
static EyeM4 one(void) { return (EyeM4){{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}}; }
static EyeM4 inverse(EyeM4 a) {
    EyeM4 b = one();
    for (int c = 0; c < 4; c++) {
        int p = c;
        for (int i = c + 1; i < 4; i++) if (fabs(a.m[i][c]) > fabs(a.m[p][c])) p = i;
        for (int j = 0; j < 4; j++) {
            double t = a.m[c][j]; a.m[c][j] = a.m[p][j]; a.m[p][j] = t;
            t = b.m[c][j]; b.m[c][j] = b.m[p][j]; b.m[p][j] = t;
        }
        double k = 1 / a.m[c][c];
        for (int j = 0; j < 4; j++) { a.m[c][j] *= k; b.m[c][j] *= k; }
        for (int i = 0; i < 4; i++) {
            double f = a.m[i][c];
            for (int j = 0; i != c && j < 4; j++) { a.m[i][j] -= f * a.m[c][j]; b.m[i][j] -= f * b.m[c][j]; }
        }
    }
    return b;
}
// axes turned by three angles, at a place
static EyeM4 pose(double yaw, double pitch, double roll, double x, double y, double z) {
    double c = cos(yaw), s = sin(yaw), cp = cos(pitch), sp = sin(pitch), cr = cos(roll), sr = sin(roll);
    EyeM4 a = {{{c, s, 0, 0}, {-s, c, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}}, b = {{{1, 0, 0, 0}, {0, cp, sp, 0}, {0, -sp, cp, 0}, {0, 0, 0, 1}}};
    EyeM4 r = {{{cr, 0, sr, 0}, {0, 1, 0, 0}, {-sr, 0, cr, 0}, {0, 0, 0, 1}}}, m = eye_mul(&b, &a);
    m = eye_mul(&r, &m);
    m.m[3][0] = x; m.m[3][1] = y; m.m[3][2] = z;
    return m;
}
static EyeM4 projection(const float t[4], double c, double d) {
    double x = (double)t[1] - t[0], y = (double)t[2] - t[3];
    return (EyeM4){{{2 / x, 0, 0, 0}, {0, 2 / y, 0, 0}, {(t[1] + t[0]) / x, (t[2] + t[3]) / y, c, -1}, {0, 0, d, 0}}};
}
static void put(float (*r)[4], EyeM4 m) {
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r[i][j] = (float)m.m[i][j];
}
static void apply(const double v[4], const float (*r)[4], double out[4]) {
    for (int j = 0; j < 4; j++) { out[j] = 0; for (int i = 0; i < 4; i++) out[j] += v[i] * r[i][j]; }
}
static void apply4(const double v[4], const EyeM4* m, double out[4]) {
    for (int j = 0; j < 4; j++) { out[j] = 0; for (int i = 0; i < 4; i++) out[j] += v[i] * m->m[i][j]; }
}

typedef struct { EyeCams cams; EyeM4 cam, world[2], proj, eproj[2]; double c, d, pc, pd; } Scene;
// A camera in the world, its two eyes, and the game's near and far; own: each eye with edges of its own, and turned out
static Scene scene(int turned, int own, double far_away) {
    Scene s = {0};
    double n = 0.05, f = 4000;
    s.pc = f / (n - f); s.pd = n * s.pc;
    s.c = turned ? -1 - s.pc : s.pc; s.d = turned ? -s.pd : s.pd;
    s.cam = pose(rnd(-3, 3), rnd(-1.4, 1.4), rnd(-0.5, 0.5), rnd(-far_away, far_away), rnd(-far_away, far_away), rnd(-50, 50));
    float x = (float)rnd(0.8, 1.5), y = (float)rnd(0.7, 1.4);
    s.cams.id = 7;
    float edge[4] = {-x, x, y, -y};
    memcpy(s.cams.edge, edge, sizeof edge);
    for (int i = 0; i < 3; i++) { s.cams.up[i] = (float)s.cam.m[1][i]; s.cams.fwd[i] = (float)-s.cam.m[2][i]; }
    for (int e = 0; e < 2; e++) {
        double cant = own ? (e ? -0.09 : 0.09) : 0;
        EyeM4 eye = {{{cos(cant), 0, -sin(cant), 0}, {0, 1, 0, 0}, {sin(cant), 0, cos(cant), 0}, {e ? 0.032 : -0.032, own ? 0.001 : 0, own ? -0.002 : 0, 1}}};
        for (int i = 0; i < 3; i++) {
            s.cams.off[e][i] = (float)eye.m[3][i];
            for (int j = 0; j < 3; j++) s.cams.axes[e][3 * i + j] = (float)eye.m[i][j];
        }
        float o[4] = {e ? -0.8f * x : -x, e ? x : 0.8f * x, y, -0.9f * y};
        memcpy(s.cams.eye_edge[e], own ? o : edge, sizeof o);
        s.world[e] = eye_mul(&eye, &s.cam);
        s.eproj[e] = projection(s.cams.eye_edge[e], s.c, s.d);
    }
    s.proj = projection(edge, s.c, s.d);
    s.cams.depth[0][0] = (float)s.pc; s.cams.depth[0][1] = (float)s.pd;
    s.cams.depth[1][0] = (float)(s.pc * 0.88); s.cams.depth[1][1] = (float)(s.pd * 0.88);
    return s;
}
static void scope(const Scene* s, float (*r)[4]) {
    EyeM4 view = inverse(s->cam), vp = eye_mul(&view, &s->proj);
    put(r, vp);
    put(r + 4, s->cam);
}
// a point the camera sees
static void point(const Scene* s, double p[4]) {
    double z = rnd(0.4, 60), v[4] = {rnd(-0.6, 0.6) * z, rnd(-0.6, 0.6) * z, -z, 1};
    apply4(v, &s->cam, p);
}

static void test_eyes(void) {
    for (int n = 0; n < 20000; n++) {
        int turned = n & 1, own = n >> 1 & 1;
        double away = n % 3 == 0 ? 0 : n % 3 == 1 ? 60 : 1500;
        Scene s = scene(turned, own, away);
        float r[13][4] = {{0}};
        scope(&s, r);
        int which = -1;
        double c = 0, d = 0;
        assert(eye_scope(r, &s.cams, 1, &which, &c, &d) == 1 && which == 0);
        assert(fabs(c - s.c) < 1e-6 && fabs(d - s.d) < 1e-6);
        EyeView v = eye_view_make(&s.cams, c, d);

        // constants with a light in them: its volume to the picture, and pixels back to the light, both among other things
        const double w = 2688, h = 2880;
        EyeM4 view = inverse(s.cam), light = pose(rnd(-3, 3), rnd(-1, 1), 0, s.cam.m[3][0] + rnd(-20, 20), s.cam.m[3][1] + rnd(-20, 20), s.cam.m[3][2] + rnd(-5, 5));
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) light.m[i][j] *= 7;
        EyeM4 to = eye_mul(&light, &view), pix = {{{2 / w, 0, 0, 0}, {0, -2 / h, 0, 0}, {0, 0, 1, 0}, {-1, 1, 0, 1}}}, from = inverse(s.proj), rel = s.cam;
        to = eye_mul(&to, &s.proj);
        rel.m[3][0] = rel.m[3][1] = rel.m[3][2] = 0;  // the world's axes, from the camera: how the game keeps its lights
        from = eye_mul(&from, &rel);
        EyeM4 ndc = from;
        from = eye_mul(&pix, &from);
        float cb[24][4], eye[2][24][4];
        for (int i = 0; i < 24; i++) for (int j = 0; j < 4; j++) cb[i][j] = (float)rnd(-2, 2);
        put(cb + 3, from);
        put(cb + 8, ndc);
        put(cb + 15, to);
        memcpy(eye[0], cb, sizeof cb);
        memcpy(eye[1], cb, sizeof cb);
        assert(eye_patch(cb, 24, &v, 1, n & 4 ? w : 0, h, 0, eye[0], eye[1]) == (EYE_TO | EYE_FROM));
        float seen[2][13][4];
        memcpy(seen[0], r, sizeof r);
        memcpy(seen[1], r, sizeof r);
        assert(eye_patch(r, 13, &v, 1, w, h, 0, seen[0], seen[1]) == EYE_TO);
        // places measured from the eye instead: what else is measured from the camera goes with them, and sums stay the same
        float mine[2][24][4], abs[4][4], here[2][13][4];
        double off[2][3], other[2][3];
        memcpy(mine[0], cb, sizeof cb);
        memcpy(mine[1], cb, sizeof cb);
        assert(eye_patch(cb, 24, &v, 1, n & 4 ? w : 0, h, 1, mine[0], mine[1]) == (EYE_TO | EYE_FROM));
        assert(eye_offset(cb + 3, &v, n & 4 ? w : 0, h, off) == 1 && eye_offset(cb + 8, &v, w, h, other) == 1);
        EyeM4 unproj = inverse(s.proj), whole = eye_mul(&unproj, &s.cam);
        put(abs, whole);
        assert(!away || eye_offset(abs, &v, w, h, other) != 1);  // (far out its floats may not even say what it is)
        assert(!eye_offset(cb + 15, &v, w, h, other));
        static const GcnEyeRule rule[3] = {{0, GCN_EYE_POINT, 1, -1, 1}, {0, GCN_EYE_PLANE, 0, 0, 7}, {0, GCN_EYE_ROW, 0, 0, 22 * 4 + 2}};
        for (int e = 0; e < 2; e++) {
            for (int i = 0; i < 3; i++) assert(eye_move(&rule[i], off[e], 24, mine[e]) && !eye_move(&rule[i], off[e], 0, mine[e]));
            memcpy(here[e], r, sizeof r);
            eye_here(r, &v, e, here[e]);
            assert(!memcmp(here[e], r, 7 * 16) && !memcmp(here[e] + 8, r + 8, 5 * 16) && here[e][7][3] == 1);
            for (int i = 0; i < 3; i++) assert(fabs(here[e][7][i] - s.world[e].m[3][i]) < 1e-5 + 2e-7 * away);
            EyeM4 ev = inverse(s.world[e]), evp = eye_mul(&ev, &s.eproj[e]);
            for (int k = 0; k < 4; k++) {
                double p[4], clip[4], from_eye[4], x[3], y[3], dist = 0, err = 0;
                point(&s, p);
                apply4(p, &evp, clip);
                if (clip[3] < 0.2) continue;
                for (int i = 0; i < 3; i++) clip[i] /= clip[3];
                clip[3] = 1;
                apply(clip, mine[e] + 8, from_eye);
                for (int i = 0; i < 3; i++) {
                    y[i] = p[i] - s.world[e].m[3][i];
                    x[i] = p[i] - s.cam.m[3][i];
                    dist += y[i] * y[i];
                    err += (from_eye[i] / from_eye[3] - y[i]) * (from_eye[i] / from_eye[3] - y[i]);
                }
                assert(sqrt(err) < 2e-3 * sqrt(dist) + 1e-4);
                double before[3] = {cb[0][1] - x[1], cb[1][3], cb[22][2]}, after[3] = {mine[e][0][1] - y[1], mine[e][1][3], mine[e][22][2]};
                for (int i = 0; i < 3; i++) {
                    before[1] += cb[1][i] * x[i]; after[1] += mine[e][1][i] * y[i];
                    before[2] += cb[19 + i][2] * x[i]; after[2] += mine[e][19 + i][2] * y[i];
                }
                for (int i = 0; i < 3; i++) assert(fabs(before[i] - after[i]) < 1e-5 + 1e-6 * sqrt(dist));
            }
        }
        for (int e = 0; e < 2; e++) {
            for (int i = 0; i < 24; i++)
                if (i < 3 || i == 7 || (i > 11 && i < 15) || i > 18) assert(!memcmp(eye[e][i], cb[i], 16));  // nothing else is touched
            assert(!memcmp(seen[e] + 4, r + 4, 9 * 16));
            EyeM4 ev = inverse(s.world[e]), evp = eye_mul(&ev, &s.eproj[e]);
            for (int k = 0; k < 4; k++) {
                double p[4], want[4], got[4];
                point(&s, p);
                apply4(p, &evp, want);
                if (want[3] < 0.2) continue;
                double tol = 2e-4 + 4e-6 * away;  // what floats leave of a place that far out
                apply(p, seen[e], got);
                assert(fabs(got[0] / got[3] - want[0] / want[3]) < tol && fabs(got[1] / got[3] - want[1] / want[3]) < tol);
                // through the light's own volume
                double q[4], l[4];
                EyeM4 li = inverse(light);
                apply4(p, &li, q);
                apply(q, eye[e] + 15, l);
                assert(fabs(l[0] / l[3] - want[0] / want[3]) < tol && fabs(l[1] / l[3] - want[1] / want[3]) < tol);
                // and back from the pixel the eye sees it at, by its depth: the same place, from the middle camera
                double z = want[2] / want[3], at[4] = {(want[0] / want[3] + 1) * w / 2, (1 - want[1] / want[3]) * h / 2, z, 1};
                double back[4], clip[4] = {want[0] / want[3], want[1] / want[3], z, 1}, dist = 0, off = 0, off2 = 0;
                apply(at, eye[e] + 3, back);
                for (int i = 0; i < 3; i++) { double x = p[i] - s.cam.m[3][i]; dist += x * x; off += (back[i] / back[3] - x) * (back[i] / back[3] - x); }
                assert(sqrt(off) < 2e-3 * sqrt(dist) + 1e-4);
                apply(clip, eye[e] + 8, back);
                for (int i = 0; i < 3; i++) { double x = p[i] - s.cam.m[3][i]; off2 += (back[i] / back[3] - x) * (back[i] / back[3] - x); }
                assert(sqrt(off2) < 2e-3 * sqrt(dist) + 1e-4);
            }
        }
    }
}

static void test_others(void) {
    int false_hits = 0;
    for (int n = 0; n < 20000; n++) {
        Scene s = scene(n & 1, 0, 100);
        float r[13][4] = {{0}};
        int which;
        double c, d;
        // a shadow map's view, a mirror's, one with another lens, one looking elsewhere: views, but not the player's
        EyeM4 view = inverse(s.cam), ortho = {{{0.02, 0, 0, 0}, {0, 0.02, 0, 0}, {0, 0, -0.001, 0}, {0, 0, 0.5, 1}}}, m = eye_mul(&view, &ortho);
        put(r, m);
        put(r + 4, s.cam);
        assert(eye_scope(r, &s.cams, 1, &which, &c, &d) == 2);
        scope(&s, r);
        assert(eye_scope(r, &s.cams, 0, &which, &c, &d) == 2);
        Scene t = s;
        t.cams.edge[0] *= 1.1f; t.cams.edge[1] *= 1.1f;
        assert(eye_scope(r, &t.cams, 1, &which, &c, &d) == 2);
        t = scene(n & 1, 0, 100);
        scope(&t, r);
        assert(eye_scope(r, &s.cams, 1, &which, &c, &d) == 2);
        // and constants that are no view at all
        for (int i = 0; i < 13; i++) for (int j = 0; j < 4; j++) r[i][j] = (float)rnd(-1, 1);
        assert(!eye_scope(r, &s.cams, 1, &which, &c, &d));
        EyeView v = eye_view_make(&s.cams, s.c, s.d);
        float a[13][4], b[13][4];
        false_hits += eye_patch(r, 13, &v, 1, 1920, 1080, 0, a, b) != 0;
        float zero[13][4] = {{0}};
        assert(!eye_patch(zero, 13, &v, 1, 1920, 1080, 0, a, b));
        // a model's place in the world, and a shadow map's matrix: neither leads to the player's picture
        put(zero, s.cam);
        put(zero + 4, m);
        put(zero + 8, one());
        assert(!eye_patch(zero, 13, &v, 1, 1920, 1080, 0, a, b));
    }
    assert(!false_hits);
}

int main(void) {
    test_eyes();
    test_others();
    puts("eyes_test: ok");
    return 0;
}

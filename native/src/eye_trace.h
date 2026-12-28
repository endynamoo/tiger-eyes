// SPDX-License-Identifier: GPL-2.0-or-later
// What a pixel shader does with the place it works out from a pixel and its depth (D1_VR=3, eyes.h).
//
// The game's lights are done in the axes of the world measured from the camera: the place comes out of
//     (x, y, depth, 1) * M,  divided by its w,
// and the way to the camera is that place itself, turned round. For a highlight as each eye sees it, the place has to be
// measured from that eye. Then whatever else is measured from the camera must be, too: a light's place, or the last row of a
// matrix into its shadow map. Those constants differ from shader to shader, but they have one thing in common: each
// is added to a sum of the place's coordinates. If p is moved by d, k . p + c stays what it was with c + k . d in place of c.
//
// So the shader is followed here with sums of products in the registers instead of numbers. Where such a sum is
// used for anything but another sum (a product of two of them, a square root, a comparison) it has to be of the form k . p + c
// with a c that can be moved, or k . p alone in a product: a direction, which is meant to be the eye's own. Everything the
// shader does with p must fit, else it says "not understood", and the lights stay as the middle of the head sees them.
//
// Part of gcn_translate.c, which calls it for each instruction it translates.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { ET_NONE, ET_PX, ET_PY, ET_X, ET_Y, ET_Z, ET_W, ET_IW, ET_FREE = 16 };  // symbols: the pixel, the place before its divide, 1 / w
enum { ET_TERMS = 16, ET_FACTORS = 4, ET_SYMS = 4096, ET_SINKS = 640, ET_RULES = 64 };
typedef struct { uint16_t s[ET_FACTORS]; float k; } EtTerm;  // factors in order, 0: none
typedef struct { int n; EtTerm t[ET_TERMS]; } EtPoly;
typedef struct { uint8_t cst, taint, mixed, alone; uint16_t key, dw; } EtSym;  // cst: a constant: dword dw of buffer key
typedef struct { EtPoly v[256], s[128]; } EtRegs;
enum { ET_DEEP = 6, ET_JUMPS = 12 };
typedef struct {
    EtRegs r;
    EtRegs* keep[ET_DEEP];                           // the registers as they were where the lanes were parted
    struct { EtRegs* r; int to, level; } jump[ET_JUMPS];  // and where a branch leaves for an instruction further on
    uint8_t saved[128];                              // s[i..i+2) holds exec, or part of it, as it was this many partings deep, + 1
    uint8_t fewer;                                   // since the last parting some lanes were left out: those not in s[fewer - 1..]
    EtSym sym[ET_SYMS];
    int nsym, level, njump, dead, bad, found, over;  // dead: right after a jump, until something jumps here
    const char* why;                                 // the first thing not understood
    uint16_t mkey, mrow;               // the matrix: rows mrow.. of buffer mkey
    int nsink, cap;
    struct { EtPoly p; uint8_t other; } *sink;  // other: used for something no direction can be
} EyeTrace;

static int et_place(const EtTerm* t) { for (int i = 0; i < ET_FACTORS; i++) if (t->s[i] >= ET_X && t->s[i] <= ET_Z) return t->s[i]; return 0; }
static int et_has(const EtPoly* p) { for (int i = 0; i < p->n; i++) if (et_place(&p->t[i])) return 1; return 0; }
static int et_in(const EtTerm* t, uint16_t s) { for (int i = 0; i < ET_FACTORS; i++) if (t->s[i] == s) return 1; return 0; }
static EtPoly et_num(float k) { EtPoly p = {.n = k != 0}; p.t[0].k = k; return p; }
static EtPoly et_one(uint16_t s) { EtPoly p = {.n = 1}; p.t[0].s[ET_FACTORS - 1] = s; p.t[0].k = 1; return p; }
static uint16_t et_new(EyeTrace* t, EtSym s) {
    if (t->nsym >= ET_SYMS) { t->over = 1; return ET_SYMS - 1; }
    t->sym[t->nsym] = s;
    return (uint16_t)t->nsym++;
}
static int et_term(EtTerm* t, const uint16_t* s, int n) {  // 0: too many factors. w * 1/w goes
    uint16_t f[3 * ET_FACTORS];
    int m = 0, w = 0, iw = 0;
    for (int i = 0; i < n; i++) { w += s[i] == ET_W; iw += s[i] == ET_IW; }
    int gone = w < iw ? w : iw, dw = gone, diw = gone;
    for (int i = 0; i < n; i++) {
        if (!s[i] || (s[i] == ET_W && dw && dw--) || (s[i] == ET_IW && diw && diw--)) continue;
        f[m++] = s[i];
    }
    if (m > ET_FACTORS) return 0;
    for (int i = 1; i < m; i++)
        for (int j = i; j && f[j] < f[j - 1]; j--) { uint16_t x = f[j]; f[j] = f[j - 1]; f[j - 1] = x; }
    memset(t->s, 0, sizeof t->s);
    for (int i = 0; i < m; i++) t->s[ET_FACTORS - m + i] = f[i];
    return 1;
}
static int et_put(EtPoly* p, const EtTerm* t) {
    for (int i = 0; i < p->n; i++)
        if (!memcmp(p->t[i].s, t->s, sizeof t->s)) {
            p->t[i].k += t->k;
            if (fabsf(p->t[i].k) < 1e-12f) p->t[i] = p->t[--p->n];
            return 1;
        }
    if (t->k == 0) return 1;
    if (p->n == ET_TERMS) return 0;
    p->t[p->n++] = *t;
    return 1;
}
static void et_bad(EyeTrace* t, const char* why) { t->bad = 1; if (!t->why) t->why = why; }
static void et_sink(EyeTrace* t, const EtPoly* p, int other) {
    for (int i = 0; i < p->n; i++) for (int j = 0; j < ET_FACTORS; j++) if (t->sym[p->t[i].s[j]].mixed) et_bad(t, "used after lanes joined");
    if (!et_has(p)) {
        for (int i = 0; i < p->n; i++) for (int j = 0; j < ET_FACTORS; j++) if (p->t[i].s[j]) t->sym[p->t[i].s[j]].alone = 1;
        return;
    }
    if (t->nsink == ET_SINKS) { t->over = 1; return; }
    if (t->nsink == t->cap) {
        void* q = realloc(t->sink, (size_t)(t->cap ? t->cap * 2 : 32) * sizeof *t->sink);
        if (!q) { t->over = 1; return; }
        t->sink = q;
        t->cap = t->cap ? t->cap * 2 : 32;
    }
    t->sink[t->nsink].p = *p;
    t->sink[t->nsink++].other = (uint8_t)other;
}
// Something no longer followed is made of these.
static EtPoly et_opaque(EyeTrace* t, const EtPoly* const* in, int n, int other) {
    EtSym s = {0};
    for (int i = 0; i < n; i++) {
        s.taint |= (uint8_t)et_has(in[i]);
        for (int k = 0; k < in[i]->n; k++)
            for (int j = 0; j < ET_FACTORS; j++) {
                const EtSym* q = &t->sym[in[i]->t[k].s[j]];
                s.taint |= q->taint;
            }
        et_sink(t, in[i], other);
    }
    return et_one(et_new(t, s));
}
static EtPoly et_add(EyeTrace* t, const EtPoly* a, const EtPoly* b, float k) {
    EtPoly r = *a;
    int ok = 1;
    for (int i = 0; i < b->n && ok; i++) { EtTerm x = b->t[i]; x.k *= k; ok = et_put(&r, &x); }
    return ok ? r : et_opaque(t, (const EtPoly*[]){a, b}, 2, 1);
}
static int et_followed(const EyeTrace* t, const EtPoly* p) {  // made of the shader's constants and numbers alone?
    for (int i = 0; i < p->n; i++)
        for (int j = 0; j < ET_FACTORS; j++) { uint16_t s = p->t[i].s[j]; if (s >= ET_FREE && !t->sym[s].cst) return 0; }
    return 1;
}
static EtPoly et_mul(EyeTrace* t, const EtPoly* a, const EtPoly* b) {
    int pa = et_has(a), pb = et_has(b);
    if ((pa && pb) || (pa && !et_followed(t, b)) || (pb && !et_followed(t, a))) return et_opaque(t, (const EtPoly*[]){a, b}, 2, 0);
    EtPoly r = {0};
    for (int i = 0; i < a->n; i++)
        for (int j = 0; j < b->n; j++) {
            uint16_t s[2 * ET_FACTORS];
            memcpy(s, a->t[i].s, sizeof a->t[i].s);
            memcpy(s + ET_FACTORS, b->t[j].s, sizeof b->t[j].s);
            EtTerm x = {.k = a->t[i].k * b->t[j].k};
            if (!et_term(&x, s, 2 * ET_FACTORS) || !et_put(&r, &x)) return et_opaque(t, (const EtPoly*[]){a, b}, 2, 1);
        }
    return r;
}
// Is this sum a coordinate of (x, y, depth, 1) * M, with M in the constants? Whatever was done to the pixel and the depth
// first: only the rows matter.
static EtPoly et_seen(EyeTrace* t, EtPoly p) {
    if (p.n < 4 || et_has(&p)) return p;
    for (int i = 0; i < p.n; i++) {
        const uint16_t* s = p.t[i].s;
        if (s[ET_FACTORS - 2] || !s[ET_FACTORS - 1] || p.t[i].k != 1 || !t->sym[s[ET_FACTORS - 1]].cst) continue;
        EtSym last = t->sym[s[ET_FACTORS - 1]];
        if (last.dw < 12) continue;
        int rows[3] = {0}, px = 0, py = 0, rest = 0;
        for (int k = 0; k < p.n; k++) {
            if (k == i) continue;
            int row = -1;
            for (int j = 0; j < ET_FACTORS; j++) {
                const EtSym* q = &t->sym[p.t[k].s[j]];
                if (q->cst && q->key == last.key && q->dw < last.dw && last.dw - q->dw <= 12 && !((last.dw - q->dw) % 4)) row = 3 - (last.dw - q->dw) / 4;
            }
            if (row < 0) { rest = 1; break; }
            rows[row]++;
            if (row == 0) px |= et_in(&p.t[k], ET_PX);
            if (row == 1) py |= et_in(&p.t[k], ET_PY);
        }
        if (rest || !rows[0] || !rows[1] || !rows[2] || !px || !py) continue;
        uint16_t row = (uint16_t)(last.dw / 4 - 3);
        if (t->found && (t->mkey != last.key || t->mrow != row)) { et_bad(t, "two places"); return p; }
        t->found = 1;
        t->mkey = last.key;
        t->mrow = row;
        return et_one((uint16_t)(ET_X + last.dw % 4));
    }
    return p;
}

// ---- the registers
static uint16_t et_unknown(EyeTrace* t) { return et_new(t, (EtSym){0}); }
static EyeTrace* et_begin(void) {
    EyeTrace* t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->nsym = ET_FREE;
    for (int i = 0; i < 256; i++) t->r.v[i] = et_one(et_unknown(t));
    for (int i = 0; i < 128; i++) t->r.s[i] = et_one(et_unknown(t));
    return t;
}
static void et_end(EyeTrace* t) {
    if (!t) return;
    for (int i = 0; i < ET_DEEP; i++) free(t->keep[i]);
    for (int i = 0; i < ET_JUMPS; i++) free(t->jump[i].r);
    free(t->sink);
    free(t);
}
static void et_constant(EyeTrace* t, unsigned sdst, int key, unsigned dw) {  // key < 0: from an unknown buffer or place
    if (sdst >= 128) return;
    if (key >= 0)
        for (int i = ET_FREE; i < t->nsym; i++)
            if (t->sym[i].cst && t->sym[i].key == key && t->sym[i].dw == dw) { t->r.s[sdst] = et_one((uint16_t)i); return; }
    t->r.s[sdst] = et_one(et_new(t, (EtSym){.cst = key >= 0, .key = (uint16_t)key, .dw = (uint16_t)dw}));
}
static int et_same(const EtPoly* a, const EtPoly* b) { return a->n == b->n && !memcmp(a->t, b->t, sizeof(EtTerm) * (size_t)a->n); }
static void et_merge(EyeTrace* t, EtPoly* to, EtPoly* from) {  // one thing for some lanes and another for others
    if (et_same(to, from)) return;
    EtSym s = {.taint = 1, .mixed = (uint8_t)(et_has(to) || et_has(from))};
    for (int i = 0; i < to->n; i++) for (int j = 0; j < ET_FACTORS; j++) s.mixed |= t->sym[to->t[i].s[j]].mixed;
    for (int i = 0; i < from->n; i++) for (int j = 0; j < ET_FACTORS; j++) s.mixed |= t->sym[from->t[i].s[j]].mixed;
    *to = *from = et_one(et_new(t, s));
}
// The lanes part (some of them run what follows) and join again.
static void et_part(EyeTrace* t) {
    if (t->level == ET_DEEP) { et_bad(t, "lanes parted too often"); return; }
    if (!t->keep[t->level] && !(t->keep[t->level] = malloc(sizeof(EtRegs)))) { t->over = 1; return; }
    if (t->fewer) et_bad(t, "lanes chosen in another way");
    *t->keep[t->level++] = t->r;
}
static void et_join(EyeTrace* t, int more) {  // more: the other lanes run next
    if (!t->level) { et_bad(t, "lanes joined that never parted"); return; }
    if (t->fewer) et_bad(t, "lanes chosen in another way");
    EtRegs* k = t->keep[t->level - 1];
    if (more) {  // they start from what was there at the parting; what the first ones have is kept for the joining
        for (int i = 0; i < 256; i++) { EtPoly x = t->r.v[i]; t->r.v[i] = k->v[i]; k->v[i] = x; }
        return;
    }
    for (int i = 0; i < 256; i++) et_merge(t, &t->r.v[i], &k->v[i]);
    t->level--;
}
static void et_restore(EyeTrace* t, unsigned s) {  // exec = s[s..s+2)
    int level = s < 128 ? t->saved[s] - 1 : -1;
    if (level < 0 || level > t->level) { et_bad(t, "lanes from an unknown place"); return; }
    while (t->level > level) et_join(t, 0);
    if (t->fewer && t->fewer != s + 1) et_bad(t, "lanes chosen in another way");
    t->fewer = 0;
}
// A branch on to instruction `to`; always: nothing goes on behind it.
static void et_jump(EyeTrace* t, int to, int always) {
    if (t->dead) return;
    if (t->njump == ET_JUMPS) { et_bad(t, "too many branches"); return; }
    if (!t->jump[t->njump].r && !(t->jump[t->njump].r = malloc(sizeof(EtRegs)))) { t->over = 1; return; }
    *t->jump[t->njump].r = t->r;
    t->jump[t->njump].level = t->level;
    t->jump[t->njump++].to = to;
    t->dead = always;
}
static void et_land(EyeTrace* t, int at) {  // whatever branched to instruction at arrives
    for (int k = 0; k < t->njump; k++) {
        if (t->jump[k].to != at) continue;
        EtRegs* r = t->jump[k].r;
        if (t->dead) { t->r = *r; t->level = t->jump[k].level; }
        else if (t->level != t->jump[k].level) et_bad(t, "a branch between parted lanes");
        else {
            for (int i = 0; i < 256; i++) et_merge(t, &t->r.v[i], &r->v[i]);
            for (int i = 0; i < 128; i++) et_merge(t, &t->r.s[i], &r->s[i]);
        }
        t->dead = 0;
        t->jump[k].to = t->jump[t->njump - 1].to;
        t->jump[k].level = t->jump[t->njump - 1].level;
        t->jump[k].r = t->jump[t->njump - 1].r;
        t->jump[--t->njump].r = r;
        k--;
    }
}
static void et_forget(EyeTrace* t, EtPoly* p) {  // a loop writes it: another thing in each round
    EtSym s = {.taint = 1, .mixed = (uint8_t)et_has(p)};
    *p = et_one(et_new(t, s));
}

// ---- what came of it
enum { EYE_C_POINT, EYE_C_ROW, EYE_C_PLANE };
typedef struct { uint16_t key, dw; uint8_t kind; int8_t axis, sign, pad; } EtRule;
// The factors the place's terms have when constant s of this term is added to them, before or after the divide.
static int et_beside(const EtTerm* t, uint16_t s, uint16_t more, uint16_t place, EtTerm* out) {
    uint16_t f[ET_FACTORS + 3] = {0};
    int n = 0, w = 0, gone = 0;
    for (int i = 0; i < ET_FACTORS; i++) {
        if (t->s[i] == s && !gone) { gone = 1; continue; }
        if (t->s[i] == ET_W && !w) { w = 1; continue; }
        if (t->s[i]) f[n++] = t->s[i];
    }
    if (!w) f[n++] = ET_IW;
    if (more) f[n++] = more;
    f[n++] = place;
    return et_term(out, f, n);
}
static float et_coefficient(const EtPoly* p, const EtTerm* t) {
    for (int i = 0; i < p->n; i++) if (!memcmp(p->t[i].s, t->s, sizeof t->s)) return p->t[i].k;
    return 0;
}
static uint16_t et_symbol(const EyeTrace* t, unsigned key, unsigned dw) {
    for (int i = ET_FREE; i < t->nsym; i++) if (t->sym[i].cst && t->sym[i].key == key && t->sym[i].dw == dw) return (uint16_t)i;
    return 0;
}
// The terms that belong to constant s in term c under this rule: how many (0: one of them can't be there)
static int et_partners(const EyeTrace* t, const EtTerm* c, uint16_t s, const EtRule* r, EtTerm out[3]) {
    if (r->kind == EYE_C_POINT) {
        if (!et_beside(c, s, 0, (uint16_t)(ET_X + r->axis), &out[0])) return 0;
        out[0].k = c->k * r->sign;
        return 1;
    }
    for (int i = 0; i < 3; i++) {
        uint16_t m = et_symbol(t, r->key, r->kind == EYE_C_ROW ? r->dw - 12u + 4u * (unsigned)i : r->dw - 3u + (unsigned)i);
        if (!m || !et_beside(c, s, m, (uint16_t)(ET_X + i), &out[i])) return 0;
        out[i].k = c->k;
    }
    return 3;
}
// 0: no place is worked out here. 1: understood: the rules are all that must move with the camera. 2: not understood.
static int et_result(EyeTrace* t, EtRule* rules, int* nrules) {
    *nrules = 0;
    if (!t->found) return 0;
    if (t->over) et_bad(t, "too long");
    if (t->bad) return 2;
    for (int k = 0; k < t->nsink; k++) {
        const EtPoly* p = &t->sink[k].p;
        for (int i = 0; i < p->n; i++) {
            if (et_place(&p->t[i])) continue;
            for (int j = 0; j < ET_FACTORS; j++) {
                uint16_t s = p->t[i].s[j];
                if (s < ET_FREE || !t->sym[s].cst) continue;
                EtRule r = {.key = t->sym[s].key, .dw = t->sym[s].dw};
                int got = 0, near = 0;
                for (int a = 0; a < 3; a++) {
                    EtTerm x;
                    float q = et_beside(&p->t[i], s, 0, (uint16_t)(ET_X + a), &x) ? et_coefficient(p, &x) / p->t[i].k : 0;
                    if (q == 0) continue;
                    near++;
                    if (fabsf(fabsf(q) - 1) < 1e-6f) { got = 1; r.kind = EYE_C_POINT; r.axis = (int8_t)a; r.sign = q > 0 ? 1 : -1; }
                }
                if (near != 1) { got = 0; r.axis = r.sign = 0; }
                for (int kind = EYE_C_ROW; !got && kind <= EYE_C_PLANE; kind++) {
                    if (kind == EYE_C_ROW ? r.dw < 12 : r.dw % 4 != 3) continue;
                    EtRule q = {.key = r.key, .dw = r.dw, .kind = (uint8_t)kind};
                    EtTerm x[3];
                    if (et_partners(t, &p->t[i], s, &q, x) != 3) continue;
                    got = 1;
                    for (int a = 0; a < 3; a++) got &= fabsf(et_coefficient(p, &x[a]) - x[a].k) < 1e-6f * fabsf(x[a].k);
                    if (got) r = q;
                }
                if (!got) continue;
                int q = 0;
                while (q < *nrules && (rules[q].key != r.key || rules[q].dw != r.dw)) q++;
                if (q < *nrules) {
                    if (memcmp(&rules[q], &r, sizeof r)) { et_bad(t, "a constant used in two ways"); return 2; }
                    continue;
                }
                if (*nrules == ET_RULES) { et_bad(t, "too many constants"); return 2; }
                rules[(*nrules)++] = r;
            }
        }
    }
    for (int a = 0; a < *nrules; a++)
        if (t->sym[et_symbol(t, rules[a].key, rules[a].dw)].alone) { et_bad(t, "a constant also used alone"); return 2; }
    // with those moved, is everything the same, but for directions?
    for (int k = 0; k < t->nsink; k++) {
        EtPoly q = t->sink[k].p;
        const EtPoly* p = &t->sink[k].p;
        for (int i = 0; i < p->n; i++) {
            if (et_place(&p->t[i])) continue;
            int done = 0;
            for (int j = 0; j < ET_FACTORS && !done; j++)
                for (int a = 0; a < *nrules && !done; a++) {
                    uint16_t s = p->t[i].s[j];
                    if (s < ET_FREE || !t->sym[s].cst || t->sym[s].key != rules[a].key || t->sym[s].dw != rules[a].dw) continue;
                    EtTerm x[3], c = p->t[i];
                    int n = et_partners(t, &c, s, &rules[a], x);
                    if (!n) { et_bad(t, "too many factors"); return 2; }
                    c.k = -c.k;
                    done = et_put(&q, &c);
                    for (int b = 0; b < n && done; b++) { x[b].k = -x[b].k; done = et_put(&q, &x[b]); }
                    if (!done) { et_bad(t, "too many terms"); return 2; }
                }
        }
        int place = 0, others = 0;
        for (int i = 0; i < q.n; i++) {
            if (fabsf(q.t[i].k) < 1e-5f) continue;
            if (et_place(&q.t[i])) place = 1;
            else others = 1;
        }
        if (place && (others || t->sink[k].other)) { et_bad(t, others ? "something is left over" : "the place itself is used"); return 2; }
    }
    return 1;
}

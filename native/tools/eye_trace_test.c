// SPDX-License-Identifier: GPL-2.0-or-later
// What pixel shaders do with a place they work out from a pixel and its depth (src/eye_trace.h), on hand-assembled ones: which
// constants have to go with the camera when the place is measured from an eye, and when to keep off. No GPU or game needed.
#include "../src/gcn_translate.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t g_code[256], *g_pc;
#define I(x) (*g_pc++ = (uint32_t)(x))
static void SMRD(int op, int sd, int sbase, int off) { I(0xC0000000u | op << 22 | sd << 15 | (sbase / 2) << 9 | 1 << 8 | off); }
static void SOPP(int op, int simm) { I(0xBF800000u | op << 16 | (simm & 0xffff)); }
static void SOP1(int op, int sd, int s0) { I(0xBE800000u | sd << 16 | op << 8 | s0); }
static void SOP2(int op, int sd, int s0, int s1) { I(0x80000000u | (uint32_t)op << 23 | sd << 16 | s1 << 8 | s0); }
static void SOPC(int op, int s0, int s1) { I(0xBF000000u | op << 16 | s1 << 8 | s0); }
static void VOP1(int op, int vd, int s0) { I(0x7E000000u | vd << 17 | op << 9 | s0); }
static void VOP2(int op, int vd, int s0, int v1) { I((uint32_t)op << 25 | vd << 17 | v1 << 9 | s0); }
static void VOPC(int op, int s0, int v1) { I(0x7C000000u | op << 17 | v1 << 9 | s0); }
static void MIMG(int op, int dmask, int vd, int va, int srsrc, int ssamp) { I(0xF0000000u | op << 18 | dmask << 8); I(va | vd << 8 | (srsrc / 4) << 16 | (uint32_t)(ssamp / 4) << 21); }
static void EXP(int tgt, int done, int v0, int v1, int v2, int v3) { I(0xF8000000u | 1 << 12 | done << 11 | tgt << 4 | 15); I((uint32_t)v0 | v1 << 8 | v2 << 16 | (uint32_t)v3 << 24); }
enum { VG = 256, K0 = 128, F1 = 242, MOV = 1, F2I = 8, RCP = 42, RSQ = 46, ADD = 3, SUB = 4, MUL = 8, MAC = 31, VCC = 106, EXEC = 126, SAVEEXEC = 36, MOV64 = 4, ANDN2_64 = 21, CMP_LT = 1 };

// s[0:7] the depth buffer, s[8:11] constants. Rows 3..6 lead from (x, y, depth, 1) to v8..v10; rows 7..14 are in s[32:63].
static void place(void) {
    g_pc = g_code;
    VOP1(F2I, 12, VG + 2); VOP1(F2I, 13, VG + 3); VOP1(MOV, 14, K0);
    MIMG(1, 1, 6, 12, 0, 0);
    SMRD(12, 16, 8, 12);
    SMRD(12, 32, 8, 28);
    SMRD(12, 48, 8, 44);
    SOPP(12, 0);
    for (int i = 0; i < 4; i++) {
        VOP1(MOV, 8 + i, 28 + i);
        VOP2(MAC, 8 + i, 16 + i, 2); VOP2(MAC, 8 + i, 20 + i, 3); VOP2(MAC, 8 + i, 24 + i, 6);
    }
    VOP1(RCP, 12, VG + 11);
    for (int i = 8; i < 11; i++) VOP2(MUL, i, VG + 12, i);
}
static void squared(int vd, int v) { VOP2(MUL, vd, VG + v, v); }
static GcnShaderOut ends(int a, int b) {
    EXP(0, 1, a, b, a, b);
    SOPP(1, 0);
    GcnShaderIn in = {.stage = GCN_STAGE_PS, .code = g_code, .code_dwords = (size_t)(g_pc - g_code), .ps_input_ena = 0x302, .ps_input_addr = 0x302, .flatten = 1, .image_binding_base = 16, .sampler_binding_base = 48, .eyes = 1};
    GcnShaderOut o, flat;
    assert(!gcn_translate(&in, &o) && !o.unsupported);
    in.eyes = 0;
    assert(!gcn_translate(&in, &flat) && !flat.eye_place);  // one picture: not looked at
    gcn_translate_free(&flat);
    gcn_translate_free(&o);
    return o;
}
static int rule(const GcnShaderOut* o, int kind, int dw, int axis, int sign) {
    for (int i = 0; i < o->neye_rules; i++) {
        const GcnEyeRule* r = &o->eye_rules[i];
        if (r->buf == 8 && r->kind == kind && r->dw == dw && (kind != GCN_EYE_POINT || (r->axis == axis && r->sign == sign))) return 1;
    }
    return 0;
}
static void not_understood(GcnShaderOut o, const char* why) {
    if (o.eye_place != 2 || o.neye_rules || !o.eye_why || strcmp(o.eye_why, why)) printf("%d, %s; expected: %s\n", o.eye_place, o.eye_why ? o.eye_why : "-", why);
    assert(o.eye_place == 2 && !o.neye_rules && !strcmp(o.eye_why, why));
}
static void light(void) {  // how far it is from a light at row 7, squared: v7
    for (int i = 0; i < 3; i++) VOP2(SUB, 4 + i, 32 + i, 8 + i);
    squared(7, 4); VOP2(MAC, 7, VG + 5, 5); VOP2(MAC, 7, VG + 6, 6);
}

int main(void) {
    GcnShaderOut o;
    // a light, the other way round for one axis; a plane; and a matrix into a shadow map, which is sampled there
    place();
    VOP2(SUB, 4, 32, 8); VOP2(5 /*subrev*/, 5, 33, 9); VOP2(SUB, 6, 34, 10);
    squared(7, 4); VOP2(MAC, 7, VG + 5, 5); VOP2(MAC, 7, VG + 6, 6);
    VOP1(MOV, 5, 39);
    for (int k = 0; k < 3; k++) VOP2(MAC, 5, 36 + k, 8 + k);
    squared(5, 5);
    for (int j = 0; j < 2; j++) { VOP1(MOV, 20 + j, 52 + j); for (int k = 0; k < 3; k++) VOP2(MAC, 20 + j, 40 + 4 * k + j, 8 + k); }
    VOP1(F2I, 20, VG + 20); VOP1(F2I, 21, VG + 21); VOP1(MOV, 22, K0);
    MIMG(1, 1, 20, 20, 0, 0);
    // and the way to the camera, of length 1, on something that isn't followed
    squared(11, 8); VOP2(MAC, 11, VG + 9, 9); VOP2(MAC, 11, VG + 10, 10);
    VOP1(RSQ, 11, VG + 11);
    VOP2(MUL, 6, VG + 8, 11);
    VOP2(MAC, 7, VG + 6, 20);
    o = ends(7, 5);
    assert(o.eye_place == 1 && o.eye_buf == 8 && o.eye_row == 3 && o.neye_rules == 6);
    assert(rule(&o, GCN_EYE_POINT, 28, 0, -1) && rule(&o, GCN_EYE_POINT, 29, 1, -1) && rule(&o, GCN_EYE_POINT, 30, 2, -1));
    assert(rule(&o, GCN_EYE_PLANE, 35, 0, 0) && rule(&o, GCN_EYE_ROW, 48, 0, 0) && rule(&o, GCN_EYE_ROW, 49, 0, 0));
    // the camera's place in the world added to it
    place();
    VOP2(ADD, 4, 32, 8); squared(4, 4);
    o = ends(4, 4);
    assert(o.eye_place == 1 && o.neye_rules == 1 && rule(&o, GCN_EYE_POINT, 28, 0, 1));
    // no place at all: the depth alone, by the matrix's last column
    place();
    squared(4, 6);
    o = ends(4, 4);
    assert(o.eye_place == 1 && !o.neye_rules);  // worked out, and not used
    g_pc = g_code;
    VOP2(MUL, 4, VG + 2, 3);
    o = ends(4, 4);
    assert(!o.eye_place);

    // the place itself goes into the picture
    place();
    not_understood(ends(8, 9), "the place itself is used");
    // a constant that is a light's place here and a colour there
    place();
    light();
    VOP2(MUL, 7, 32, 7);
    not_understood(ends(7, 7), "a constant also used alone");
    // added to something that isn't a constant
    place();
    VOP2(ADD, 4, VG + 6, 8); squared(4, 4);
    not_understood(ends(4, 4), "something is left over");
    // twice, once added and once taken off
    place();
    VOP2(ADD, 4, 32, 8); squared(4, 4); VOP2(SUB, 5, 32, 8); squared(5, 5);
    not_understood(ends(4, 5), "a constant used in two ways");

    // some lanes only: what they work out for themselves is as good as anywhere
    place();
    VOP1(MOV, 15, F1);
    VOPC(CMP_LT, 35, 6);
    SOP1(SAVEEXEC, 70, VCC);
    light();
    VOP1(MOV, 15, VG + 7);
    SOP1(MOV64, EXEC, 70);
    o = ends(15, 15);
    assert(o.eye_place == 1 && o.neye_rules == 3);
    // the place for some, something else for the others
    place();
    VOP1(MOV, 15, F1);
    VOPC(CMP_LT, 35, 6);
    SOP1(SAVEEXEC, 70, VCC);
    VOP1(MOV, 15, VG + 8);
    SOP1(MOV64, EXEC, 70);
    squared(15, 15);
    not_understood(ends(15, 15), "used after lanes joined");
    // the others have their own turn, and a sum each: v15 is a light's for these and another's for those
    place();
    VOPC(CMP_LT, 35, 6);
    SOP1(SAVEEXEC, 70, VCC);
    VOP2(SUB, 15, 32, 8); squared(16, 15);
    SOP2(ANDN2_64, EXEC, 70, EXEC);
    VOP2(SUB, 15, 36, 8); squared(16, 15);
    SOP1(MOV64, EXEC, 70);
    o = ends(16, 16);
    assert(o.eye_place == 1 && o.neye_rules == 2 && rule(&o, GCN_EYE_POINT, 28, 0, -1) && rule(&o, GCN_EYE_POINT, 32, 0, -1));
    // a branch for all lanes at once
    for (int after = 0; after < 2; after++) {
        place();
        VOP1(MOV, 15, F1);
        SOPC(0, 35, 36);
        SOPP(4, 2 + after);  // over the next two instructions, or three
        VOP2(SUB, 15, 32, 8);
        squared(16, 15);
        if (after) VOP1(MOV, 15, F1);
        squared(15, 15);
        o = ends(16, 15);
        if (after) assert(o.eye_place == 1 && o.neye_rules == 1);
        else not_understood(o, "used after lanes joined");
    }
    puts("eye_trace_test: ok");
    return 0;
}

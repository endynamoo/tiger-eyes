// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the game's interface in a picture that isn't 16:9 (D1_VR_EYE), and its size and distance in stereo (D1_VR=2).
//
// The interface is laid out for a screen of 0x7E9B80's size: how large things are goes by its height (0xA7DDCD, 0x96EBE4 and
// 0x97018C divide it by 720), and where they are by its width as well. In a picture of 2688x2880 everything is 2880/1080 as
// large, on a screen only 2688/1920 as wide, and the sides are cut off. So the interface is told of a screen as wide as the
// picture and 16:9 (2688x1512), and that screen is the band in the middle of the picture: nothing is cut, one pixel stays one
// pixel, and since the game keeps its field of view across, the band shows just what a 16:9 picture would. On the flat screen
// only the band is shown (vk.c).
//
// Build 56578. Where the interface's own space meets the picture or the world:
//   size      0x8B6A70 and the copy 0x8B68E0 keeps at +0x44 (0x8B69C4): the band's. Not 0x7E9B80 itself: the renderer
//             limits its off-screen masks by it, and they may be as large as the picture.
//   root      0x8B7CFE: the matrix for everything 0x8B68E0 draws (its only caller is 0x7EDB1C, after the world is finished),
//             made for the whole picture: moved down by what lies above the band. In stereo also made smaller around the
//             middle, and moved per eye to stand at a distance.
//   markers   names, objectives, way points: c_cui_thud_indicator_panel alone puts points of the world on the screen
//             (0xA68CC0, 0xA68E7F, 0xA6AF95, and 0x8D40EB for it). Where they are in the picture has to come out again
//             after the root's matrix: its inverse.
//   pictures  c_cinematic_bitmap_widget (0x9D7633) goes from pixels to the picture itself, behind menus.
//   preview   0xACD177: the 3D view behind menus is built for the shape it is told, 16:9, but fills the whole picture.
//   nodes     the Director's (loader.c, on_node), by the band's height.
#include "ui.h"
#include "d1vr.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define EB 0x400000ull
static int g_band;                       // the hooks are in
static u32 g_wide, g_high, g_top, g_full;  // the band's width, height and first line, and the picture's height
static float g_size = 1, g_distance;     // in stereo. D1_VR_HUD: 0 for none; D1_VR_HUD_DISTANCE: metres, 0 for far away
static __thread int tl_stereo;           // this thread is drawing the interface of a stereo frame
static __thread float tl_shift;

int d1_ui_width(void) { return g_band ? (int)g_wide : d1_render_width(); }
int d1_ui_height(void) { return g_band ? (int)g_high : d1_render_height(); }
int d1_ui_band(u32 w, u32 h, u32* top, u32* high) {
    if (!g_band || w != g_wide || h != g_full) return 0;
    *top = g_top;
    *high = g_high;
    return 1;
}

// ---- what a point goes through: from the picture's middle, -1 to 1 across and up ----
typedef struct { float size, shift, tall; } Fit;  // tall: the band's part of the picture's height
static Fit fit(int stereo, float shift) {
    float size = stereo && g_size > 0 ? g_size : 1;
    return (Fit){size, stereo ? shift : 0, g_band ? (float)g_high / (float)g_full : 1};
}
// Everything on the interface's screen. m: row vectors, pixels to the picture
static void fit_root(float m[16], Fit f) {
    if (g_band)
        for (int i = 0; i < 4; i++) m[12 + i] += (float)g_top * m[4 + i];
    for (int i = 0; i < 4; i++) {
        m[4 * i] = m[4 * i] * f.size + m[4 * i + 3] * f.shift;
        m[4 * i + 1] *= f.size;
    }
}
// A point of the world: what the interface has to take it for, so that it ends where it is
static void fit_marker(float p[2], Fit f) {
    p[0] = (p[0] - f.shift) / f.size;
    p[1] = p[1] / (f.size * f.tall);
}

// ---- hooks: regs as detour.c has them: r15 1, r14 2, r13 3, r12 4, r9 7, r8 8, rdi 9, rsi 10, rbp 11, rbx 12, rdx 13 ----
static float shift_now(u64 packet) { return g_distance > 0 ? d1_vr_packet_apart(packet) / g_distance : 0; }
// 0x8B68E0, before its first instruction: rdi = packet
static void on_draw(u64* r, float* x) {
    (void)x;
    tl_stereo = d1_vr_packet_stereo(r[9]);
    if (!tl_stereo) return;
    tl_shift = shift_now(r[9]);
    const u64 none = 0;  // no list is the game's own way to draw none (0x8B6A03, cleared at 0x980EF1)
    if (g_size == 0 && d1_mouse_ui_mode() != D1_UI_MODE_PROMPT) memcpy((void*)(r[9] + 0x187E0), &none, 8);  // a window that waits for a button is shown
}
// 0x8B7CFE: rdx = the matrix for the shaders, r14 = the interface's own copy
static void on_root(u64* r, float* x) {
    (void)x;
    Fit f = fit(tl_stereo, tl_shift);
    fit_root((float*)r[13], f);
    fit_root((float*)r[2], f);
}
static void marker(float* p) { fit_marker(p, fit(d1_vr_showing(), shift_now(0))); }
static void on_marker(u64* r, float* x) { (void)r; marker(x); }                       // xmm0
static void on_marker_mem(u64* r, float* x) { (void)x; marker((float*)(r[11] - 0xD0)); }  // [rbp-0xD0]
// 0x9D7633: the picture is xmm0 + pixels * xmm1, with 2 / width, -2 / height in xmm1 and -1, 1 in xmm0
static void on_picture(u64* r, float* x) {
    (void)r;
    x[1] *= (float)g_high / (float)g_full;
    x[8 + 1] *= (float)g_high / (float)g_full;
}
// 0xACD177: r14 + 0x590 = the view just built; its projection at +0x40, and maybe again at +0x80
static void on_preview(u64* r, float* x) {
    (void)x;
    float* m = (float*)(r[2] + 0x590);
    int twice = !memcmp(m + 32, m + 16, 64);
    for (int k = 16; k <= (twice ? 32 : 16); k += 16)
        for (int i = 0; i < 4; i++) m[k + 4 * i + 1] *= (float)g_high / (float)g_full;
}

typedef struct { u32 va; u8 n, code[13]; void (*hook)(u64*, float*); } Site;  // no hook: only looked at, or written over
static const Site k_draw[] = {
    {0x8B69FC, 10, {0x4D, 0x8B, 0xAF, 0xE0, 0x87, 0x01, 0, 0x4D, 0x85, 0xED}, NULL},  // mov r13,[packet+0x187E0]; test r13,r13
    {0x8B7C44, 4, {0x48, 0x8D, 0x55, 0x90}, NULL},                                    // lea rdx,[rbp-0x70]
    {0x8B68E0, 6, {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57}, on_draw},
    {0x8B7CFE, 6, {0x4C, 0x89, 0xEF, 0x4C, 0x89, 0xFE}, on_root},                     // mov rdi,r13; mov rsi,r15
    {0xA68CC0, 8, {0xC5, 0xF8, 0x29, 0x85, 0xD0, 0xFE, 0xFF, 0xFF}, on_marker},       // vmovaps [rbp-0x130],xmm0, after 0x8D38C0
    {0xA68E7F, 8, {0xC5, 0xF8, 0x29, 0x85, 0xD0, 0xFE, 0xFF, 0xFF}, on_marker},
    {0xA6AF95, 8, {0xC5, 0xF8, 0x28, 0x8D, 0x00, 0xFF, 0xFF, 0xFF}, on_marker},       // vmovaps xmm1,[rbp-0x100]; xmm0 as above
    {0x8D40EB, 8, {0xC5, 0xF9, 0x6F, 0x95, 0x30, 0xFF, 0xFF, 0xFF}, on_marker_mem},   // vmovdqa xmm2,[rbp-0xD0]
};
enum { SIZE_FN = 0x8B6A70, SIZE_COPY = 0x8B69C4 };
static const Site k_band[] = {
    {SIZE_FN, 13, {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57, 0x41, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x18}, NULL},
    {SIZE_COPY, 10, {0xC4, 0xE1, 0xFA, 0x2A, 0xC1, 0xC5, 0xFA, 0x11, 0x40, 0x44}, NULL},  // vcvtsi2ss xmm0,rcx; vmovss [rax+0x44],xmm0
    {0x9D7633, 6, {0xC4, 0xE3, 0x71, 0x21, 0xCA, 0x30}, on_picture},                      // vinsertps xmm1,xmm1,xmm2,0x30
    {0xACD16B, 7, {0x49, 0x8D, 0xB6, 0x90, 0x05, 0, 0}, NULL},                            // lea rsi,[r14+0x590]: where the view goes
    {0xACD177, 5, {0xBF, 0x01, 0, 0, 0}, on_preview},                                     // mov edi,1
};
static int as_expected(const Site* s, unsigned n) {
    for (unsigned i = 0; i < n; i++)
        if (!d1_module_by_addr(EB + s[i].va) || memcmp((const void*)(EB + s[i].va), s[i].code, s[i].n)) {
            d1_log("[hud] unexpected code at eboot+0x%x", s[i].va);
            return 0;
        }
    return 1;
}
static int hook(const Site* s, unsigned n) {
    int ok = 1;
    for (unsigned i = 0; i < n; i++)
        if (s[i].hook) ok &= d1_detour(s[i].va, s[i].code, s[i].n, s[i].hook);
    return ok;
}
static void write_code(u32 va, const u8* code, u32 n) {
    memcpy((void*)(EB + va), code, n);
    d1_detour_track_code(EB + va, n);
}

// Before the game runs, once the size it renders at is known (loader.c)
void d1_hud_boot(void) {
    u32 w = (u32)d1_render_width(), h = (u32)d1_render_height(), high = (w * 9 + 8) / 16;
    int band = h > high + high / 50, vr = d1_vr_wanted();
    if (!band && !vr) return;
    g_size = d1_vr_env("D1_VR_HUD", band ? 0.7f : 1, 0, 1);
    if (g_size > 0 && g_size < 0.2f) g_size = 0.2f;
    g_distance = d1_vr_env("D1_VR_HUD_DISTANCE", 0, 0, 100);
    if (!band && g_size == 1 && g_distance == 0) return;
    const unsigned nd = sizeof k_draw / sizeof *k_draw, nb = sizeof k_band / sizeof *k_band;
    if (!as_expected(k_draw, nd) || (band && !as_expected(k_band, nb)) || !hook(k_draw, nd) || (band && !hook(k_band, nb))) {
        d1_log("[hud] the interface stays as it is%s", band ? ": its sides are cut off in a picture of this shape" : "");
        g_size = 1;
        g_distance = 0;
        return;
    }
    if (band) {
        float fw = (float)w, fh = (float)high;
        u8 size[13] = {0xC7, 0x07, 0, 0, 0, 0, 0xC7, 0x06, 0, 0, 0, 0, 0xC3};     // mov dword [rdi],w; mov dword [rsi],h; ret
        u8 copy[10] = {0xC7, 0x40, 0x44, 0, 0, 0, 0, 0x0F, 0x1F, 0x00};           // mov dword [rax+0x44],h; nop
        memcpy(size + 2, &fw, 4);
        memcpy(size + 8, &fh, 4);
        memcpy(copy + 3, &fh, 4);
        write_code(SIZE_FN, size, sizeof size);
        write_code(SIZE_COPY, copy, sizeof copy);
        g_wide = w; g_full = h; g_high = high; g_top = (h - high) / 2;
        g_band = 1;
        d1_log("[hud] the interface has %ux%u in the middle of the %ux%u picture", w, high, w, h);
    }
    if (g_size == 0) d1_log("[hud] no interface in stereo (D1_VR_HUD=0)");
    else if (vr) d1_log("[hud] in stereo at %.0f%% of its size, %s", g_size * 100, g_distance <= 0 ? "far away" : d1_vr_both_wanted() ? "far away: with D1_VR=3 it can't be nearer" : "at a distance of its own");
}

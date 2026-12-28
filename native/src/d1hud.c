// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the game's interface in a picture that isn't 16:9 (D1_VR_EYE), and before the player in stereo (D1_VR=2, 3).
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
//
// With D1_VR_HUD_LAYER=1 the instruments and messages hang before the player in stereo instead, on a layer of the headset's own (d1xr.c): sharp whatever the
// eyes' pictures are, at a distance the eyes can rest on, and staying put while the head turns (d1hudparts.h says which parts).
//   sorting   0x980DED, on the game's thread: the commands are finished and about to go into the frame's packet.
//   drawing   0x8B68E0 is called twice, by itself: first with only those parts, into a surface of our own, then with the rest, into
//             the picture. 0x8B7EE3, where it goes from command to command, is told of a kind that does nothing for what isn't wanted.
//   surface   asked for and given back as 0x8B8160 does for the interface's own groups. The pool's memory is used again in the same
//             frame, though, and this picture is needed until the frame is shown: so the surface gets an address of its own, and
//             0x819F20 describes it to the graphics chip anew. What it is cleared with is the interface's graphics context: 0x8B67B0
//             puts it at 0x273B8C8, and 0x8B7900 hands it on at +0x10. (At +8, from 0x8119F0, is the pass, which is something else.)
#include "d1hudparts.h"
#include "ui.h"
#include "d1vr.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#define EB 0x400000ull
static int g_band;                       // the hooks are in
static u32 g_wide, g_high, g_top, g_full;  // the band's width, height and first line, and the picture's height
static float g_size = 1, g_distance;     // in stereo. D1_VR_HUD: 0 for none; D1_VR_HUD_DISTANCE: metres, 0 for far away
static __thread int tl_stereo;           // this thread is drawing the interface of a stereo frame
static __thread float tl_shift;

enum { SLOTS = 4 };                      // pictures: one being drawn, and as many as the game is ahead of the screen
static struct {
    atomic_int on;                       // wanted, hooked, and nothing has gone wrong
    u32 w, h;
    u64 at, bytes;                       // where they are, and how much of that is for each
    float width, dist;                   // of the panel, metres
    _Atomic u32 tag[SLOTS];              // the frame each belongs to
    int turn, fails, cross;              // fails: frames in a row; cross: D1_VR_CROSSHAIR
} L;
enum { MOST_FAILS = 5 };                 // a pool that is full for a moment is no reason to give up
static struct {  // the lists of commands, as they were sorted: the game has two, and goes on to the next while one is drawn
    HudParts parts;
    atomic_uint gen;                     // odd: being written
} g_sorted[4];
static __thread struct { HudParts parts; u8 what; int going, only, layer; } tl_pass;  // the drawing under way

static struct {
    PS4_SYSV_ABI void (*draw)(u64 packet, u32 surface);
    PS4_SYSV_ABI u32 (*ask)(const void* want, const u32* colour, const u64* texture);
    PS4_SYSV_ABI u64 (*describe)(u64 surface, const u32* colour);  // (0x819F20: the target's size comes back)
    PS4_SYSV_ABI u64 (*give_back)(u32 surface);
    PS4_SYSV_ABI void (*bind)(u32 depth, u32 colour0, u32 colour1, u32 colour2, u32 colour3);
    PS4_SYSV_ABI void (*viewport)(u64 gfx, u32 x, u32 y, u32 w, u32 h, float near, float far);
    PS4_SYSV_ABI void (*clear)(u32 colour, u32 depth, u32 stencil, u32 unused);
} game;
enum { SURFACES = 0x26F2398, SURFACE = 0xE0, SURFACES_GFX = 0x5420, OWN_GFX = 0x273B8C8, GFX_SIZE = 0x2800 };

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

// ---- the parts of the interface that hang before the player ----
// 0x980DED: r15 = the list just made, r14 = the interface, rax = the packet it goes into
static void on_list(u64* r, float* x) {
    (void)x;
    static HudParts last;  // (the game's thread only)
    static int turn;
    u64 list = r[1];
    if (!list) return;
    int k = 0;
    while (k < 4 && g_sorted[k].parts.list != list) k++;
    if (k == 4) k = turn++ & 3;
    static int stop;
    if (stop) return;
    HudParts now;
    if (!hud_again(&now, list, &last, d1_mem_valid) &&
        !hud_sort(&now, list, r[2], EB, (float)d1_ui_width(), (float)d1_ui_height(), d1_cui_number, d1_mem_valid)) {
        stop = 1;  // (no parts in this one, and the later ones aren't found: nothing is left out any more)
        d1_hud_no_layer("its widgets aren't what they are taken for");
    }
    last = now;
    atomic_fetch_add(&g_sorted[k].gen, 1);
    g_sorted[k].parts = now;
    atomic_fetch_add(&g_sorted[k].gen, 1);
    static u32 most;
    if (now.n > most) {
        char s[HUD_PARTS * 24], *p = s;
        *s = 0;
        for (u32 i = 0; i < now.n; i++)
            p += snprintf(p, (size_t)(s + sizeof s - p), " %s %u", now.p[i].what == HUD_PANEL ? "panel" : now.p[i].what == HUD_CROSS ? "crosshair" : "notes", now.p[i].to - now.p[i].from);
        d1_log("[hud] parts of the interface, with their size:%s", s);
        most = now.n;
    }
}
static int sorted_parts(u64 list, HudParts* out) {
    for (int k = 0; list && k < 4; k++) {
        unsigned gen = atomic_load(&g_sorted[k].gen);
        if (gen & 1 || g_sorted[k].parts.list != list) continue;
        *out = g_sorted[k].parts;
        return out->list == list && atomic_load(&g_sorted[k].gen) == gen;
    }
    return 0;
}
// 0x8B7EE3: rbx = the next command, esi = its kind
static void on_command(u64* r, float* x) {
    (void)x;
    if (!tl_pass.going) return;
    u64 at = r[12] - tl_pass.parts.base;
    if (at < 1u << 24 && hud_skips(&tl_pass.parts, tl_pass.what, tl_pass.only, (u32)at, hud_u32(r[12]) >> 8)) r[10] = HUD_NOTHING;
}
// The graphics context the interface is drawn with. The game doesn't draw without one either (0x8B69E3). The surfaces' table clears with
// its own, which has to be the same: the interface's groups count on that too (0x8B82F6). 0: it isn't as it should be
static u64 graphics_now(void) {
    u64 own = hud_u64(EB + OWN_GFX), table = hud_u64(EB + SURFACES + SURFACES_GFX);
    u64 chip = own && !(own & 7) && own == table && d1_mem_valid(own, GFX_SIZE) ? hud_u64(own + 0x50) : 0;
    if (chip && !(chip & 7) && d1_mem_valid(chip, 0x400)) {
        u64 from = hud_u64(chip), to = hud_u64(chip + 8), at = hud_u64(chip + 0x10);  // it writes its commands there (0xF80365)
        if (from && at >= from && at <= to && !(at & 3)) return own;
    }
    d1_log("[hud] the interface's graphics context is 0x%llx, the surfaces' 0x%llx, its commands go to 0x%llx: not as expected", (unsigned long long)own, (unsigned long long)table, (unsigned long long)chip);
    return 0;
}
static u32 layer_surface(int k) {
    const u64 gfx = graphics_now();
    if (!gfx) return 0;
    struct { _Alignas(16) u64 name; u32 none, kind; u16 use, w, h, more; } want = {EB + 0x16686C0, 0, 2, 0x201, (u16)L.w, (u16)L.h, 0};  // ("cui", as 0x8B8160 asks)
    const u32 colour = 0xFAC00A;
    const u64 texture = 0xFAC00A;
    u32 s = game.ask(&want, &colour, &texture);
    if (!s) return 0;
    if (s >= SURFACES_GFX / SURFACE) { d1_log("[hud] surface %u: the table has no such one", s); return 0; }
    u64 entry = EB + SURFACES + s * (u64)SURFACE, at = L.at + (u64)k * L.bytes;
    u16 size[2];
    memcpy(size, (const void*)(entry + 0x1C), 4);
    memcpy((void*)(entry + 0x58), &at, 8);
    u32 needs = (u32)game.describe(entry + 0x18, &colour);
    if (needs > L.bytes || size[0] != L.w || size[1] != L.h || hud_u32(entry + 0xA0) != (u32)(at >> 8)) {
        d1_log("[hud] a surface of %ux%u for %ux%u, %u bytes: not what was asked for", size[0], size[1], L.w, L.h, needs);
        game.give_back(s);
        return 0;
    }
    game.bind(0, s, 0, 0, 0);
    game.viewport(gfx, 0, 0, L.w, L.h, 0, 1);
    memset((void*)(gfx + 0x40), 0, 16);  // the colour to clear with
    game.clear(1, 0, 0, 0);
    return s;
}
// The panel's picture. 0: there is none, and the parts have to stay in the eyes' pictures
static int draw_layer(u64 packet, u8 what, u32 tag) {
    int k = L.turn;
    atomic_store(&L.tag[k], 0);
    u32 s = layer_surface(k);
    if (!s) return 0;
    tl_pass.what = what;
    tl_pass.going = tl_pass.only = tl_pass.layer = 1;
    game.draw(packet, s);
    tl_pass.going = tl_pass.only = tl_pass.layer = 0;
    game.give_back(s);
    L.fails = 0;
    atomic_store(&L.tag[k], tag);
    L.turn = (k + 1) % SLOTS;
    return 1;
}
void d1_hud_no_layer(const char* why) {
    if (atomic_exchange(&L.on, 0)) d1_log("[hud] no layer for the interface (%s): all of it is in the eyes' pictures", why);
}
int d1_hud_picture(u32 tag, HudPicture* out) {
    if (!tag || !atomic_load_explicit(&L.on, memory_order_relaxed)) return 0;
    for (int k = 0; k < SLOTS; k++)
        if (atomic_load(&L.tag[k]) == tag) {
            *out = (HudPicture){L.at + (u64)k * L.bytes, L.w, L.h, L.width, L.dist};
            return 1;
        }
    return 0;
}

// 0x8B68E0, before its first instruction: rdi = packet
static void on_draw(u64* r, float* x) {
    (void)x;
    if (tl_pass.layer) return;  // called from here
    tl_pass.going = 0;
    u64 packet = r[9];
    tl_stereo = d1_vr_packet_stereo(packet);
    if (!tl_stereo) return;
    tl_shift = shift_now(packet);
    const u64 none = 0;  // no list is the game's own way to draw none (0x8B6A03, cleared at 0x980EF1)
    if (g_size == 0 && d1_mouse_ui_mode() != D1_UI_MODE_PROMPT) memcpy((void*)(packet + 0x187E0), &none, 8);  // a window that waits for a button is shown
    if (!sorted_parts(hud_u64(packet + 0x187E0), &tl_pass.parts) || !hud_u64(EB + OWN_GFX)) return;  // (without a context the game draws nothing: 0x8B69E3)
    // With the gun in the hand the crosshair says nothing, and what the game writes around it goes with the messages
    int gun = !L.cross && d1_vr_gun_held();
    u8 up = atomic_load_explicit(&L.on, memory_order_relaxed) ? (u8)(HUD_PANEL | (gun ? HUD_NOTES : 0)) : 0;
    u32 tag = d1_vr_packet_tag(packet);
    if (up && (d1_vr_both() || d1_vr_eye(tag)) && !draw_layer(packet, up, tag)) {  // (one picture for the pair, with the eye that completes it)
        if (++L.fails >= MOST_FAILS) d1_hud_no_layer("the game gives no surface for it");
        up = 0;
    }
    tl_pass.what = (u8)(up | (gun ? HUD_CROSS : 0));
    tl_pass.going = tl_pass.what != 0;
}
// 0x8B7CFE: rdx = the matrix for the shaders, r14 = the interface's own copy
static void on_root(u64* r, float* x) {
    (void)x;
    if (tl_pass.layer) {  // the game takes the surface for the screen: all of the interface's screen goes onto it
        float k = (float)L.w / (float)d1_ui_width();
        for (int i = 0; i < 8; i++) ((float*)r[13])[i] *= k, ((float*)r[2])[i] *= k;  // (depth isn't counted in pixels)
        return;
    }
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
static const Site k_layer[] = {
    {0x980DED, 7, {0x4C, 0x89, 0xB8, 0xE0, 0x87, 0x01, 0}, on_list},                  // mov [rax+0x187E0],r15
    {0x8B7EE0, 3, {0x0F, 0xBE, 0x33}, NULL},                                          // movsx esi,[rbx]
    {0x8B7EE3, 6, {0x4C, 0x89, 0xF7, 0x48, 0x89, 0xDA}, on_command},                  // mov rdi,r14; mov rdx,rbx
    {0x8B7EE9, 3, {0x83, 0xFE, 0x0D}, NULL},                                          // cmp esi,13
    {0x1076887, 6, {0x48, 0x83, 0xC4, 0x60, 0x5D, 0xC3}, NULL},                       // add rsp,0x60; pop rbp; ret: kind 10, after al = 0
    {0x818510, 8, {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57, 0x41, 0x56}, NULL},
    {0x819F20, 12, {0x55, 0x48, 0x89, 0xE5, 0x53, 0x50, 0x48, 0x89, 0xF1, 0x48, 0x89, 0xFB}, NULL},
    {0x8183E0, 13, {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x53, 0x41, 0x89}, NULL},
    {0x818A30, 9, {0x45, 0x89, 0xC1, 0x89, 0xC8, 0x89, 0xD1, 0x89, 0xF2}, NULL},
    {0x7DE370, 11, {0x55, 0x48, 0x89, 0xE5, 0x41, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x20}, NULL},
    {0x81C520, 11, {0x55, 0x48, 0x89, 0xE5, 0x41, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x10}, NULL},
    {0x8B67E4, 7, {0x48, 0x8D, 0x05, 0xFD, 0xC3, 0xE2, 0x01}, NULL},                  // lea rax,[0x26E2BE8]: whose context the interface gets,
    {0x8B6655, 3, {0x48, 0x89, 0x3E}, NULL},                                          // mov [rsi],rdi: and where it keeps it
    {0x8B7D64, 7, {0x48, 0x8B, 0x43, 0x10, 0x48, 0x8B, 0x38}, NULL},                  // mov rax,[rbx+0x10]; mov rdi,[rax]: for the viewport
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

// Where the layer's pictures are said to be. The graphics chip's addresses have 40 bits; nothing is ever read from these.
static u64 layer_memory(u64 bytes) {
    for (u64 a = 0xF000000000ull; a >= 0x2000000000ull; a -= 0x1000000000ull) {
        void* p = mmap((void*)a, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (p == (void*)a) return a;
        if (p != MAP_FAILED) munmap(p, bytes);
    }
    return 0;
}
static void layer_boot(float size) {  // size: of D1_VR_HUD's default
    // Off until it has been seen to work: then nothing of it is in the game, and the interface is drawn as it was
    const char *on = getenv("D1_VR_HUD_LAYER"), *cross = getenv("D1_VR_CROSSHAIR");
    const unsigned n = sizeof k_layer / sizeof *k_layer;
    if (!on || strcmp(on, "1") || g_size == 0) return;
    L.cross = cross && !strcmp(cross, "1");
    if (!as_expected(k_layer, n) || !hook(k_layer, n)) { d1_log("[hud] all of the interface stays in the eyes' pictures"); return; }
    const float wide = fminf(60 * size, 110) * 0.017453292f;  // as an angle: at 60 degrees the ends are looked at without turning the head
    L.w = ((u32)(wide * 57.29578f * 26.7f) + 32) & ~63u;      // as many pixels as a headset shows there (a Quest 3: 25 in a degree)
    if (L.w < 960) L.w = 960;
    if (L.w > (u32)d1_ui_width()) L.w = (u32)d1_ui_width() & ~63u;
    L.h = L.w * 9 / 16;
    L.bytes = ((u64)L.w * ((L.h + 127) & ~63u) * 4 + 0x1FFFFF) & ~0xFFFFFull;
    L.dist = g_distance > 0 ? fmaxf(g_distance, 0.5f) : 1.4f;
    L.width = 2 * L.dist * tanf(wide / 2);
    L.at = layer_memory(L.bytes * SLOTS);
    if (!L.at) { d1_log("[hud] no addresses for the interface's own pictures: it stays in the eyes' pictures"); return; }
    game.draw = (void*)(EB + 0x8B68E0);
    game.ask = (void*)(EB + 0x818510);
    game.describe = (void*)(EB + 0x819F20);
    game.give_back = (void*)(EB + 0x8183E0);
    game.bind = (void*)(EB + 0x818A30);
    game.viewport = (void*)(EB + 0x7DE370);
    game.clear = (void*)(EB + 0x81C520);
    d1_draw_see_through(L.at, L.at + L.bytes * SLOTS);
    g_distance = 0;  // what is left in the eyes' pictures belongs to the world: it is as far as that
    atomic_store(&L.on, 1);
    d1_log("[hud] in stereo the interface hangs before the player: %.0f degrees wide, %.1f m away, %ux%u", wide * 57.29578f, L.dist, L.w, L.h);
}

// Before the game runs, once the size it renders at is known (loader.c)
void d1_hud_boot(void) {
    u32 w = (u32)d1_render_width(), h = (u32)d1_render_height(), high = (w * 9 + 8) / 16;
    int band = h > high + high / 50, vr = d1_vr_wanted();
    if (!band && !vr) return;
    g_size = d1_vr_env("D1_VR_HUD", band ? 0.7f : 1, 0, 1);
    if (g_size > 0 && g_size < 0.2f) g_size = 0.2f;
    g_distance = d1_vr_env("D1_VR_HUD_DISTANCE", 0, 0, 100);
    const float usual = band ? 0.7f : 1;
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
    if (vr) layer_boot(g_size / usual);
    if (g_size == 0) d1_log("[hud] no interface in stereo (D1_VR_HUD=0)");
    else if (vr && !L.on) d1_log("[hud] in stereo at %.0f%% of its size, %s", g_size * 100, g_distance <= 0 ? "far away" : d1_vr_both_wanted() ? "far away: with D1_VR=3 it can't be nearer" : "at a distance of its own");
}

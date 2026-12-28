// SPDX-License-Identifier: GPL-2.0-or-later
// The game's interface in a picture in the shape of an eye (src/d1hud.c): what is laid out for a 16:9 screen has to come to
// stand uncut in the picture's middle, and names and markers on what they belong to. With D1_EBOOT by the game's own code.
#include "../src/d1hud.c"
#include <immintrin.h>
#include <stdarg.h>
#include "game_code.h"

static char g_said[1024];
void d1_log(const char* fmt, ...) {
    size_t n = strlen(g_said);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_said + n, sizeof g_said - n, fmt, ap);
    va_end(ap);
}
enum { W = 2688, H = 2880, HB = 1512, STEREO = 1 };
static int g_render_w = W, g_render_h = H, g_have_code, g_vr = 1, g_stereo, g_eye, g_prompt;
int d1_render_width(void) { return g_render_w; }
int d1_render_height(void) { return g_render_h; }
int d1_mem_valid(u64 a, u64 n) { return a >= 0x10000 && a + n < 1ull << 47; }
Module* d1_module_by_addr(u64 a) { static Module m; (void)a; return g_have_code ? &m : NULL; }
D1MouseUiMode d1_mouse_ui_mode(void) { return g_prompt ? D1_UI_MODE_PROMPT : D1_UI_MODE_NONE; }
int d1_vr_wanted(void) { return g_vr; }
int d1_vr_both_wanted(void) { return 0; }
static int g_both, g_gun;
static u32 g_tag;
static u64 g_from, g_to;
int d1_vr_both(void) { return g_both; }
int d1_vr_gun_held(void) { return g_gun; }
u32 d1_vr_packet_tag(u64 packet) { return packet ? g_tag : 0; }
float d1_cui_number(u64 widget, int i) { (void)widget, (void)i; return 0; }
void d1_draw_see_through(u64 from, u64 to) { g_from = from; g_to = to; }
int d1_vr_showing(void) { return g_stereo; }
int d1_vr_packet_stereo(u64 packet) { return packet && g_stereo; }
float d1_vr_packet_apart(u64 packet) { (void)packet; return !g_stereo ? 0 : g_eye ? -0.0232f : 0.0232f; }
float d1_vr_env(const char* name, float def, float lo, float hi) {
    const char* e = getenv(name);
    (void)lo, (void)hi;
    return e && *e ? strtof(e, NULL) : def;
}
static int near2(const float p[2], float x, float y) { return fabsf(p[0] - x) < 2e-4f && fabsf(p[1] - y) < 2e-4f; }

// ---- the sums alone ----
static void flat_root(float m[16], float w, float h) {  // pixels to a picture of w x h, as the game makes it for what lies flat
    memset(m, 0, 64);
    m[0] = 2 / w; m[5] = -2 / h; m[10] = 1; m[12] = -1; m[13] = 1; m[15] = 1;
}
static void test_sums(void) {
    g_band = 1; g_wide = W; g_high = HB; g_full = H; g_top = (H - HB) / 2;
    for (int n = 0; n < 200; n++) {
        g_size = 0.3f + 0.7f * (float)(n % 8) / 7;
        Fit f = fit(n & 1, n & 2 ? 0.0116f : -0.0116f);
        float m[16], at[2] = {-1 + 2 * (float)(n % 13) / 12, -1 + 2 * (float)(n % 17) / 16}, p[2] = {at[0], at[1]};
        flat_root(m, W, H);
        fit_root(m, f);
        fit_marker(p, f);
        float px = (p[0] + 1) / 2 * W, py = (1 - p[1]) / 2 * HB, w = px * m[3] + py * m[7] + m[15];  // as the interface places it
        float out[2] = {(px * m[0] + py * m[4] + m[12]) / w, (px * m[1] + py * m[5] + m[13]) / w};
        assert(near2(out, at[0], at[1]));  // a marker ends where the thing in the world is
    }
    g_band = 0; g_size = 1;
    u32 top, high;
    assert(!d1_ui_band(W, H, &top, &high) && d1_ui_width() == W && d1_ui_height() == H);
}

// ---- by the game's code ----
static u8 g_packet[0x20000];
static void size_of_screen(float* w, float* h) {
    typedef PS4_SYSV_ABI void (*Size)(float*, float*);
    ((Size)(uintptr_t)(EB + 0x8B6A70))(w, h);
}
// The frame of the interface's root, 0x980C2B to 0x980D5E: left, top, right, bottom on its screen. It fits the screen to a
// shape of two numbers the game keeps; which of them is the width hasn't been seen, so both ways.
static u8 g_video[0x200];
static void root_frame(int turned, float out[4]) {
    memcpy(g_video + 0x1A8, turned ? (s32[2]){1080, 1920} : (s32[2]){1920, 1080}, 8);
    static _Alignas(32) u8 stack[0x5000];
    float w, h;
    size_of_screen(&w, &h);
    float* copy = (float*)(((EB + 0x273B8CF) & ~7ull) + 0x40);  // 0x8B68E0 keeps it here, by the same two instructions
    copy[0] = w; copy[1] = h;
    u8* rbp = stack + 0x4000;
    Piece p = {.rbp = (u64)rbp, .rsp = (u64)stack + 0x800, .entry = EB + 0x980C2B};
    assert(run_piece(&p) == 1);
    memcpy(out, rbp - 0x3298, 16);
}
// Where a pixel of the interface comes to stand in the picture (-1 to 1): the root's matrix, 0x8B7AB2 to 0x8B7D04
static void stands(float px, float py, float pz, float out[2]) {
    static _Alignas(32) float own[16];
    u8* rbp = g_stack + 0x3000;
    memcpy(rbp - 0xC0, (float[4]){1.0f, 1.0f, 0, 0}, 16);  // its camera's planes
    memcpy(rbp - 0xB0, (float[4]){100.0f, 0, 0, 0}, 16);
    memset(rbp - 0x9C, 0, 4);  // the surface: the picture
    Piece p = {.rbp = (u64)rbp, .rsp = (u64)g_stack + 0x1000, .entry = EB + 0x8B7AB2, .r14 = (u64)own};
    assert(run_piece(&p) == 1);
    const float* m = (const float*)(rbp - 0x70);
    assert(!memcmp(m, own, 64));
    float w = px * m[3] + py * m[7] + pz * m[11] + m[15];
    out[0] = (px * m[0] + py * m[4] + pz * m[8] + m[12]) / w;
    out[1] = (px * m[1] + py * m[5] + pz * m[9] + m[13]) / w;
}
static void draw_begins(void) {
    u64 regs[32] = {[9] = (u64)g_packet};
    on_draw(regs, NULL);
}
// A picture behind a menu, 0x9D7607 to 0x9D7663
static void picture_stands(float px, float py, float out[2]) {
    static _Alignas(16) u8 widget[0x200];
    float w, h;
    size_of_screen(&w, &h);
    u8* rbp = g_stack + 0x3000;
    memcpy(rbp - 0xE0, (float[4]){2 / w}, 16);
    memcpy(rbp - 0xF0, (float[4]){-2 / h}, 16);
    memcpy(rbp - 0xA0, (float[4]){px, py}, 16);
    Piece p = {.r12 = (u64)widget, .rbp = (u64)rbp, .rsp = (u64)g_stack + 0x1000, .entry = EB + 0x9D7607};
    assert(run_piece(&p) == 1);
    memcpy(out, rbp - 0x60, 8);
}
// ---- the layer, by the game's code ----
// A list of commands as 0x980AF0 leaves one: kind 1 is a container that keeps the matrix from before it, 0x11 something to see
static _Alignas(16) u8 g_cmds[0x400];
static u32 g_end;
static u32 cmd(int kind, u32 from, int inside) {  // after the command `from`, or first inside it
    u32 at = g_end;
    g_end += 0x20;
    memcpy(g_cmds + at, (u32[2]){(u32)kind | 0x20u << 8, 0}, 8);
    memcpy(g_cmds + at + 8, (u64[2]){1, 1}, 16);
    if (at) { s64 by = (s64)at - (s64)(from + (inside ? 0x10 : 8)); memcpy(g_cmds + from + (inside ? 0x10 : 8), &by, 8); }
    return at;
}
static void ends(u32 at) { u32 w = (g_end - at) << 8 | g_cmds[at]; memcpy(g_cmds + at, &w, 4); }
static char g_seen[64];
static void on_leaf(u64* r, float* x) { (void)x; u32 at = (u32)(r[13] - (u64)g_cmds); size_t n = strlen(g_seen); g_seen[n] = (char)g_cmds[at + 0x18]; g_seen[n + 1] = 0; }
static u32 leaf(char name, u32 from, int inside) { u32 at = cmd(0x11, from, inside); g_cmds[at + 0x18] = (u8)name; return at; }
static HudParts g_walk;
static void test_walker(void) {
    // root { a  A{ b }  panel{ c  B{ d } e }  cross{ f }  C{ panel{ g } h }  i }
    u32 root = cmd(HUD_NOTHING, 0, 0), a = leaf('a', root, 1), A = cmd(1, a, 0);
    leaf('b', A, 1); ends(A);
    u32 p1 = cmd(1, A, 0), c = leaf('c', p1, 1), B = cmd(1, c, 0);
    leaf('d', B, 1); ends(B); leaf('e', B, 0); ends(p1);
    u32 cross = cmd(1, p1, 0);
    leaf('f', cross, 1); ends(cross);
    u32 C = cmd(1, cross, 0), p2 = cmd(1, C, 1);
    leaf('g', p2, 1); ends(p2); leaf('h', p2, 0); ends(C); leaf('i', C, 0); ends(root);
    HudParts h = {.base = (u64)g_cmds, .n = 3, .p = {{p1, cross, HUD_PANEL}, {cross, C, HUD_CROSS}, {p2, p2 + (hud_u32((u64)g_cmds + p2) >> 8), HUD_PANEL}}};
    g_walk = h;
    static const struct { int going, only; u8 what; const char* seen; } way[] = {
        {0, 0, 0, "abcdefghi"}, {1, 1, HUD_PANEL, "cdeg"}, {1, 0, HUD_PANEL, "abfhi"}, {1, 0, HUD_PANEL | HUD_CROSS, "abhi"}, {1, 0, HUD_CROSS, "abcdeghi"}};
    static _Alignas(32) u8 ctx[0x7000];
    for (unsigned i = 0; i < sizeof way / sizeof *way; i++) {
        memset(ctx, 0, sizeof ctx);
        ctx[0x64C0] = 1;
        g_seen[0] = 0;
        tl_pass.parts = h; tl_pass.going = way[i].going; tl_pass.only = way[i].only; tl_pass.what = way[i].what;
        ((PS4_SYSV_ABI void (*)(u8*, u8*))(uintptr_t)(EB + 0x8B7DB0))(ctx, g_cmds);
        assert(!strcmp(g_seen, way[i].seen));
        assert(!hud_u64((u64)ctx + 0x5300) && !hud_u64((u64)ctx + 0x1240));  // every container that was gone into was left
    }
    // what stands in for a command that isn't wanted does nothing at all, whatever is in the command: no matrix kept, no group begun
    static _Alignas(32) u8 before[sizeof ctx];
    memset(g_cmds + p1 + 0x18, 0x40, 8);
    u64 regs[32] = {[10] = 0xB, [12] = (u64)g_cmds + p1};
    tl_pass.going = 1; tl_pass.only = 0; tl_pass.what = HUD_PANEL;
    on_command(regs, NULL);
    memcpy(before, ctx, sizeof ctx);
    typedef PS4_SYSV_ABI u8 (*Into)(u8*, s32, u8*);
    assert(regs[10] == 0xA && !((Into)(uintptr_t)(EB + 0x1076140))(ctx, (s32)regs[10], g_cmds + p1) && !memcmp(before, ctx, sizeof ctx));
    memset(&tl_pass, 0, sizeof tl_pass);
    printf("the game's walker shows %s on the panel, and %s in the picture with the gun in the hand\n", way[1].seen, way[3].seen);
}
// The pool the game takes its surfaces from (0x26F2398): one entry free, and its memory
static u32 g_pm4[0x1000];
// Commands for the graphics chip, as the game's own binding of surface s writes them: what one of its registers is set to
static u32 bound_as(u64 gfx, u32 s, u32 reg) {
    u64 chip = hud_u64(gfx + 0x50), from = (u64)g_pm4;
    memset(g_pm4, 0, sizeof g_pm4);
    memcpy((void*)(chip + 0x10), &from, 8);
    ((PS4_SYSV_ABI void (*)(u64, u32, u32, u32, u32, u32))(uintptr_t)(EB + 0x81C5A0))(EB + SURFACES, 0, s, 0, 0, 0);  // (0x818A30 only turns its arguments round)
    u32 n = (u32)((hud_u64(chip + 0x10) - from) / 4), found = 0, v = 0;
    assert(n > 8 && n < 0x1000);
    for (u32 i = 0; i < n;) {
        u32 h = g_pm4[i], count = (h >> 16 & 0x3FFF) + 2;
        assert(h >> 30 == 3);
        if ((h >> 8 & 0xFF) == 0x69 && reg >= g_pm4[i + 1] && reg < g_pm4[i + 1] + count - 2) { v = g_pm4[i + 2 + reg - g_pm4[i + 1]]; found++; }
        i += count;
    }
    assert(found);
    return v;
}
static struct { u32 s; int bound, cleared, drawn, given; u32 w, h; float near, far; u64 packet; } g_did;
static PS4_SYSV_ABI void f_bind(u32 z, u32 s, u32 a, u32 b, u32 c) { assert(!z && !a && !b && !c); g_did.s = s; g_did.bound++; }
static u64 g_ctx_is;
static PS4_SYSV_ABI void f_viewport(u64 gfx, u32 x, u32 y, u32 w, u32 h, float n, float f) { assert(gfx == g_ctx_is && !x && !y); g_did.w = w; g_did.h = h; g_did.near = n; g_did.far = f; }
static PS4_SYSV_ABI void f_clear(u32 c, u32 z, u32 s, u32 u) { assert(c == 1 && !z && !s && !u && g_did.bound); g_did.cleared++; }
static char g_order[64];
static PS4_SYSV_ABI void f_draw(u64 packet, u32 s) {
    assert(s == g_did.s && g_did.cleared && tl_pass.layer && tl_pass.only && tl_pass.going);
    u64 regs[32] = {[9] = packet, [10] = s};
    on_draw(regs, NULL);  // the function's own hook, inside its own call
    assert(tl_pass.layer && tl_pass.only && tl_pass.what & HUD_PANEL);
    g_did.drawn++;
    g_did.packet = packet;
    strcat(g_order, tl_pass.what & HUD_NOTES ? "N" : "P");
}
static void test_layer(void) {
    u8* T = (u8*)(EB + 0x26F2398);
    static _Alignas(64) u8 gfx[0x8000];
    u64 g = (u64)gfx, memory = 0x1230000000ull;
    u32 room[2] = {0, 64u << 20}, one = 1, which = 7;
    static _Alignas(64) u8 chip[0x4000];
    const u64 commands[3] = {(u64)g_pm4, (u64)(g_pm4 + 0x1000), (u64)g_pm4};
    memcpy(chip, commands, sizeof commands);
    u64 c = (u64)chip, pass = 0x4170D6014170D601ull;
    memcpy(gfx + 0x50, &c, 8);
    memcpy(T + SURFACES_GFX, &g, 8); memcpy((void*)(EB + OWN_GFX), &g, 8); memcpy((void*)(EB + 0x26EE6A0), &pass, 8);
    g_ctx_is = g;
    memcpy(T + 0x65B8, &memory, 8); memcpy(T + 0x65C0, room, 8); memcpy(T + 0x6408, &one, 4); memcpy(T + 0x640C, &which, 4);
    memset(T + 7 * 0xE0 + 0x28, 0xFF, 4);
    assert(L.on && L.w == 1600 && L.h == 900 && g_from == L.at && g_to == L.at + 4 * L.bytes && g_to < 1ull << 40);
    game.bind = f_bind; game.viewport = f_viewport; game.clear = f_clear; game.draw = f_draw;
    memset(gfx + 0x40, 0x11, 16);
    for (int k = 0; k < 6; k++) {
        memset(&g_did, 0, sizeof g_did);
        u32 s = layer_surface(k % SLOTS);
        assert(s == 7 && g_did.s == 7 && g_did.bound == 1 && g_did.cleared == 1 && g_did.w == L.w && g_did.h == L.h && g_did.near == 0 && g_did.far == 1);
        const u32* cb = (const u32*)(T + 7 * 0xE0 + 0xA0);  // CB_COLOR0_BASE, PITCH, SLICE, VIEW, INFO
        u32 pitch = ((cb[1] & 0x7FF) + 1) * 8, high = ((cb[2] & 0x3FFFFF) + 1) * 64 / pitch;
        assert((u64)cb[0] << 8 == L.at + (u64)(k % SLOTS) * L.bytes && pitch >= L.w && high >= L.h && (u64)pitch * high * 4 <= L.bytes);
        assert((cb[4] >> 2 & 31) == 10);  // COLOR_8_8_8_8
        assert(hud_u32((u64)T + 0x65C0) >= 1600 * 900 * 4 && !hud_u64((u64)gfx + 0x40) && !hud_u64((u64)gfx + 0x48));
        if (!k) printf("the game's pool gives surface %u: %ux%u at our address, format %u of kind %u, %u KB of it\n", s, pitch, high, cb[4] >> 2 & 31, cb[4] >> 8 & 7, hud_u32((u64)T + 0x65C0) >> 10);
        // the chip is told of our address, by the game's own binding
        u32 told = bound_as(g, s, 0x318);
        assert((u64)told << 8 == L.at + (u64)(k % SLOTS) * L.bytes && bound_as(g, s, 0x319) == cb[1]);
        if (!k) printf("the game's binding tells the graphics chip 0x%llx\n", (unsigned long long)told << 8);
        game.give_back(s);
        assert(!hud_u32((u64)T + 0x65C0) && hud_u32((u64)T + 0x6408) == 1);  // the pool is as it was
    }
    // a frame: the panel once for a pair, with the eye that completes it, and each picture knows its frame
    static HudParts parts;
    parts = (HudParts){.list = 0x5550, .base = (u64)g_cmds, .n = 1, .p = {{0x40, 0x60, HUD_PANEL}}};
    g_sorted[1].parts = parts;
    u64 list = 0x5550;
    memcpy(g_packet + 0x187E0, &list, 8);
    HudPicture pic;
    g_stereo = 1;
    g_size = 0.7f;
    for (int both = 0; both < 2; both++)
        for (g_gun = 0; g_gun < 2; g_gun++)
            for (int eye = 0; eye < 2; eye++) {
                g_both = both;
                g_tag = (u32)(100 + 10 * both + 4 * g_gun + eye);
                if (both) g_tag &= ~1u;
                memset(&g_did, 0, sizeof g_did);
                g_order[0] = 0;
                draw_begins();
                int now = both || eye;
                assert(g_did.drawn == now && !strcmp(g_order, !now ? "" : g_gun ? "N" : "P") && (!now || g_did.packet == (u64)g_packet));
                assert(tl_pass.going && !tl_pass.only && !tl_pass.layer && tl_pass.what == (HUD_PANEL | (g_gun ? HUD_NOTES | HUD_CROSS : 0)));
                assert(d1_hud_picture(g_tag, &pic) == now && (!now || (pic.w == 1600 && pic.h == 900 && fabsf(pic.dist - 1.4f) < 1e-6f && fabsf(pic.width - 2 * 1.4f * tanf(0.5235988f)) < 1e-5f)));
                assert(hud_u32((u64)T + 0x6408) == 1 && !hud_u32((u64)T + 0x65C0));
            }
    // no surface to be had: everything is in the picture from then on
    u32 none = 0;
    memcpy(T + 0x65C4, &none, 4);
    g_tag = 201; g_both = g_gun = 0;
    g_said[0] = 0;
    for (int i = 1; i <= MOST_FAILS; i++) {  // (for a moment that is no matter: the next frame may have one again)
        draw_begins();
        assert(L.on == (i < MOST_FAILS) && !tl_pass.going && !d1_hud_picture(201, &pic) && !strstr(g_said, "no layer for the interface") == (i < MOST_FAILS));
    }
    L.cross = 0; g_gun = 1;
    draw_begins();
    assert(tl_pass.going && tl_pass.what == HUD_CROSS);
    L.cross = 1;
    draw_begins();
    assert(!tl_pass.going);
    L.cross = 0; g_gun = 0;
    atomic_store(&L.on, 1);
    memcpy(g_packet + 0x187E0, &(u64){0}, 8);
}
// All of it by the game's own 0x8B68E0, with everything of ours in it. What it draws on, where to and what it clears is only noted.
// The values it finds are those of the first run in the game, which ended here: the pass begins with numbers for a shader, and
// they were taken for the graphics context.
static char g_notes[512];
static void note(const char* fmt, ...) {
    size_t n = strlen(g_notes);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_notes + n, sizeof g_notes - n, fmt, ap);
    va_end(ap);
}
static void on_bind(u64* r, float* x) { (void)x; note(" bind%u", (u32)r[10]); assert(!r[9] && !(u32)r[13] && !(u32)r[14] && !(u32)r[8]); }
static void on_viewport(u64* r, float* x) {
    note(r[9] == g_ctx_is ? " view" : " WRONG");
    note("%ux%u", (u32)r[14], (u32)r[8]);
    assert(!(u32)r[10] && !(u32)r[13] && x[0] == 0 && x[8] == 1);
}
static void on_clear(u64* r, float* x) {
    (void)x;
    const u64* colour = (const u64*)(g_ctx_is + 0x40);
    note(!colour[0] && !colour[1] ? " clear" : " UNCLEAN");
    assert((u32)r[9] == 1 && !(u32)r[10] && !(u32)r[13] && !(u32)r[14]);
}
static void on_leaf_note(u64* r, float* x) { on_leaf(r, x); size_t n = strlen(g_notes); note("%s%c", n && g_notes[n - 1] <= '9' ? " " : "", g_seen[strlen(g_seen) - 1]); }
static PS4_SYSV_ABI u64 f_none(void) { return 0; }
static PS4_SYSV_ABI __m128 f_planes(void) { return (__m128){1, 1, 0, 0}; }
static const u8 k_noted[] = {0x90, 0x90, 0x90, 0x90, 0x90, 0xC3};
static void ready_whole(void) {  // before the detours are sealed, and after they were looked at
    static const u8 scope[] = {0x48, 0xC7, 0x07, 0, 0, 0, 0, 0xC6, 0x47, 0x08, 1, 0xC3}, one[] = {0xB8, 1, 0, 0, 0, 0xC3};
    put_code(0x8BD260, scope, sizeof scope);  // the matrix, for the shaders
    put_code(0x7EA940, one, sizeof one);
    put_code(0x818A30, k_noted, 6); put_code(0x7DE370, k_noted, 6); put_code(0x81C520, k_noted, 6);
    assert(d1_detour(0x818A30, k_noted, 5, on_bind) && d1_detour(0x7DE370, k_noted, 5, on_viewport) && d1_detour(0x81C520, k_noted, 5, on_clear));
}
static u8 g_was[3];
static void test_whole(void) {
    put_code(0x8B7D04, g_was, 3);
    static _Alignas(64) u8 gfx[0x8000], chip[0x4000];
    const u64 commands[3] = {(u64)g_pm4, (u64)(g_pm4 + 0x1000), (u64)g_pm4};
    memcpy(chip, commands, sizeof commands);
    u8* T = (u8*)(EB + SURFACES);
    u64 g = (u64)gfx, c = (u64)chip, zero = (u64)f_none, planes = (u64)f_planes, junk = 0x4170D6014170D601ull, memory = 0x1230000000ull;
    u32 room[2] = {0, 64u << 20}, one = 1, which = 7;
    g_ctx_is = g;
    memset(gfx, 0x11, sizeof gfx);
    memset(gfx + 0x1E78, 0, 0x700);  // (the textures bound: none)
    memcpy(gfx + 0x50, &c, 8);
    for (int i = 0; i < 0x200; i++) memcpy((void*)(EB + 0x26EE6A0 + 8 * i), &junk, 8);
    memcpy((void*)(EB + 0x273BF50 + 0x10), &zero, 8);
    memcpy((void*)(EB + 0x273BF20 + 8), &planes, 8);
    memcpy(T + 0x65B8, &memory, 8); memcpy(T + 0x65C0, room, 8); memcpy(T + 0x6408, &one, 4); memcpy(T + 0x640C, &which, 4);
    memset(T + 7 * SURFACE + 0x28, 0xFF, 4);
    game.bind = (void*)(EB + 0x818A30); game.viewport = (void*)(EB + 0x7DE370); game.clear = (void*)(EB + 0x81C520); game.draw = (void*)(EB + 0x8B68E0);
    static struct { u64 base, more[7]; } list;
    list.base = (u64)g_cmds;
    u64 l = (u64)&list;
    HudParts h = g_walk;
    h.list = l;
    g_sorted[2].parts = h;
    typedef PS4_SYSV_ABI void (*Draw)(u64, u32);
    Draw draw = (Draw)(uintptr_t)(EB + 0x8B68E0);
    static const struct { int stereo, both, gun; u32 tag; int broken; const char* notes; } way[] = {
        {0, 0, 0, 0, 0, " bind0 view2688x2880 abcdefghi"},                 // flat: the game's own way, and nothing else
        {1, 0, 0, 300, 0, " bind0 view2688x2880 abfhi"},                   // the left eye: without the panel's parts
        {1, 0, 0, 301, 0, " bind7 view1600x900 clear bind7 view1600x900 cdeg bind0 view2688x2880 abfhi"},
        {1, 1, 1, 302, 0, " bind7 view1600x900 clear bind7 view1600x900 cdeg bind0 view2688x2880 abhi"},
        {1, 1, 0, 304, 1, " bind0 view2688x2880 abcdefghi"},               // the interface has another context than the surfaces
        {1, 1, 0, 306, 2, ""},                                             // or none: then the game itself doesn't draw
        {1, 1, 0, 308, 3, " bind0 view2688x2880 abcdefghi"},               // or it leads nowhere
        {1, 1, 0, 310, 4, " bind0 view2688x2880 abcdefghi"},               // or there is no surface left
        {1, 1, 0, 312, 5, " bind0 view2688x2880 abcdefghi"}};              // or its commands go past their end
    HudPicture pic;
    for (unsigned i = 0; i < sizeof way / sizeof *way; i++) {
        u64 own = way[i].broken == 2 ? 0 : g, other = way[i].broken == 1 ? g + 0x100 : g, to = way[i].broken == 3 ? junk : c;
        u32 most = way[i].broken == 4 ? 0 : 64u << 20;
        memcpy((void*)(EB + OWN_GFX), &own, 8); memcpy(T + SURFACES_GFX, &other, 8); memcpy(gfx + 0x50, &to, 8); memcpy(T + 0x65C4, &most, 4);
        memcpy(chip + 8, &(u64){way[i].broken == 5 ? commands[0] - 4 : commands[1]}, 8);
        memset(gfx + 0x40, 0x11, 16);
        g_ctx_is = g;
        g_stereo = way[i].stereo; g_both = way[i].both; g_gun = way[i].gun; g_tag = way[i].tag;
        atomic_store(&L.on, 1);
        L.fails = way[i].broken ? MOST_FAILS - 1 : 2;
        g_notes[0] = g_seen[0] = g_said[0] = 0;
        memcpy(g_packet + 0x187E0, &l, 8);
        draw((u64)g_packet, 0);
        // (a drawing begins its own list of what was seen)
        assert(!strcmp(g_notes, way[i].notes) || (printf("%u: %s\n   for %s\n%s\n", i, g_notes, way[i].notes, g_said), 0));
        int panel = strstr(way[i].notes, "bind7") != NULL;
        assert(d1_hud_picture(way[i].tag, &pic) == panel && (!panel || !L.fails) && atomic_load(&L.on) == (way[i].broken == 0 || way[i].broken == 2) && !strstr(g_notes, "WRONG"));
        assert(!hud_u32((u64)T + 0x65C0) && hud_u32((u64)T + 0x6408) == 1 && !tl_pass.layer);  // nothing is left lying about
        if (i == 2) printf("one frame by the game's own function:%s\n", g_notes);
    }
    atomic_store(&L.on, 1);
    g_stereo = 0; g_both = g_gun = 0;
    memcpy(g_packet + 0x187E0, &(u64){0}, 8);
}
static int game_test(const char* path) {
    static const u32 pieces[] = {0x8B68E0, 0x8B6A70, 0x8B7AB2, 0x818DD0, 0x818EA0, 0x7E9B80, 0x166831C, 0x16683A0, 0x980C2B, 0x33E190, 0x166EE00, 0x9D7588, 0x1672DA0,
                                 0xA68CC0, 0xA6AF95, 0x8D37C0, 0x8D40EB, 0xACD16B, 0x18DCA00, 0x1A1F100, 0x2692560, 0x26F2398, 0x273B8C8,
                                 0x1076140, 0x7DE370, 0x7E1510, 0x12AA980, 0xF81F80, 0xF7D750, 0x2707D48, 0x7EA940, 0x165FE98, 0x14D0, 0x8BD100, 0x82BA20, 0x1609D08, 0x876230, 0x16C78B8, 0xC2E290, 0x263EF0, 0x57E60, 0x26EE6A0};
    if (!load_code(path, pieces, sizeof pieces / sizeof *pieces)) return 0;
    static u64 cookie = 0x1234567890ull, *cookie_at = &cookie;
    memcpy((void*)(EB + 0x1A1F100), &cookie_at, 8);
    u8* video_at = g_video;
    memcpy((void*)(EB + 0x2692560), &video_at, 8);
    memcpy((void*)(EB + 0x26F2398 + 0x1C), (u16[2]){W, H}, 4);     // the picture
    memcpy((void*)(EB + 0x18DEA10 + 5 * 6), (u16[2]){W, H}, 4);    // 0x818EA0's table: the size 0x7E9B80 answers
    put_code(0x980D5E, k_jmp_r14, 3);
    put_code(0x9D7663, k_jmp_r14, 3);

    float w, h, f[4], a[2], b[2];
    size_of_screen(&w, &h);
    root_frame(0, f);
    printf("as the game has it: a screen of %.0fx%.0f: sizes as in a 16:9 one %.0f wide\n", w, h, h * 16 / 9);
    assert(w == W && h == H && f[1] == 684 && f[3] == 2196);

    // off by itself, and then nothing of it is in the game
    u8 there[6];
    memcpy(there, (void*)(EB + 0x8B7EE3), 6);
    g_have_code = 1;
    for (int i = 0; i < 3; i++) {
#ifdef _WIN32
        _putenv_s("D1_VR_HUD_LAYER", i == 2 ? "yes" : i ? "0" : "");
#else
        setenv("D1_VR_HUD_LAYER", i == 2 ? "yes" : i ? "0" : "", 1);
#endif
        layer_boot(1);
        assert(!L.on && !L.at && !memcmp(there, (void*)(EB + 0x8B7EE3), 6) && !game.draw);
    }
    g_have_code = 0;
    static const u8 fill[] = {0x48, 0x89, 0xD1, 0x89, 0xF0, 0xF3, 0xAA, 0xC3}, nothing[] = {0x90, 0x90, 0x90, 0x90, 0x90, 0xC3};
    static const u8 yes[] = {0xB8, 1, 0, 0, 0, 0xC3}, done[] = {0xC3};
    put_code(0x12AA980, fill, sizeof fill);        // memset, from the console's own library
    put_code(0x12AA7D0, yes, sizeof yes);          // __cxa_guard_acquire and _release: made up once
    put_code(0x12AA7E0, done, sizeof done);
    put_code(0x1076900, nothing, sizeof nothing);  // what draws a command that can be seen: only told of here
    g_have_code = 1;
    assert(d1_detour(0x1076900, nothing, 5, on_leaf_note));
#ifdef _WIN32
    _putenv_s("D1_VR_HUD_LAYER", "1");
#else
    setenv("D1_VR_HUD_LAYER", "1", 1);
#endif
    g_said[0] = 0;
    d1_hud_boot();
    printf("%s\n", g_said);
    ready_whole();
    assert(g_band && !d1_detour_seal());
    memcpy(g_was, (void*)(EB + 0x8B7D04), 3);
    put_code(0x8B7D04, k_jmp_r15, 3);  // (a piece of it only, until test_whole)
    size_of_screen(&w, &h);
    assert(w == W && h == HB);
    for (int turned = 0; turned < 2; turned++) {
        root_frame(turned, f);
        assert(f[0] == 0 && f[1] == 0 && f[2] == W && f[3] == HB);  // all of its screen
    }
    u8 copy[] = {0xC7, 0x40, 0x44};
    assert(!memcmp((void*)(EB + 0x8B69C4), copy, 3) && !memcmp((void*)(EB + 0x8B69C7), &h, 4));
    // flat: the band, from its first line to its last, and all of it on the flat screen
    g_stereo = 0;
    draw_begins();
    stands(0, 0, 0, a);
    draw_begins();
    stands(W, HB, 0, b);
    printf("flat: its corners at %.3f, %.3f and %.3f, %.3f of the picture\n", a[0], a[1], b[0], b[1]);
    assert(near2(a, -1, 0.525f) && near2(b, 1, -0.525f));
    u32 top, high;
    assert(d1_ui_band(W, H, &top, &high) && top == 684 && high == HB && !d1_ui_band(1920, 1080, &top, &high));
    stands(W / 2.0f, HB / 2.0f, 0.5f, a);
    assert(near2(a, 0, 0));  // what is tilted vanishes towards the band's middle, not the old one
    // on the panel: all of it, edge to edge, and what is tilted looks as it does on a screen of the interface's own size
    static const float at[][3] = {{0, 0, 0}, {W, HB, 0}, {W, 0, 0}, {W / 2.0f, HB / 2.0f, 0}, {W / 2.0f, HB / 2.0f, 300}, {200, 300, 400}, {2500, 1400, -300}};
    float own[7][2];
    g_band = 0;
    memcpy((void*)(EB + 0x26F2398 + 0x1C), (u16[2]){W, HB}, 4);
    for (int i = 0; i < 7; i++) stands(at[i][0], at[i][1], at[i][2], own[i]);
    g_band = 1;
    tl_pass.layer = 1;
    memcpy((void*)(EB + 0x26F2398 + 0x1C), (u16[2]){(u16)L.w, (u16)L.h}, 4);
    for (int i = 0; i < 7; i++) { stands(at[i][0], at[i][1], at[i][2], a); assert(near2(a, own[i][0], own[i][1])); }
    assert(near2(own[0], -1, 1) && near2(own[1], 1, -1) && near2(own[4], 0, 0));
    tl_pass.layer = 0;
    memcpy((void*)(EB + 0x26F2398 + 0x1C), (u16[2]){W, H}, 4);
    picture_stands(0, 0, a);
    picture_stands(W, HB, b);
    assert(near2(a, -1, 0.525f) && near2(b, 1, -0.525f));
    // stereo: smaller around the middle, and a marker on its thing in both eyes
    g_distance = 2;
    for (g_stereo = 1, g_eye = 0; g_eye < 2; g_eye++) {
        draw_begins();
        stands(0, 0, 0, a);
        assert(near2(a, -0.7f + (g_eye ? -0.0116f : 0.0116f), 0.7f * 0.525f));
        float thing[2] = {0.3f, -0.6f}, x[16] = {thing[0], thing[1]};
        on_marker(NULL, x);
        typedef PS4_SYSV_ABI float (*Side)(void);
        float across = ((Side)(uintptr_t)(EB + 0x8D37C0))(), down = ((Side)(uintptr_t)(EB + 0x8D3810))();
        assert(across == W && down == HB);
        draw_begins();
        stands((x[0] + 1) / 2 * across, (1 - x[1]) / 2 * down, 0, a);
        printf("%s eye: a thing at %.3f, %.3f has its marker at %.3f, %.3f\n", g_eye ? "right" : "left", thing[0], thing[1], a[0], a[1]);
        assert(near2(a, thing[0], thing[1]));
    }
    test_walker();
    test_layer();
    test_whole();
    put_code(0x8B7D04, k_jmp_r15, 3);
    // the 3D view behind a menu
    static _Alignas(16) u8 scene[0x1000];
    float* m = (float*)(scene + 0x590);
    m[16] = 1; m[21] = 16.0f / 9; m[26] = -1; m[27] = -1;
    put_code(0xACD17C, k_jmp_r15, 3);
    Piece p = {.rbp = (u64)g_stack + 0x3000, .rsp = (u64)g_stack + 0x1000, .entry = EB + 0xACD177, .r14 = (u64)scene};
    assert(run_piece(&p) == 1 && m[16] == 1 && fabsf(m[21] - (float)W / H) < 1e-6f && m[26] == -1);  // square pixels in the picture's shape
    // none of it in stereo, except for a window that waits
    u64 list = 0x1234, now;
    g_size = 0;
    for (int i = 0; i < 3; i++) {
        g_stereo = i < 2;
        g_prompt = i == 1;
        memcpy(g_packet + 0x187E0, &list, 8);
        draw_begins();
        memcpy(&now, g_packet + 0x187E0, 8);
        assert(now == (i ? list : 0));
    }
    return 1;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_sums();
    g_render_w = 3840; g_render_h = 2160; g_vr = 0;  // 16:9: nothing to do, and nothing is touched
    d1_hud_boot();
    assert(!g_band && !g_said[0]);
    g_render_w = W; g_render_h = H; g_vr = 1;
    d1_hud_boot();  // other code than expected: left alone
    assert(!g_band && strstr(g_said, "stays as it is"));
    const char* path = getenv("D1_EBOOT");
    if (!path || !*path) puts("hud_test: the game's own code SKIPPED (D1_EBOOT not set)");
    else if (!game_test(path)) puts("hud_test: the game's own code SKIPPED (its addresses are taken in this process)");
    puts("hud_test: ok");
    return 0;
}

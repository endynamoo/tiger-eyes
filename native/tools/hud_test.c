// SPDX-License-Identifier: GPL-2.0-or-later
// The game's interface in a picture in the shape of an eye (src/d1hud.c): what is laid out for a 16:9 screen has to come to
// stand uncut in the picture's middle, and names and markers on what they belong to. With D1_EBOOT by the game's own code.
#include "../src/d1hud.c"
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
Module* d1_module_by_addr(u64 a) { static Module m; (void)a; return g_have_code ? &m : NULL; }
D1MouseUiMode d1_mouse_ui_mode(void) { return g_prompt ? D1_UI_MODE_PROMPT : D1_UI_MODE_NONE; }
int d1_vr_wanted(void) { return g_vr; }
int d1_vr_both_wanted(void) { return 0; }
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
static int game_test(const char* path) {
    static const u32 pieces[] = {0x8B68E0, 0x8B6A70, 0x8B7AB2, 0x818DD0, 0x818EA0, 0x7E9B80, 0x166831C, 0x16683A0, 0x980C2B, 0x33E190, 0x166EE00, 0x9D7588, 0x1672DA0,
                                 0xA68CC0, 0xA6AF95, 0x8D37C0, 0x8D40EB, 0xACD16B, 0x18DCA00, 0x1A1F100, 0x2692560, 0x26F2398, 0x273B8C8};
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

    g_have_code = 1;
    g_said[0] = 0;
    d1_hud_boot();
    printf("%s\n", g_said);
    assert(g_band && !d1_detour_seal());
    put_code(0x8B7D04, k_jmp_r15, 3);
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

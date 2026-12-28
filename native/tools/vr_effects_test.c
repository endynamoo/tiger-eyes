// SPDX-License-Identifier: GPL-2.0-or-later
// The game's picture effects left out of stereo frames (src/d1vrfx.c), on made-up records. With D1_EBOOT (the executable of
// build 56578) also by the game's own code: its functions set the passes up from those records, with and without us.
#include "../src/d1vrfx.c"
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

#include "game_code.h"

static char g_said[1024];
void d1_log(const char* fmt, ...) {
    size_t n = strlen(g_said);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_said + n, sizeof g_said - n, fmt, ap);
    va_end(ap);
}
static int g_have_code;
Module* d1_module_by_addr(u64 a) { static Module m; (void)a; return g_have_code ? &m : NULL; }
int d1_mem_valid(u64 addr, u64 len) { return addr && len; }
enum { STEREO = 0x5000, FLAT = 0x6000 };
static u64 g_packet_stereo;
static int g_showing;
int d1_vr_packet_stereo(u64 packet) { return packet && packet == g_packet_stereo; }
int d1_vr_showing(void) { return g_showing; }
static void env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

// ---- made-up records ----
static _Alignas(32) u8 g_view[0x2910], g_fx[0x1500];
static const float k_fringes[8] = {0.2f, 0.8f, 0.0f, 0.01f, 0.1f, 0.9f, 0.0f, 1.0f};
static float f32(const u8* p) { float v; memcpy(&v, p, 4); return v; }
static u32 u32_at(const u8* p) { u32 v; memcpy(&v, p, 4); return v; }
static void put(u8* p, float v) { memcpy(p, &v, 4); }
static void records(void) {
    memset(g_view, 0x11, sizeof g_view);
    memset(g_fx, 0x11, sizeof g_fx);
    const u32 aiming = 1, on = 1;
    const u64 two = 2;
    memcpy(g_view + VIEW_FOCUS, &aiming, 4);
    memcpy(g_view + VIEW_BLUR, &on, 4);
    put(g_fx + 0x30, 0.5f); put(g_fx + 0x34, 0.5f); put(g_fx + 0x38, 0.6f); put(g_fx + 0x3C, 0.6f);  // the vignette's shape
    put(g_fx + 0x40, 1.0f); put(g_fx + 0x44, 1.0f);
    put(g_fx + 0x50, 0.3f); put(g_fx + 0x54, 0.5f); put(g_fx + FX_GRAIN, 1.5f);
    put(g_fx + 0x60, 0.0f); put(g_fx + 0x64, 1.0f);                                                  // where it starts and ends
    put(g_fx + 0x70, 0.0f); put(g_fx + 0x74, 0.0f); put(g_fx + FX_VIGNETTE, 0.7f);
    memcpy(g_fx + FX_FRINGES, k_fringes, sizeof k_fringes);
    memcpy(g_fx + FX_COUNT, &two, 8);
    for (int i = 0; i < 2; i++)
        for (int k = 0; k < 20; k++) put(g_fx + FX_LIST + i * FX_EACH + k * 4, 0.25f + (float)k);
}
static void test_fields(void) {
    static u8 view[sizeof g_view], fx[sizeof g_fx];
    static const struct { u32 at, n; int bit, in_view; } where[] = {
        {VIEW_FOCUS, 4, FOCUS, 1}, {VIEW_BLUR, 4, BLUR, 1}, {FX_GRAIN, 4, GRAIN, 0}, {FX_VIGNETTE, 4, VIGNETTE, 0}, {FX_FRINGES, 32, FRINGES, 0},
        {FX_LIST + 0x40, 4, BLUR, 0}, {FX_LIST + 0x48, 4, BLUR, 0}, {FX_LIST + 0x90, 4, BLUR, 0}, {FX_LIST + 0x98, 4, BLUR, 0}};
    for (int off = 0; off <= ALL; off++) {  // each switch clears its own and nothing else
        records();
        memcpy(view, g_view, sizeof view);
        memcpy(fx, g_fx, sizeof fx);
        leave_out(g_view, g_fx, off);
        for (unsigned i = 0; i < sizeof where / sizeof *where; i++)
            if (off & where[i].bit) memset((where[i].in_view ? view : fx) + where[i].at, 0, where[i].n);
        assert(!memcmp(view, g_view, sizeof view) && !memcmp(fx, g_fx, sizeof fx));
    }
    records();  // a count that makes no sense: the list is left alone
    const u64 many = 1000;
    memcpy(g_fx + FX_COUNT, &many, 8);
    leave_out(g_view, g_fx, ALL);
    assert(f32(g_fx + FX_LIST + 0x40) == 16.25f);
    assert(kept(NULL) == 0 && kept("0") == 0 && kept("grain") == GRAIN && kept("grain,shake , focus") == (GRAIN | SHAKE | FOCUS) && kept("all") == ALL);
    g_said[0] = 0;
    assert(kept("grian") == 0 && strstr(g_said, "no effect called grian"));
}

// ---- the game's own code ----
static u8 g_packet[0x20000];

static _Alignas(32) u8 g_context[0x400];
// The passes the game sets up for this frame: 0x89D280 itself
static u32 passes(void) {
    typedef PS4_SYSV_ABI void (*Setup)(u8* context, u8* packet, u8* view, u32, u32, u32, u8* fx, void* out);
    memset(g_context, 0, sizeof g_context);
    ((Setup)(uintptr_t)(EB + 0x89D280))(g_context, g_packet, g_view, 1, 2, 3, g_fx, NULL);
    return (u32)(g_context[0x330] | g_context[0x333] << 1 | g_context[0x334] << 2 | g_context[0x335] << 3);
}
// How dark the corners get by the game's 0x8720C0: the overlay's shader takes it from the third number of the last row, negated
static float corners(void) {
    typedef PS4_SYSV_ABI void (*Shape)(u8* packet, u8* fx, u32 surface, float* out);
    _Alignas(32) float out[20];
    ((Shape)(uintptr_t)(EB + 0x8720C0))(g_packet, g_fx, 0, out);
    return -out[18];
}
// What the grain's pass adds and multiplies by: 0x873072 to 0x8730FE, turned round as at 0x873181 for the shader
static void grain(float add[2], float mul[2]) {
    Piece p = {.r13 = (u64)g_fx, .rbp = (u64)g_stack + 0x3000, .rsp = (u64)g_stack + 0x1000, .entry = EB + 0x873072};
    assert(run_piece(&p) == 1);
    const float* v = (const float*)(g_stack + 0x1000 + 0xD0);
    add[0] = v[3]; add[1] = v[1]; mul[0] = v[2]; mul[1] = v[0];
}
// The eight numbers of the fringes as the composite gets them: 0x872782 to 0x8727E4, with the game's own switch for them on
static void fringes(float out[8]) {
    static _Alignas(32) u8 params[0x100];
    *(u8*)(EB + 0x18DEEF4) = 1;
    Piece p = {.r12 = (u64)params, .r13 = (u64)g_fx, .rbp = (u64)g_stack + 0x3000, .rsp = (u64)g_stack + 0x1000, .entry = EB + 0x872782};
    assert(run_piece(&p) == 1);
    memcpy(out, params + 0xB0, 32);
}
static int camera_is_shaken(int al) {
    static u8 camera[0x800];
    Piece p = {.r15 = (u64)camera, .rax = 0xABCD00u | (u32)al, .rbp = (u64)g_stack + 0x3000, .rsp = (u64)g_stack + 0x1000, .entry = EB + 0x8F103A};
    return run_piece(&p) == 2;
}

static int game_test(const char* path) {
    static const u32 pieces[] = {0x89D280, 0x8A2360, 0x818DD0, 0x874A60, 0x874880, 0x8720C0, 0x872782, 0x873072, 0x88C220, 0x8F103A, 0x16655A0, 0x1665760, 0x166674C, 0x1665628,
                                 0x1A238A0, 0x1AC6320, 0x18DEEF4, 0x26EFCB0, 0x26F2398, 0x271FE40, 0x295C460};
    if (!load_code(path, pieces, sizeof pieces / sizeof *pieces)) return 0;
    // one kind of screen effect, found the way the game finds a tag, and a surface of an eye's size
    static u64 kinds[8], object[8], *table = kinds;
    kinds[2] = (u64)object;
    *(u64***)(EB + 0x1A238A0) = &table;
    *(u8*)(EB + 0x295C480) = 1;
    memcpy((void*)(EB + 0x26F2398 + 0x1C), (u16[2]){2688, 2880}, 4);
    put_code(0x8727E4, k_jmp_r14, 3);
    put_code(0x8730FE, k_jmp_r14, 3);
    static _Alignas(16) float instance[32];
    u64 at = (u64)instance;  // its first word is tag 0
    float add[2], mul[2], eight[8];
    static const float none[8];

    records();
    for (int i = 0; i < 2; i++) memcpy(g_fx + FX_LIST + i * FX_EACH, &at, 8);
    static u8 fresh[sizeof g_fx], fresh_view[sizeof g_view];
    memcpy(fresh, g_fx, sizeof fresh);
    memcpy(fresh_view, g_view, sizeof fresh_view);
    u32 all = passes();
    assert(all == 15);  // blur along the motion, the aiming's depth of field, its buffers, motion blur
    grain(add, mul);
    fringes(eight);
    printf("as the game has it: passes %x, corners %.0f%% darker, grain adds %.2f..%.2f and multiplies by %.2f..%.2f, fringes %.3f of the picture wide\n", all,
           corners() * 100, add[1], add[0] + add[1], mul[1], mul[0] + mul[1], eight[3]);
    assert(fabsf(corners() - 0.7f) < 1e-6f && add[0] != 0 && mul[0] != 0 && !memcmp(eight, k_fringes, sizeof eight));

    // each effect by its own switch
    static const struct { int bit; u32 left; } by[] = {{FOCUS, 9}, {BLUR, 6}};
    for (int i = 0; i < 2; i++) {
        memcpy(g_fx, fresh, sizeof fresh); memcpy(g_view, fresh_view, sizeof fresh_view);
        leave_out(g_view, g_fx, by[i].bit);
        assert(passes() == by[i].left);
    }
    memcpy(g_fx, fresh, sizeof fresh); memcpy(g_view, fresh_view, sizeof fresh_view);

    // the hooks as they are installed at boot, in the game's code
    g_have_code = 1;
    env("D1_VR_KEEP", "");
    g_said[0] = 0;
    assert(known());
    d1_vr_effects_boot();
    assert(!d1_detour_seal());
    assert(!strcmp(g_said, "[vr] left out of the stereo picture: focus blur vignette fringes grain shake"));
    put_code(0x8F1095, k_jmp_r13, 3);
    put_code(0x8F1101, k_jmp_r14, 3);
    g_packet_stereo = 0;
    assert(passes() == 15 && !memcmp(fresh, g_fx, sizeof fresh) && !memcmp(fresh_view, g_view, sizeof fresh_view));  // a flat frame: as it was
    assert(camera_is_shaken(1) && !camera_is_shaken(0));
    g_packet_stereo = (u64)g_packet;
    g_showing = 1;
    u32 left = passes();
    grain(add, mul);
    fringes(eight);
    printf("in stereo: passes %x, corners %.0f%% darker, grain adds %.2f and multiplies by %.2f, fringes %.3f wide\n", left, fabsf(corners()) * 100, add[0] + add[1],
           mul[0] + mul[1], eight[3]);
    assert(left == 0 && corners() == 0 && add[0] == 0 && add[1] == 0 && mul[0] == 0 && mul[1] == 1 && !memcmp(eight, none, sizeof eight));
    assert(!camera_is_shaken(1) && !camera_is_shaken(0));

    return 1;
}

int main(void) {
    test_fields();
    const char* path = getenv("D1_EBOOT");
    if (!path || !*path) puts("vr_effects_test: the game's own code SKIPPED (D1_EBOOT not set)");
    else if (!game_test(path)) puts("vr_effects_test: the game's own code SKIPPED (its addresses are taken in this process)");
    puts("vr_effects_test: ok");
    return 0;
}

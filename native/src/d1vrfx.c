// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: what the game does to its finished picture and to its camera, left out while the headset shows it in stereo
// (D1_VR=2). On the flat screen (menus, cutscenes, third person) and without VR nothing changes.
//
// Build 56578. The game draws its post-processing from two records that belong to one frame: the view (a member of the frame
// packet) and the frame's screen effects S. 0x89D280 sets the passes up from both, once a frame, and is called from
// 0x80CEBE only: rsi = packet, rdx = view, first stack argument = S. Passes left out there are not drawn at all.
//
//   focus      view+0x3B4: the depth of field (0 none, 1 and 5 aiming, 2..4 and 6 cutscenes), read at 0x89D327. Everything
//              but the point aimed at gets soft, and the weapon with it. In a headset the eyes do that themselves.
//   blur       view+0x3E0: motion blur if 1 (0x89D37F); and in the list of effects S+0xD0 (0x50 each, S+0x14D0 of them) the
//              blur towards a point (+0x40, read at 0x8748D1) and along the motion (+0x48, 0x874AB4). They smear by how far
//              the picture moved, which in a headset is every turn of the head.
//   vignette   S+0x78: how dark the corners get (0x872183; the overlay's shader makes 1 - it * falloff of it).
//   fringes    S+0x80..0x9F: chromatic aberration, where it starts and ends and how wide it is, for its size and for its mix
//              (0x8727B5, 0x8727C2). Red is drawn outwards and blue inwards by the distance from the middle: with all
//              eight 0, both land on the pixel itself.
//   grain      S+0x58: film grain. 0 is the game's own way to have none (0x873096: it then adds 0 and multiplies by 1).
//   shake      0x8F103A, in the camera's update: al says that a matrix from the player's effects (0x8FEFA0: explosions, hits,
//              shots) or from the held weapon's animation (0x6E9BA0: steps, reloads) is to be put on the finished camera.
//              Aim and shots don't use that camera. With al cleared the camera stays where the player's eyes are.
//
// Not here: the field of view's kicks (sprint, aiming), which d1vr.c replaces with the headset's own; the red of a hit and
// low health, which tell the player something.
#include "d1vr.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum { FOCUS = 1, BLUR = 2, VIGNETTE = 4, FRINGES = 8, GRAIN = 16, SHAKE = 32, ALL = 63 };
static const struct { const char* name; int bit; } k_names[] = {
    {"focus", FOCUS}, {"blur", BLUR}, {"vignette", VIGNETTE}, {"fringes", FRINGES}, {"grain", GRAIN}, {"shake", SHAKE}, {"all", ALL}};
static int g_off;  // what is left out

enum {
    VIEW_FOCUS = 0x3B4, VIEW_BLUR = 0x3E0,
    FX_GRAIN = 0x58, FX_VIGNETTE = 0x78, FX_FRINGES = 0x80, FX_FRINGES_SIZE = 0x20,
    FX_LIST = 0xD0, FX_EACH = 0x50, FX_COUNT = 0x14D0, FX_MOST = (FX_COUNT - FX_LIST) / FX_EACH,
    FX_BLUR_TO = 0x40, FX_BLUR_ALONG = 0x48,
};

// D1_VR_KEEP: names of effects to keep, with commas between them
static int kept(const char* list) {
    int keep = 0;
    while (list && *list) {
        size_t n = strcspn(list, ", ");
        int found = 0;
        for (unsigned i = 0; i < sizeof k_names / sizeof *k_names; i++)
            if (strlen(k_names[i].name) == n && !memcmp(list, k_names[i].name, n)) { keep |= k_names[i].bit; found = 1; }
        if (n && !found && !(n == 1 && *list == '0')) d1_log("[vr] D1_VR_KEEP: there is no effect called %.*s", (int)n, list);
        list += n;
        list += strspn(list, ", ");
    }
    return keep;
}

static void leave_out(u8* view, u8* fx, int off) {
    const u32 none = 0;
    if (off & FOCUS) memcpy(view + VIEW_FOCUS, &none, 4);
    if (off & GRAIN) memcpy(fx + FX_GRAIN, &none, 4);
    if (off & VIGNETTE) memcpy(fx + FX_VIGNETTE, &none, 4);
    if (off & FRINGES) memset(fx + FX_FRINGES, 0, FX_FRINGES_SIZE);
    if (!(off & BLUR)) return;
    memcpy(view + VIEW_BLUR, &none, 4);
    u64 n;
    memcpy(&n, fx + FX_COUNT, 8);
    for (u64 i = 0; i < n && n <= FX_MOST; i++) {
        memcpy(fx + FX_LIST + i * FX_EACH + FX_BLUR_TO, &none, 4);
        memcpy(fx + FX_LIST + i * FX_EACH + FX_BLUR_ALONG, &none, 4);
    }
}

// 0x89D280, before its first instruction. The guest's stack begins above the saved registers and its red zone (trampoline.h).
static void on_post(u64* r, float* x) {
    (void)x;
    static atomic_int said;
    u64 packet = r[10], view = r[13], fx = ((const u64*)((u8*)(r + 16) + 128))[1];
    if (!d1_vr_packet_stereo(packet) || !d1_mem_valid(view, VIEW_BLUR + 4) || !d1_mem_valid(fx, FX_COUNT + 8)) return;
    leave_out((u8*)view, (u8*)fx, g_off);
    if (!atomic_exchange(&said, 1)) d1_log("[vr] the first stereo frame is drawn without the game's picture effects");
}
static void on_camera_matrix(u64* r, float* x) {
    (void)x;
    if (d1_vr_showing()) r[15] &= ~0xFFull;
}

// The instructions that give the numbers above their meaning. All of them, or nothing is touched.
static const struct { u32 va; u8 n, code[9]; } k_reads[] = {
    {0x89D2BE, 7, {0x49, 0x8D, 0x85, 0x70, 0x03, 0, 0}},           // lea rax,[view+0x370]
    {0x89D327, 3, {0x8B, 0x46, 0x44}},                             // mov eax,[rsi+0x44]: view+0x3B4
    {0x89D2CC, 7, {0x49, 0x8D, 0x85, 0xBC, 0x03, 0, 0}},           // lea rax,[view+0x3BC]
    {0x89D37F, 4, {0x83, 0x78, 0x24, 0x01}},                       // cmp dword [rax+0x24],1: view+0x3E0
    {0x872183, 5, {0xC5, 0xFA, 0x10, 0x5B, 0x78}},                 // vmovss xmm3,[S+0x78]
    {0x8727B5, 9, {0xC4, 0xC1, 0x78, 0x28, 0x85, 0x80, 0, 0, 0}},  // vmovaps xmm0,[S+0x80]
    {0x8727C2, 9, {0xC4, 0xC1, 0x78, 0x28, 0x85, 0x90, 0, 0, 0}},  // vmovaps xmm0,[S+0x90]
    {0x87307A, 6, {0xC4, 0xC1, 0x78, 0x28, 0x45, 0x50}},           // vmovaps xmm0,[S+0x50]
    {0x874A61, 7, {0x4C, 0x8B, 0x87, 0xD0, 0x14, 0, 0}},           // mov r8,[S+0x14D0]
    {0x8748D1, 5, {0xC5, 0xFA, 0x10, 0x4F, 0x40}},                 // vmovss xmm1,[effect+0x40]
    {0x874AB4, 5, {0xC5, 0xF8, 0x28, 0x4F, 0x40}},                 // vmovaps xmm1,[effect+0x40]: +0x48 is its third
};
static int known(void) {
    for (unsigned i = 0; i < sizeof k_reads / sizeof *k_reads; i++) {
        u64 at = 0x400000ull + k_reads[i].va;
        if (!d1_module_by_addr(at) || memcmp((const void*)at, k_reads[i].code, k_reads[i].n)) return 0;
    }
    return 1;
}

void d1_vr_effects_boot(void) {
    static const u8 post[] = {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57};           // push rbp; mov rbp,rsp; push r15
    static const u8 matrix[] = {0x41, 0x8B, 0x8F, 0x74, 0x04, 0, 0};         // mov ecx,[r15+0x474]
    static const u8 test_al[] = {0x84, 0xC0, 0x74, 0x6C};                    // test al,al; je: no matrix
    g_off = ALL & ~kept(getenv("D1_VR_KEEP"));
    int picture = (g_off & ~SHAKE) && known() && d1_detour(0x89D280, post, sizeof post, on_post);
    int camera = (g_off & SHAKE) && d1_module_by_addr(0x400000 + 0x8F1091) &&
                 !memcmp((const void*)(0x400000ull + 0x8F1091), test_al, sizeof test_al) && d1_detour(0x8F103A, matrix, sizeof matrix, on_camera_matrix);
    char left[96] = "";
    for (unsigned i = 0; i + 1 < sizeof k_names / sizeof *k_names; i++)
        if (g_off & k_names[i].bit && (k_names[i].bit == SHAKE ? camera : picture)) { strcat(left, " "); strcat(left, k_names[i].name); }
    d1_log("[vr] left out of the stereo picture:%s", *left ? left : " nothing");
}

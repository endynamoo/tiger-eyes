// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: aiming with the gun in the hand (D1_VR=2 with a controller), build 56578.
//
// The game keeps two directions, and this uses that:
//   - the look record ([0x273EB28] + 0x1D0): what the stick, the mouse and, in VR, the head turn. c_first_person_camera (0x8E6980)
//     looks along it.
//   - the unit's aim: the same angles, once a tick, by way of the player's action. The players' update (0x914A80) makes a direction of the
//     action's yaw and pitch, and 0xBD22F0 gives it to the unit (+0x9F4). Shots, grenades, melee and the way the body faces go by that one.
// So the hand's angles go into the update's own copy of the action (0x9166C7), and the look record never hears of them.
//
// Where a shot goes (0xBCAB00, once a projectile): 0xBD2E50 takes the unit's aim as its direction and puts its start on the line from the
// eye (0xBD31E0) along it, level with the muzzle. 0x902C20 then sends a ray of 128 along the aim, from the eye, and turns the shot from
// its start to what the ray hits. The game shoots from the eye, then; a hand's barrel is beside it. So: a ray from the
// muzzle along the barrel, with the game's own test, and the aim goes from the eye to what that hits. The shot lands where the
// barrel points. With D1_VR_SHOT=gun it also starts at the muzzle; as the game bends it to the same point, both agree.
//
// The action's stick is relative to its yaw, so it is turned back by the angle between the two: the player walks where they look.
//
// Without a controller, in menus, vehicles, with a sword, out of first person and while sprinting the aim is the head's, as before.
#include "d1vrgun.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "d1.h"
#include "d1vr.h"
#include "d1vrpad.h"
#include "ui.h"

#ifndef EB
#define EB 0x400000ull
#endif
enum {
    VA_LOOK_STATE = 0x273EB28,  // -> the local players' look records
    LOOK_UNIT = 0x1C0,          // the first one's unit
    PLAYER_UNIT = 0x644,
    // the players' update's stack, from rbp, at 0x9166C7
    PU_PLAYER = -0x3D8, PU_HANDLE = -0x3B4,  // its player, and the player's handle
    PU_ACTION = -0x160,                      // its copy of the action:
    ACT_FLAGS = 0x04, ACT_YAW = 0x08, ACT_PITCH = 0x0C,  // (pitch: down is positive, unlike everywhere in here)
    ACT_AHEAD = 0x20, ACT_LEFT = 0x24,       // the stick, -1 to 1
    ACT_HELP = 0x90 + 0x38,                  // the aim help's flags: 2, it has a target, and bends shots to it
    ACT_NO_AIM = 0x200000,
    // the look update's, at 0x91D797
    LU_LOCAL = -0x2FC, LU_AIM = -0x270,      // the local player's number; the direction the aim help looks along
    // the projectile's, at 0xBCAF82
    SH_UNIT = -0x1860, SH_START = -0x90,
};
#define RAY_FAR 128.0f  // the game's own, 0x902DB5
static const float k_pi = 3.14159265f, k_up_limit = 1.4922565f;

// The game's own functions, all called on its simulation's thread, where the game calls them too
typedef struct { _Alignas(16) float from[4], to[4]; u8 one, unused[3]; u32 filter, ignore, end; } Ray;  // 0x20FAE0's question
typedef struct { _Alignas(16) float at[4]; u8 rest[0xF0]; } RayHit;
_Static_assert(offsetof(Ray, one) == 0x20 && offsetof(Ray, filter) == 0x24 && offsetof(Ray, ignore) == 0x28, "the game's layout");
static struct {
    void (PS4_SYSV_ABI *eye)(u32 unit, float at[4]);
    u8 (PS4_SYSV_ABI *ray)(const Ray* q, RayHit* hit);
    u32 (PS4_SYSV_ABI *entity)(u32 player);  // a player's, and an entity's number in the collision world
    u32 (PS4_SYSV_ABI *body)(u32 entity);
} game;

static struct {
    int hand, shot_from_gun, help;        // the settings
    int sprint;
    float dir[3], muzzle[3];              // the aim, and the muzzle from the eye, of the last tick
    u64 ms;                               // when; 0: the head aims
    int said, said_shot;
} G;

static u32 at32(u64 a) { u32 v; memcpy(&v, (const void*)a, 4); return v; }
static u64 at64(u64 a) { u64 v; memcpy(&v, (const void*)a, 8); return v; }
static float atf(u64 a) { float v; memcpy(&v, (const void*)a, 4); return v; }
static void put(u64 a, const void* v, size_t n) { memcpy((void*)a, v, n); }
static u64 gun_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000 + (u64)t.tv_nsec / 1000000 + 1;
}
static float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static u32 my_unit(void) {
    u64 look = at64(EB + VA_LOOK_STATE);
    return look ? at32(look + LOOK_UNIT) : 0xFFFFFFFFu;
}

// What is there from a to b, but for the player's own body, by the test 0x902C20 makes. 1: something, at hit
static int ray(u32 player, const float a[3], const float b[3], float hit[3]) {
    Ray q = {.from = {a[0], a[1], a[2], 1}, .to = {b[0], b[1], b[2], 1}, .one = 1, .filter = 0x8A};
    q.ignore = 0x02FFF000u | (game.body(game.entity(player)) & 0xFFFu);
    RayHit h;
    memset(&h, 0, sizeof h);
    if (!game.ray(&q, &h) || !isfinite(h.at[0] + h.at[1] + h.at[2])) return 0;
    memcpy(hit, h.at, 12);
    return 1;
}

// Sprinting is a press of the stick while it is pushed ahead, until it is let go or the gun is used. The game only sprints the way the body
// faces, so for that long the body faces where the player looks.
static int sprinting(void) {
    PadState p;
    d1_input_get(&p);
    int ahead = 128 - p.ly;
    if (ahead < 64 || p.l2 > 60 || p.r2 > 60 || (p.buttons & (D1VP_L1 | D1VP_R1 | D1VP_SQUARE | D1VP_TRIANGLE))) G.sprint = 0;
    else if (p.buttons & D1VP_L3) G.sprint = 1;
    return G.sprint;
}

// 0x9166C7, in the players' update: once a tick for each player, the action is about to become the unit's control.
static void on_action(u64* r, float* x) {
    (void)x;
    u64 bp = r[11], act = bp + PU_ACTION;
    u32 unit = at32(at64(bp + PU_PLAYER) + PLAYER_UNIT), player = at32(bp + PU_HANDLE);
    if (unit == 0xFFFFFFFFu || unit != my_unit()) return;
    G.ms = 0;
    float yaw = atf(act + ACT_YAW), up = -atf(act + ACT_PITCH), late, followed;
    d1_mouse_vr_angles(&late, &followed);
    float base = yaw - followed, kick = up - d1_vr_head_pitch();  // the body; and what recoil has added to the head's own pitch
    if (!(kick > 0.003f)) kick = 0;                                 // (also when it isn't a number)
    if (kick > 0.5f) kick = 0.5f;
    D1VrBarrel gun;
    int held = !(at32(act + ACT_FLAGS) & ACT_NO_AIM) && d1_vr_first_person() && !d1_ui_over_world() && !d1_mouse_in_vehicle() && !d1_mouse_in_sword() &&
               d1_vr_barrel(base, kick, &gun);
    if (!held) { d1_vr_gun(0, 0, 0); return; }

    _Alignas(16) float eye[4] = {0};
    game.eye(unit, eye);
    float from[3], to[3], hit[3], aim[3], len;
    for (int i = 0; i < 3; i++) from[i] = eye[i] + gun.muzzle[i];
    if (ray(player, eye, from, hit))  // a gun held through a wall ends at the wall
        for (int i = 0; i < 3; i++) from[i] = eye[i] + (hit[i] - eye[i]) * 0.9f;
    for (int i = 0; i < 3; i++) to[i] = from[i] + gun.dir[i] * RAY_FAR;
    if (ray(player, from, to, hit)) memcpy(to, hit, sizeof to);
    for (int i = 0; i < 3; i++) aim[i] = to[i] - from[i];
    float far = sqrtf(dot(aim, aim));
    for (int i = 0; i < 3; i++) aim[i] = to[i] - eye[i];
    len = sqrtf(dot(aim, aim));
    if (!(len > 0.05f)) memcpy(aim, gun.dir, sizeof aim), len = 1;  // pointed into the player's own eye
    for (int i = 0; i < 3; i++) { G.dir[i] = aim[i] / len; G.muzzle[i] = from[i] - eye[i]; }
    G.ms = gun_ms();
    int sprint = sprinting();
    d1_vr_gun(1, gun.kick, sprint ? 0 : fmaxf(far / d1_vr_scale(), 0.01f));
    if (!G.said++) d1_log("[vr] the gun is in the hand: the aim follows it, the view the head");
    if (!G.help) {
        u32 flags = at32(act + ACT_HELP) & ~2u;
        put(act + ACT_HELP, &flags, 4);
    }
    if (sprint) return;

    float to_yaw = atan2f(G.dir[1], G.dir[0]), to_up = asinf(fmaxf(-1, fminf(1, G.dir[2])));
    to_up = fmaxf(-k_up_limit, fminf(k_up_limit, to_up));
    float ahead = atf(act + ACT_AHEAD), left = atf(act + ACT_LEFT), a = yaw - to_yaw, c = cosf(a), s = sinf(a);
    float walk[2] = {fmaxf(-1, fminf(1, ahead * c - left * s)), fmaxf(-1, fminf(1, ahead * s + left * c))};
    float turn[2] = {to_yaw < 0 ? to_yaw + 2 * k_pi : to_yaw, -to_up};  // (as 0x9202A0 writes them: from 0)
    put(act + ACT_YAW, turn, sizeof turn);
    put(act + ACT_AHEAD, walk, sizeof walk);
}

// 0x91D797, in the look update: the direction the aim help looks for targets along. It is the look's; the help is for the gun.
static void on_aim_help(u64* r, float* x) {
    (void)x;
    u64 bp = r[11];
    if (at32(bp + LU_LOCAL) != 0 || !G.ms || gun_ms() - G.ms > 200) return;
    put(bp + LU_AIM, G.dir, sizeof G.dir);
}

// 0xBCAF82, for a projectile with a player behind it: its start has just been put on the line from the eye.
static void on_shot(u64* r, float* x) {
    (void)x;
    u64 bp = r[11];
    u32 unit = at32(bp + SH_UNIT);
    if (!G.ms || gun_ms() - G.ms > 200 || unit == 0xFFFFFFFFu || unit != my_unit()) return;
    _Alignas(16) float eye[4] = {0};
    game.eye(unit, eye);
    float start[3];
    for (int i = 0; i < 3; i++) start[i] = eye[i] + G.muzzle[i];
    put(bp + SH_START, start, sizeof start);
    if (!G.said_shot++) d1_log("[vr] the first shot from the gun's own muzzle, %.2f %.2f %.2f from the eye", G.muzzle[0], G.muzzle[1], G.muzzle[2]);
}

static int chosen(const char* name, const char* other) {
    const char* e = getenv(name);
    return e && !strcmp(e, other);
}
void d1_vr_gun_install(void) {
    static const u8 s_action[6] = {0x8B, 0x85, 0xA4, 0xFE, 0xFF, 0xFF};  // mov eax,[rbp-15Ch]
    static const u8 s_help[5] = {0x4B, 0x8D, 0x74, 0x2E, 0x30};          // lea rsi,[r14+r13+30h]
    static const u8 s_shot[12] = {0xC5, 0xF9, 0x57, 0xC0, 0xC5, 0xFA, 0x10, 0x8D, 0x40, 0xFF, 0xFF, 0xFF};  // vxorpd xmm0,xmm0,xmm0; vmovss xmm1,[rbp-0C0h]
    G.hand = !chosen("D1_VR_AIM", "head");
    G.shot_from_gun = chosen("D1_VR_SHOT", "gun");
    G.help = !chosen("D1_VR_AIM_HELP", "0");
    game.eye = (void*)(EB + 0xBD31E0);
    game.ray = (void*)(EB + 0x20FAE0);
    game.entity = (void*)(EB + 0x6ED930);
    game.body = (void*)(EB + 0x21E6C0);
    if (!G.hand) { d1_log("[vr] D1_VR_AIM=head: the gun is aimed with the head"); return; }
    if (!d1_detour(0x9166C7, s_action, sizeof s_action, on_action)) { d1_log("[vr] the gun is aimed with the head: this isn't the game's code for its aim"); return; }
    int help = d1_detour(0x91D797, s_help, sizeof s_help, on_aim_help), shot = G.shot_from_gun && d1_detour(0xBCAF82, s_shot, sizeof s_shot, on_shot);
    d1_log("[vr] with a controller the gun is aimed with the hand; shots start at the %s, aim help %s", shot ? "gun" : "eye",
           !G.help ? "off" : help ? "by the gun" : "by the view");
}

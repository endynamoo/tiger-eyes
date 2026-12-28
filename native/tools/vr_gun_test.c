// SPDX-License-Identifier: GPL-2.0-or-later
// The hand's aim on its way into the game (src/d1vrgun.c), against made-up stack frames and a made-up level: no game or
// headset needed. What it can't show: that the game's code is what d1vrgun.c says it is; the hooks only go in where its bytes are.
#include <stdint.h>
#include "../src/d1.h"
static u8* g_eb;
#define EB ((u64)(uintptr_t)g_eb)
#include "../src/d1vrgun.c"
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

static char g_said[8192];
void d1_log(const char* fmt, ...) {
    size_t n = strlen(g_said);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_said + n, sizeof g_said - n, fmt, ap);
    va_end(ap);
}
static void env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

// The runner's other parts
static PadState g_pad;
static D1MouseUiMode g_ui;
static int g_film, g_vehicle, g_sword, g_hooks, g_refuse;
static float g_followed;
void d1_input_get(PadState* out) { *out = g_pad; }
D1MouseUiMode d1_mouse_ui_mode(void) { return g_ui; }
int d1_mouse_film(void) { return g_film; }
int d1_ui_open(void) { return 0; }
int d1_mouse_in_vehicle(void) { return g_vehicle; }
int d1_mouse_in_sword(void) { return g_sword; }
void d1_mouse_vr_angles(float* late, float* ref) { *late = 0; *ref = g_followed; }
int d1_detour(u64 va, const u8* span, u32 len, void (*cb)(u64* regs, float* xmm)) {
    (void)span, (void)cb;
    assert(len >= 5 && (va == 0x9166C7 || va == 0x91D797 || va == 0x91D4A8 || va == 0xBCAF82));
    if (g_refuse) return 0;
    g_hooks++;
    return 1;
}

// The headset: a head at the middle of the room, and one hand
static D1VrHead g_head;
static D1VrHands g_two;
static int g_controllers;
static int the_head(D1VrHead* out) { *out = g_head; return 1; }
static int the_hands(D1VrHands* out) { *out = g_two; return g_controllers; }
static void point(float yaw, float up, float x, float y, float z) {  // the gun's hand; to the left and up positive; OpenXR's axes
    float a = cosf(yaw / 2), b = sinf(yaw / 2), c = cosf(up / 2), d = sinf(up / 2);
    g_two = (D1VrHands){.gun = 1, .kick = 1};
    g_two.hand[1] = (D1VrHand){.aim = {{x, y, z}, {a * d, b * c, -b * d, a * c}}, .placed = 1, .seen = 1};
    g_controllers = 1;
}

// The level: a wall across the game's x, and maybe one close by; the player's eye
static const float k_eye[3] = {100, -50, 20};
static float g_wall, g_near;
static int g_rays;
static void PS4_SYSV_ABI f_eye(u32 unit, float at[4]) { assert(unit == 0x4321 && ((uintptr_t)at & 15) == 0); memcpy(at, k_eye, 12); at[3] = 1; }
static u8 PS4_SYSV_ABI f_ray(const Ray* q, RayHit* h) {
    assert(((uintptr_t)q & 15) == 0 && ((uintptr_t)h & 15) == 0 && q->from[3] == 1 && q->to[3] == 1 && q->one == 1 && q->filter == 0x8A && q->ignore == 0x02FFF07Bu);
    g_rays++;
    float t = 2;
    for (int i = 0; i < 2; i++) {
        float w = i ? g_near : g_wall, k = (w - q->from[0]) / (q->to[0] - q->from[0]);
        if (w && k > 0 && k < t) t = k;
    }
    if (t > 1) return 0;
    for (int i = 0; i < 3; i++) h->at[i] = q->from[i] + (q->to[i] - q->from[i]) * t;
    return 1;
}
static u32 PS4_SYSV_ABI f_entity(u32 player) { assert(player == 0x10000); return 0x777; }
static u32 PS4_SYSV_ABI f_body(u32 entity) { assert(entity == 0x777); return 0x5007B; }

// The players' update's frame
static _Alignas(16) u8 g_frame[0x3000];
static u8 g_player[0x700], g_look[0x300];
static u64 bp(void) { return (u64)(uintptr_t)(g_frame + 0x2800); }
#define ACT(o) (bp() + PU_ACTION + (o))
static void setf(u64 a, float v) { memcpy((void*)a, &v, 4); }
static void setu(u64 a, u32 v) { memcpy((void*)a, &v, 4); }
static void action(float yaw, float up, float ahead, float left) {
    memset(g_frame, 0x5A, sizeof g_frame);
    u64 player = (u64)(uintptr_t)g_player;
    memcpy((void*)(bp() + PU_PLAYER), &player, 8);
    setu((u64)(uintptr_t)g_player + PLAYER_UNIT, 0x4321);
    setu(bp() + PU_HANDLE, 0x10000);
    setu(ACT(ACT_FLAGS), 0x40);
    setf(ACT(ACT_YAW), yaw);
    setf(ACT(ACT_PITCH), -up);
    setf(ACT(ACT_AHEAD), ahead);
    setf(ACT(ACT_LEFT), left);
    setu(ACT(ACT_HELP), 7);
}
static void run(void (*hook)(u64*, float*)) {
    u64 r[16] = {0};
    float x[128];
    r[11] = bp();
    hook(r, x);
}
static int untouched(void) {  // did a hook leave the frame alone?
    static u8 was[sizeof g_frame];
    memcpy(was, g_frame, sizeof was);
    run(on_action);
    return !memcmp(was, g_frame, sizeof was);
}
static float g_body;  // the way the player's body faces
static float draw(void) {  // a pair in stereo: the player is in first person. How far up the gun is seen to point
    D1VrCam c = {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}, 1.2f, 1.0f}, aim;
    float sh[3], m[16] = {0}, ref = 0;
    D1VrLook l;
    d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1, .mouse = g_body - d1_vr_facing(g_body)}, &ref, 0.033f, 0, &l);  // (the mouse turns it at once)
    c.fwd[0] = cosf(g_body); c.fwd[1] = sinf(g_body);
    m[0] = 1 / tanf(0.6f);
    m[5] = m[0] * 16 / 9;
    u32 tag = d1_vr_view(&c, 0, 0, 1, &aim, sh);
    d1_vr_projection(tag, c.fov, m);
    c = (D1VrCam){{0, 0, 0}, {cosf(g_body), sinf(g_body), 0}, {0, 0, 1}, 1.2f, 1.0f};
    assert(d1_vr_view(&c, 0, 0, 1, &aim, sh));
    return asinf(aim.fwd[2]);
}
static void begin(void) {
    memset(&G, 0, sizeof G);
    memset(&K, 0, sizeof K);
    memset(g_look + LOOK_BOOKED, 0, 8);
    memset(&g_pad, 0, sizeof g_pad);
    g_pad.lx = g_pad.ly = g_pad.rx = g_pad.ry = 128;
    g_said[0] = 0;
    g_ui = D1_UI_MODE_NONE;
    g_film = g_vehicle = g_sword = g_refuse = g_hooks = 0;
    g_followed = g_near = 0;
    g_wall = k_eye[0] + 10;
    d1_vr_gun_install();
    game.eye = f_eye; game.ray = f_ray; game.entity = f_entity; game.body = f_body;
    draw();
}
// Where the unit's aim meets a wall, by the game's own sums (0xAB3C0, 0x90C20: x = cos yaw cos pitch, z = -sin pitch)
static void lands(float wall, float at[3]) {
    float yaw = atf(ACT(ACT_YAW)), down = atf(ACT(ACT_PITCH)), d[3] = {cosf(yaw) * cosf(down), sinf(yaw) * cosf(down), -sinf(down)}, k = (wall - k_eye[0]) / d[0];
    assert(yaw >= 0 && yaw < 6.2831855f && k > 0);
    for (int i = 0; i < 3; i++) at[i] = k_eye[i] + d[i] * k;
}
static int near(float a, float b, float by) { return fabsf(a - b) < by; }

// The gun is 20 cm to the right of the eye and 30 below, 40 ahead. The shot has to land where its barrel points, near or far.
static void test_lands_where_it_points(void) {
    static const float far[] = {1.5f, 3, 10, 60};
    for (unsigned n = 0; n < sizeof far / sizeof *far; n++)
        for (int k = 0; k < 9; k++) {
            float yaw = (float)(k % 3 - 1) * 0.5f, up = (float)(k / 3 - 1) * 0.4f, at[3];
            begin();
            g_wall = k_eye[0] + far[n];
            point(yaw, up, 0.2f, -0.3f, -0.4f);
            action(0, 0, 0, 0);
            run(on_action);
            lands(g_wall, at);
            float on = far[n] - 0.4f;  // the barrel's line starts in the hand, 40 cm ahead
            assert(near(at[1], k_eye[1] - 0.2f + on * tanf(yaw), 2e-3f * far[n] + 1e-3f));
            assert(near(at[2], k_eye[2] - 0.3f + on * tanf(up) / cosf(yaw), 2e-3f * far[n] + 1e-3f));
            assert(strstr(g_said, "the gun is in the hand") && G.ms);
        }
    // nothing there: along the barrel, as good as parallel; the look is somewhere else altogether
    begin();
    g_wall = 0;
    g_followed = 0.2f;
    g_body = 1.0f;
    draw();
    point(0.9f, 0.3f, 0.2f, -0.3f, -0.4f);
    action(1.7f, -0.5f, 0, 0);  // (whatever the game has made of its look)
    run(on_action);
    g_body = 0;
    assert(near(atf(ACT(ACT_YAW)), 1.9f, 0.01f) && near(atf(ACT(ACT_PITCH)), -0.3f, 0.01f));
    // pointing back over the shoulder there is still an aim: the barrel's
    begin();
    g_wall = 0;
    point(3.0f, 0, 0.1f, -0.1f, -0.2f);
    action(0, 0, 0, 0);
    run(on_action);
    assert(near(atf(ACT(ACT_YAW)), 3.0f, 0.02f));
    // held out to the right and pointed across at something near: the shot goes there, however far that is off the barrel's direction
    begin();
    g_wall = k_eye[0] + 0.5f;
    point(1.4f, 0, 0.8f, -0.1f, -0.4f);  // from 0.4 ahead and 0.8 right, nearly to the left
    action(0, 0, 0, 0);
    run(on_action);
    float at[3];
    lands(g_wall, at);
    assert(near(at[1], k_eye[1] - 0.8f + 0.1f * tanf(1.4f), 1e-3f) && near(at[2], k_eye[2] - 0.1f, 1e-3f));
    // into the player's own eye: still a number
    begin();
    g_wall = k_eye[0];
    point(3.1415927f, 0, 0, 0, -0.4f);
    action(0, 0, 0, 0);
    run(on_action);
    assert(near(atf(ACT(ACT_YAW)), 3.1415927f, 1e-3f) && near(atf(ACT(ACT_PITCH)), 0, 1e-3f));
}

static void test_walk(void) {
    static const struct { float ahead, left; } push[] = {{1, 0}, {0, 1}, {-0.5f, 0}, {0.6f, -0.6f}, {0, 0}};
    for (unsigned i = 0; i < sizeof push / sizeof *push; i++) {
        begin();
        g_wall = 0;
        point(-0.7f, 0.2f, 0.2f, -0.3f, -0.4f);
        action(i & 1 ? 0.65f : 0.5f, 0, push[i].ahead, push[i].left);  // (also while something has pulled the game's look aside)
        g_followed = 0.5f;
        run(on_action);
        // the way the player goes in the game's world is what the look and the stick say
        float y = atf(ACT(ACT_YAW)), a = atf(ACT(ACT_AHEAD)), l = atf(ACT(ACT_LEFT));
        assert(near(a * cosf(y) - l * sinf(y), push[i].ahead * cosf(0.5f) - push[i].left * sinf(0.5f), 1e-4f));
        assert(near(a * sinf(y) + l * cosf(y), push[i].ahead * sinf(0.5f) + push[i].left * cosf(0.5f), 1e-4f));
        assert(fabsf(a) <= 1 && fabsf(l) <= 1);
    }
    // sprinting: the body faces where the player looks, until the stick is let go or the gun is used
    begin();
    point(-0.7f, 0, 0.2f, -0.3f, -0.4f);
    g_pad.ly = 0;
    g_pad.buttons = D1VP_L3;
    action(0.5f, 0.1f, 1, 0);
    run(on_action);
    assert(atf(ACT(ACT_YAW)) == 0.5f && atf(ACT(ACT_AHEAD)) == 1 && G.ms);
    D1VrPose at;
    float size;
    assert(!d1_vr_mark(&g_two.hand[1].aim, &g_head, &at, &size));  // no mark where no shot would go
    g_pad.buttons = 0;
    action(0.5f, 0.1f, 1, 0);
    run(on_action);
    assert(atf(ACT(ACT_YAW)) == 0.5f);
    g_pad.r2 = 255;
    action(0.5f, 0.1f, 1, 0);
    run(on_action);
    assert(atf(ACT(ACT_YAW)) != 0.5f && d1_vr_mark(&g_two.hand[1].aim, &g_head, &at, &size));
    g_pad.r2 = 0;
    action(0.5f, 0.1f, 1, 0);
    run(on_action);
    assert(atf(ACT(ACT_YAW)) != 0.5f);  // it takes a new press
}

// The game's look update as far as kicks go: what it would turn the look by (up, left) in this tick is in g_turned
static float g_turned[2];
static int g_second;
static void kick_tick(float right, float down) {
    memset(g_frame, 0, sizeof g_frame);
    setf(bp() + LU_KICK, right);
    setf(bp() + LU_KICK + 4, down);
    setu(bp() + LU_LOCAL, (u32)g_second);
    run(on_kick);
    g_turned[0] = -atf(bp() + LU_KICK + 4);
    g_turned[1] = -atf(bp() + LU_KICK);
}
static float* booked(void) { return (float*)(void*)(g_look + 0xF0); }  // down, right
static void kicks(float up, float left, float hit_up, float hit_left) {  // by a shot, by a hit
    booked()[0] -= up;
    booked()[1] -= left * 0.5f;
    kick_tick(-left - hit_left, -up - hit_up);
}
static void recovers(float keep, float nod) {  // the game takes all but a part of what it has booked back; then the player's own pull
    float down = booked()[0], right = booked()[1];
    booked()[0] *= keep;
    booked()[1] *= keep;
    kick_tick(-right * (1 - keep), -down * (1 - keep));
    d1_vr_kick_keep((u64)(uintptr_t)g_look + 0x20);
    if (fabsf(booked()[0]) > 1e-4f && nod > 0) booked()[0] = booked()[1] = 0;  // (0x91C6E1: pulled against, there is less to take back)
}
static void test_walls_and_kick(void) {
    begin();
    g_near = k_eye[0] + 0.3f;  // the gun is stuck through a wall 30 cm away: the shot doesn't start behind it
    g_wall = k_eye[0] + 10;
    point(0, 0, 0.2f, -0.3f, -0.4f);
    action(0, 0, 0, 0);
    run(on_action);
    assert(G.muzzle[0] < 0.3f && G.muzzle[0] > 0.2f);
    float at[3], level, across, raised;
    begin();
    point(0, 0, 0.2f, -0.3f, -0.4f);
    action(0, 0, 0, 0);
    run(on_action);
    lands(g_wall, at);
    level = at[2];
    across = at[1];
    // Kicks: the game's own way with them (0x91B500), 0.1 up and 0.06 to the left by a shot, and 0.04 to the right by being hit
    kicks(0.1f, 0.06f, 0, -0.04f);
    action(0, 0, 0, 0);
    run(on_action);
    lands(g_wall, at);
    raised = at[2];
    assert(near(raised - level, 9.3f * tanf(0.1f), 0.05f) && near(at[1] - across, 9.3f * tanf(0.02f), 0.05f));
    assert(g_turned[0] == 0 && g_turned[1] == 0);  // none of it for the look
    g_two.kick = 0.5f;  // held in both hands
    action(0, 0, 0, 0);
    run(on_action);
    lands(g_wall, at);
    assert(near(at[2] - level, 9.3f * tanf(0.05f), 0.05f));
    float seen = 0;
    for (int i = 0; i < 30; i++) {  // the picture shows as much of it, evenly
        struct timespec rest = {0, 5000000};
        nanosleep(&rest, NULL);
        action(0, 0, 0, 0);
        run(on_action);
        seen = draw();
    }
    assert(near(seen, (K.booked[0] + K.rest[0]) * 0.5f, 0.006f) && seen < 0.045f && seen > 0.015f);  // (and it fades meanwhile)
    lands(g_wall, at);
    g_two.kick = 1;
    // it goes back with the game's own part, all of it, while the player nods the other way
    float before = hypotf(at[2] - level, at[1] - across);
    for (int i = 0; i < 12; i++) {
        recovers(0.7f, 0.02f);
        action(0, 0, 0, 0);
        run(on_action);
        lands(g_wall, at);
        float is = hypotf(at[2] - level, at[1] - across);
        assert(i == 0 || is < before);
        before = is;
    }
    assert(before < 0.02f && g_turned[0] == 0 && g_turned[1] == 0);
    // a hit alone: the game would never take it back
    booked()[0] = booked()[1] = 0;
    kicks(0, 0, 0.05f, 0.05f);
    action(0, 0, 0, 0); run(on_action); lands(g_wall, at);
    assert(near(at[2] - level, 9.3f * tanf(0.05f), 0.05f) && near(at[1] - across, 9.3f * tanf(0.05f), 0.05f));
    for (int i = 0; i < 40; i++) {
        struct timespec rest = {0, 15000000};
        nanosleep(&rest, NULL);
        draw();
        recovers(1, 0);
        action(0, 0, 0, 0); run(on_action);
    }
    lands(g_wall, at);
    assert(near(at[2], level, 0.02f) && near(at[1], across, 0.02f));
    // the head aims: its shots are kicked, too. And where the game shows the world itself, its kicks are its own
    g_controllers = 0;
    kicks(0.1f, 0.06f, 0, 0);
    action(0.3f, 0.2f, 0, 0);
    run(on_action);
    assert(near(atf(ACT(ACT_YAW)), 0.36f, 1e-3f) && near(atf(ACT(ACT_PITCH)), -0.3f, 1e-3f));
    for (int how = 0; how < 3; how++) {
        g_vehicle = how == 0; g_ui = how == 1 ? D1_UI_MODE_CURSOR : D1_UI_MODE_NONE; g_second = how == 2;
        kicks(0.1f, 0.06f, 0, 0);
        assert(g_turned[0] == 0.1f && g_turned[1] == 0.06f && !d1_vr_kick_keep((u64)(uintptr_t)g_look + 0x20) == (how != 2));
    }
    g_vehicle = g_second = 0;
}

static void test_the_head_aims(void) {
    begin();
    point(0.5f, 0, 0.2f, -0.3f, -0.4f);
    action(0, 0, 1, 0);
    assert(!untouched());  // else the rest says nothing
    action(0, 0, 1, 0); g_controllers = 0;                               assert(untouched() && !G.ms);
    begin(); point(0.5f, 0, 0, 0, 0); g_two.hand[1].placed = 0;          action(0, 0, 1, 0); assert(untouched());
    begin(); point(0.5f, 0, 0, 0, 0); g_ui = D1_UI_MODE_CURSOR;          action(0, 0, 1, 0); assert(untouched());
    begin(); point(0.5f, 0, 0, 0, 0); g_ui = D1_UI_MODE_PROMPT;          action(0, 0, 1, 0); assert(!untouched());  // "Super charged" stays up for minutes
    begin(); point(0.5f, 0, 0, 0, 0); g_ui = D1_UI_MODE_PROMPT; g_film = 1; action(0, 0, 1, 0); assert(untouched());
    begin(); point(0.5f, 0, 0, 0, 0); g_vehicle = 1;                     action(0, 0, 1, 0); assert(untouched());
    begin(); point(0.5f, 0, 0, 0, 0); g_sword = 1;                       action(0, 0, 1, 0); assert(untouched());
    begin(); point(0.5f, 0, 0, 0, 0); action(0, 0, 1, 0); setu(ACT(ACT_FLAGS), ACT_NO_AIM); assert(untouched());
    begin(); point(0.5f, 0, 0, 0, 0); action(0, 0, 1, 0);
    setu((u64)(uintptr_t)g_player + PLAYER_UNIT, 0x4322);                assert(untouched());  // somebody else's body
    setu((u64)(uintptr_t)g_player + PLAYER_UNIT, 0xFFFFFFFFu);
    setu((u64)(uintptr_t)g_look + LOOK_UNIT, 0xFFFFFFFFu);               assert(untouched());  // nobody has one
    setu((u64)(uintptr_t)g_look + LOOK_UNIT, 0x4321);
}

static void test_help_and_shots(void) {
    env("D1_VR_SHOT", "gun");
    begin();
    assert(g_hooks == 4 && strstr(g_said, "shots start at the gun, aim help by the gun"));
    point(0.5f, 0, 0.2f, -0.3f, -0.4f);
    action(0, 0, 0, 0);
    run(on_action);
    assert(at32(ACT(ACT_HELP)) == 7);
    float aim[3] = {G.dir[0], G.dir[1], G.dir[2]}, got[4];
    memset(g_frame, 0, sizeof g_frame);
    run(on_aim_help);
    memcpy(got, (void*)(bp() + LU_AIM), 16);
    assert(!memcmp(got, aim, 12) && got[3] == 0);
    memset(g_frame, 0, sizeof g_frame);
    setu(bp() + LU_LOCAL, 1);  // a second player on this console
    run(on_aim_help);
    assert(atf(bp() + LU_AIM) == 0);
    setu(bp() + SH_UNIT, 0x4321);
    run(on_shot);
    memcpy(got, (void*)(bp() + SH_START), 12);
    assert(near(got[0], k_eye[0] + 0.4f + 0.3f * cosf(0.5f), 1e-3f) && near(got[1], k_eye[1] - 0.2f + 0.3f * sinf(0.5f), 1e-3f) && near(got[2], k_eye[2] - 0.3f, 1e-3f));
    setf(bp() + SH_START, 5);
    setu(bp() + SH_UNIT, 0x4322);  // an enemy's shot
    run(on_shot);
    assert(atf(bp() + SH_START) == 5);
    setu(bp() + SH_UNIT, 0x4321);
    G.ms -= 300;  // the hand hasn't aimed for a while
    run(on_shot);
    run(on_aim_help);
    assert(atf(bp() + SH_START) == 5 && atf(bp() + LU_AIM) == 0);

    env("D1_VR_SHOT", "");
    env("D1_VR_AIM_HELP", "0");
    begin();
    assert(g_hooks == 3 && strstr(g_said, "shots start at the eye, aim help off"));
    point(0.5f, 0, 0.2f, -0.3f, -0.4f);
    action(0, 0, 0, 0);
    run(on_action);
    assert(at32(ACT(ACT_HELP)) == 5);
    env("D1_VR_AIM_HELP", "");
    env("D1_VR_AIM", "head");
    begin();
    assert(g_hooks == 2 && strstr(g_said, "aimed with the head"));
    env("D1_VR_AIM", "");
    g_refuse = 1;
    g_said[0] = 0;
    d1_vr_gun_install();
    assert(strstr(g_said, "isn't the game's code"));
}

int main(void) {
    g_eb = calloc(1, 0x2800000);
    assert(g_eb);
    u64 look = (u64)(uintptr_t)g_look;
    memcpy(g_eb + VA_LOOK_STATE, &look, 8);
    setu(look + LOOK_UNIT, 0x4321);
    for (int e = 0; e < 2; e++) {
        g_head.eye[e] = (D1VrPose){{e ? 0.032f : -0.032f, 0, 0}, {0, 0, 0, 1}};
        g_head.tan[e][0] = g_head.tan[e][3] = -1;
        g_head.tan[e][1] = g_head.tan[e][2] = 1;
    }
    env("D1_VR", "2");
    d1_vr_ready(0);
    d1_vr_source(the_head);
    d1_vr_hand_source(the_hands);
    test_lands_where_it_points();
    test_walk();
    test_walls_and_kick();
    test_the_head_aims();
    test_help_and_shots();
    puts("vr_gun_test: ok");
    return 0;
}

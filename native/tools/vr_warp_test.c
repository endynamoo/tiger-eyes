// SPDX-License-Identifier: GPL-2.0-or-later
// What makes a picture swim in a headset, measured: a made-up game (30 ticks a second, frames at the headset's rate) runs
// the real look pass, camera blend and eye camera, and every frame is compared with where the player really looks.
// A picture that is right never turns or slides by anything but the player's own head, the stick and the walk.
#include <time.h>
static double g_time = 100.0;  // seconds: the test's clock, for all of the code under test
static int test_clock(struct timespec* ts) {
    ts->tv_sec = (time_t)g_time;
    ts->tv_nsec = (long)((g_time - (double)(time_t)g_time) * 1e9);
    return 0;
}
#undef clock_gettime
#define clock_gettime(id, ts) test_clock(ts)
#include "../src/d1vr.c"
#include "../src/d1interp.c"
#include "../src/d1mouse.c"

// The body under the headset has tests of its own (body_test.c)
int d1_body_on(void) { return 0; }
void d1_body_view(u64 packet, u32 tag, const float cam[3]) { (void)packet, (void)tag, (void)cam; }
int d1_body_mine(u64 packet, u64 acc, u64 rec) { (void)packet, (void)acc, (void)rec; return 0; }
void d1_body_third(u64 packet, u64 acc, u64 rec, const BodyXf* first, const BodyXf* first_nodes) { (void)packet, (void)acc, (void)rec, (void)first, (void)first_nodes; }
void d1_body_first(u64 packet, u64 rec) { (void)packet, (void)rec; }
void d1_body_gun_third(u64 packet, u64 acc, u64 rec, const BodyXf* first, const BodyXf* first_nodes) { (void)packet, (void)acc, (void)rec, (void)first, (void)first_nodes; }
void d1_body_gun_first(u64 packet, u64 rec) { (void)packet, (void)rec; }
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <sys/mman.h>

D1Settings g_set = {.mouse = 1, .look_sens = 1, .ads_mult = 1};
int d1_mem_valid(u64 addr, u64 len) { return addr && len; }
void d1_kbm_get(D1KbmGameplayState* out) { memset(out, 0, sizeof *out); }
void d1_log(const char* fmt, ...) { (void)fmt; }
Module* d1_module_by_addr(u64 a) { (void)a; return NULL; }
int d1_flip_immediate(void) { return 1; }
int d1_tele_tick(void) { return 0; }
void d1_tele_note_tick_hook(void) {}
void d1_detour_track_code(u64 addr, u32 n) { (void)addr, (void)n; }
u8* d1_near_alloc(u64 near, u32 n) { (void)near, (void)n; return NULL; }
int d1_rate_current(void) { return 0; }
int d1_render_cap(void) { return 0; }
int d1_ui_open(void) { return 0; }
static int g_stick_x = 128;
void d1_input_get(PadState* out) { memset(out, 0, sizeof *out); out->lx = out->ly = out->ry = 128; out->rx = (u8)g_stick_x; }

static const double k_tick = 1.0 / 30.0;
static double g_frame = 1.0 / 90.0, g_uneven;  // a frame's time, and how much of it comes and goes
static const float k_rate = 2.5f;  // the engine's look rate, whatever it is: the look pass divides by it
static u8 g_cam_mem[CAM_VIS_OFF + CAM_VIS_LEN];
static struct { float yaw, pitch, pos[3]; } g_game;
static u32 g_ticks;
static double g_next_tick;

typedef void (*HeadAt)(double t, float* yaw, float* pitch, float pos[3]);
static HeadAt g_head_at;
static int set_env(const char* name, const char* value) {
#ifdef _WIN32
    return _putenv_s(name, value);
#else
    return setenv(name, value, 1);
#endif
}
static int headset_now(D1VrHead* out) {  // the pose for the moment a frame is seen: a frame from now
    float y, p, pos[3], q[4];
    g_head_at(g_time, &y, &p, pos);
    float qy[4] = {0, sinf(y / 2), 0, cosf(y / 2)}, qp[4] = {sinf(p / 2), 0, 0, cosf(p / 2)};
    q[0] = qy[3] * qp[0]; q[1] = qy[1] * qp[3]; q[2] = -qy[1] * qp[0]; q[3] = qy[3] * qp[3];
    for (int e = 0; e < 2; e++) {
        float side[3] = {e ? 0.032f : -0.032f, 0, 0}, off[3];
        turn(q, side, off);
        memcpy(out->eye[e].q, q, 16);
        for (int i = 0; i < 3; i++) out->eye[e].pos[i] = pos[i] + off[i];
        memcpy(out->tan[e], e ? (float[4]){-0.839f, 1.376f, 0.966f, -1.28f} : (float[4]){-1.376f, 0.839f, 0.966f, -1.28f}, 16);
    }
    return 1;
}

// A gun held out to the right of where the player looks
static int g_armed;
static const float k_hand_yaw = -0.4f;
static int hands_now(D1VrHands* out) {
    memset(out, 0, sizeof *out);
    out->gun = 1;
    out->hand[1].placed = g_armed;
    out->hand[1].aim = (D1VrPose){{0.2f, -0.3f, -0.3f}, {0, sinf(k_hand_yaw / 2), 0, cosf(k_hand_yaw / 2)}};
    return g_armed;
}
static float g_barrel;  // the way the last tick's shots go, as a yaw in the game

static void write_camera(void) {
    float cy = cosf(g_game.yaw), sy = sinf(g_game.yaw), cp = cosf(g_game.pitch), sp = sinf(g_game.pitch), fov = 1.2f, fp = 0.9f;
    memcpy(g_cam_mem + CAM_POS, g_game.pos, 12);
    memcpy(g_cam_mem + CAM_FWD, (float[3]){cy * cp, sy * cp, sp}, 12);
    memcpy(g_cam_mem + CAM_UP, (float[3]){-cy * sp, -sy * sp, cp}, 12);
    memcpy(g_cam_mem + CAM_FOV, &fov, 4);
    memcpy(g_cam_mem + CAM_FP_FOV, &fp, 4);
}
// One tick: the look pass on made-up input records, what the engine makes of it, and the camera after it
static void tick(void) {
    static u64 frame[0x100];
    u8* rbp = (u8*)(frame + 0xF0);
    float dt = (float)k_tick, rates[2] = {k_rate, k_rate}, axes[6];
    memcpy(rbp - 0x2DC, &dt, 4);
    memcpy(rbp - 0x228, rates, 8);
    u8* rec = (u8*)(EB + VA_PLAYER0_INPUT);
    memset(rec + 0x2C8, 0, 24);
    u64 r[16] = {[3] = EB + VA_PLAYER0_INPUT, [11] = (u64)rbp};
    on_look(r, NULL);
    memcpy(axes, rec + 0x2C8, sizeof axes);
    g_game.yaw = wrap(g_game.yaw + axes[0] * rates[0]);
    g_game.pitch -= axes[2] * rates[1];
    on_restore_look(r, NULL);
    // the players' update comes right after the look pass (the game's list of steps, 0x1944380), and asks for the barrel (d1vrgun.c)
    D1VrBarrel gun;
    if (g_armed && d1_vr_barrel(wrap(g_game.yaw - g_vr_ref), 0, &gun)) g_barrel = atan2f(gun.dir[1], gun.dir[0]);
    write_camera();
    g_ticks++;
    queue_dir_run(1, 0, g_ticks);
}
// One frame: the ticks that are due, then the view. The pair the eye was drawn with, or NULL.
static const Pair* frame(void) {
    static u8 rec[0x38];
    rec[REC_LAST] = 1;
    static unsigned n;
    g_time += g_frame * (1 + g_uneven * ((double)((++n * 7u) % 11u) / 5.0 - 1.0));
    while (g_time >= g_next_tick) { tick(); g_next_tick += k_tick; }
    float alpha = (float)(1.0 - (g_next_tick - g_time) / k_tick);
    FpFrame fp = {0};
    CamPose live, seen;
    read_cam((u64)g_cam_mem, &live);
    seen = live;
    tl_serve = tl_have_late = 0;
    memset(&tl_vr, 0, sizeof tl_vr);
    V.right_next = 0;
    camera_update((u64)g_cam_mem, rec, g_ticks, alpha, &fp);
    tl_out[0] = (u64)seen.pos; tl_out[1] = (u64)seen.fwd; tl_out[2] = (u64)seen.up;
    on_getter_after();
    on_fov_after(&seen.fov);
    float* m = (float*)(EB + VA_MAIN_VIEW + VIEW_PROJECTION);
    memset(m, 0, 64);
    m[0] = 1 / tanf(seen.fov / 2);
    m[5] = m[0] * 2688 / 2880;
    stereo_view_built();
    tl_serve = tl_have_late = 0;
    return tl_vr.tag ? &V.pair[V.id % PAIRS] : NULL;
}
static void start(HeadAt head) {
    memset(&V, 0, sizeof V);
    memset(&g_game, 0, sizeof g_game);
    g_have_look = g_vr_have_ref = g_cam_have = g_snapped = 0;
    g_vr_ref = g_in_flight_yaw = g_in_flight_pitch = 0;
    g_stick_x = 128;
    g_head_at = head;
    g_game.yaw = 1.0f;
    g_game.pos[2] = 1.7f;
    g_next_tick = g_time + k_tick * 0.5;
    write_camera();
    for (int i = 0; i < 60; i++) frame();
}
static float deg(float r) { return r * 57.29578f; }

static double g_t0;
static void look_around(double t, float* y, float* p, float pos[3]) {
    double s = t - g_t0;
    *y = (float)(1.2 * sin(s * 2.1));  // up to 144 degrees a second
    *p = (float)(0.5 * sin(s * 1.3));
    pos[0] = pos[1] = pos[2] = 0;
}
static void still(double t, float* y, float* p, float pos[3]) { (void)t; *y = 0.3f; *p = 0.1f; pos[0] = pos[1] = pos[2] = 0; }
// put on away from where the play space began, then swaying 10 cm either way
static void sway(double t, float* y, float* p, float pos[3]) {
    *y = *p = 0;
    pos[0] = 0.8f + 0.1f * (float)sin((t - g_t0) * 2.0); pos[1] = 0.6f; pos[2] = 0.5f;
}

// Looking around: the body must not turn
static float body_moved_by_head(void) {
    g_t0 = g_time;
    start(look_around);
    float worst = 0, base = 0;
    for (int f = 0; f < 900; f++) {
        const Pair* p = frame();
        assert(p);
        if (!f) base = p->base;
        worst = fmaxf(worst, fabsf(wrap(p->base - base)));
    }
    return deg(worst);
}
// A window over the game, open for a while as the player goes on looking around. How far the world turned with the head, or
// -1: the picture went to the flat screen
static float window_open(D1MouseUiMode mode, int film) {
    g_t0 = g_time;
    start(look_around);
    u8* player = (u8*)(EB + VA_VIDEO_PLAYER);
    const u32 none = 0x811c9dc5u, some = 7;
    float worst = 0, base = 0;
    for (int f = 0; f < 700; f++) {
        int open = f >= 200 && f < 500;
        g_cui_ok = 1;
        __atomic_store_n(&g_cui_ms, now_ms(), __ATOMIC_RELAXED);
        atomic_store(&g_cui_ui_mode, open ? mode : D1_UI_MODE_NONE);
        memcpy(player, open && film ? &some : &none, 4);
        player[0x648] = 1;
        const Pair* p = frame();
        if (!p) { g_cui_ok = 0; return -1; }
        if (!f) base = p->base;
        worst = fmaxf(worst, fabsf(wrap(p->base - base)));
    }
    g_cui_ok = 0;
    return deg(worst);
}
// Turning with the stick: the slowest and the fastest the picture turns from one frame to the next, once it runs evenly
static void stick_speeds(float* least, float* most, float* behind) {
    start(still);
    g_stick_x = 255;
    const Pair* p = frame();
    for (int f = 0; f < 30; f++) p = frame();
    float last = p->base;
    double then = g_time;
    *least = 1e9f, *most = 0;
    for (int f = 0; f < 720; f++) {
        p = frame();
        float d = fabsf(deg(wrap(p->base - last))) / (float)(g_time - then);
        last = p->base;
        then = g_time;
        *least = fminf(*least, d);
        *most = fmaxf(*most, d);
    }
    g_stick_x = 128;
    for (int f = 0; f < 12; f++) p = frame();
    float aim = wrap(g_game.yaw - g_vr_ref);  // where the simulation has the body: the picture must end there
    *behind = fabsf(deg(wrap(p->base - aim)));
}
// A shot while the stick turns: how far beside the barrel in the next picture it goes, at worst
static float shot_beside(void) {
    start(still);
    g_armed = 1;
    g_stick_x = 255;
    for (int f = 0; f < 30; f++) frame();
    float worst = 0;
    u32 ticks = g_ticks;
    for (int f = 0; f < 720; f++) {
        const Pair* p = frame();
        if (g_ticks != ticks) worst = fmaxf(worst, fabsf(wrap(g_barrel - k_hand_yaw - p->base)));
        ticks = g_ticks;
    }
    g_armed = 0;
    return deg(worst);
}
// Turning in steps: how many pictures the turn was spread over, and the most it was off otherwise
static int snap_pictures(float* turned, float* off) {
    set_env("D1_VR_SNAP", "30");
    start(still);
    const Pair* p = frame();
    float last = p->base, from = last;
    int steps = 0;
    *off = 0;
    g_stick_x = 255;
    for (int f = 0; f < 200; f++) {
        if (f == 20) g_stick_x = 128;
        p = frame();
        float d = deg(wrap(p->base - last));
        last = p->base;
        if (fabsf(d) > 1) steps++;
        else *off = fmaxf(*off, fabsf(d));
    }
    *turned = deg(wrap(last - from));
    set_env("D1_VR_SNAP", "");
    return steps;
}
// Swaying: how much of the head's 20 cm the picture's eye makes
static float sway_seen(void) {
    g_t0 = g_time;
    start(sway);
    float lo = 1e9f, hi = -1e9f;
    for (int f = 0; f < 600; f++) {
        const Pair* p = frame();
        float across = p->lean[0] * -sinf(p->base) + p->lean[1] * cosf(p->base);  // to the player's left
        lo = fminf(lo, across);
        hi = fmaxf(hi, across);
    }
    return hi - lo;
}

static int g_measure;
static void run(void) {
    int measure = g_measure;
    float moved = body_moved_by_head();
    printf("looking around at up to 144 deg/s: the world turned with the head by %.3f deg\n", moved);
    assert(measure || moved < 0.05f);
    float tutorial = window_open(D1_UI_MODE_PROMPT, 0), film = window_open(D1_UI_MODE_PROMPT, 1), menu = window_open(D1_UI_MODE_CURSOR, 0);
    printf("a tutorial's window over the game: %s, the world turned with the head by %.3f deg; a film: %s; a menu: %s\n", tutorial < 0 ? "flat" : "stereo",
           tutorial, film < 0 ? "flat" : "stereo", menu < 0 ? "flat" : "stereo");
    assert(measure || (tutorial >= 0 && tutorial < 0.05f && film < 0 && menu < 0));
    static const struct { double fps, uneven; float least, most; } runs[] = {{90, 0, 115, 125}, {120, 0, 115, 125}, {72, 0, 80, 160}, {80, 0.3, 80, 160}};
    for (unsigned i = 0; i < sizeof runs / sizeof *runs; i++) {
        float least, most, behind, turned, off;
        g_frame = 1 / runs[i].fps;
        g_uneven = runs[i].uneven;
        stick_speeds(&least, &most, &behind);
        printf("stick held at 120 deg/s, %.0f frames/s, frame times +-%.0f%%: the picture turns at %.0f to %.0f deg/s, %.3f deg off after letting go\n",
               runs[i].fps, runs[i].uneven * 100, least, most, behind);
        assert(measure || (least > runs[i].least && most < runs[i].most && behind < 0.05f));
        int steps = snap_pictures(&turned, &off);
        printf("  in steps of 30 deg: %.3f deg in %d picture%s, %.3f deg off otherwise", turned, steps, steps == 1 ? "" : "s", off);
        assert(measure || (steps == 1 && fabsf(turned + 30) < 0.05f && off < 0.05f));
        float beside = shot_beside();
        printf("; a shot goes at most %.1f deg beside the barrel seen\n", beside);
        assert(measure || beside < 0.05f);
    }
    g_frame = 1 / 90.0;
    g_uneven = 0;
    float seen = sway_seen();
    printf("swaying 20 cm, a metre from where the play space began: the picture's eye moved %.1f cm\n", seen * 100);
    assert(measure || fabsf(seen - 0.2f) < 0.005f);
}

int main(int argc, char** argv) {
    (void)argv;
    g_measure = argc > 1;  // any argument: print the numbers and judge nothing
    // the game's data these functions read: from its main view to its film player
    u64 from = (EB + VA_MAIN_VIEW) & ~0xFFFFull, to = EB + VA_VIDEO_PLAYER + 0x1000;
    if (mmap((void*)from, to - from, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void*)from) {
        printf("vr_warp_test: SKIPPED, the game's addresses are taken in this process\n");
        return 0;
    }
    set_env("D1_VR", "2");
    g_native_look_ok = g_phase2_fp_ok = g_late_latch_on = 1;
    d1_vr_source(headset_now);
    d1_vr_ready(1);

    d1_vr_hand_source(hands_now);
    puts("the eyes in turn:");
    run();
    set_env("D1_VR", "3");
    d1_vr_both_eyes(1, "");
    assert(d1_vr_both());
    puts("both eyes in one frame:");
    run();
    if (!g_measure) printf("vr_warp_test: ok\n");
    return 0;
}

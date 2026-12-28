// SPDX-License-Identifier: GPL-2.0-or-later
// The weapon logic between controllers, game and picture (src/d1vrcarry.c, with the real src/d1carry.c), with made-up hands and a stand-in
// for the game: no headset, controller or game needed. tools/carry_test.c has the logic itself.
#include "../src/d1.h"
#include <time.h>
static long g_ms = 5000;  // the test's own clock
static int test_clock(clockid_t id, struct timespec* t) { (void)id; t->tv_sec = g_ms / 1000; t->tv_nsec = g_ms % 1000 * 1000000; return 0; }
#undef clock_gettime
#define clock_gettime test_clock
#include "../src/d1vrcarry.c"
#undef clock_gettime
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>

static char g_said[65536];
void d1_log(const char* fmt, ...) {
    size_t n = strlen(g_said);
    if (n > sizeof g_said - 4096) n = 0;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_said + n, sizeof g_said - n, fmt, ap);
    va_end(ap);
}
static int said(const char* s) { return strstr(g_said, s) != NULL; }
static void env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

// The runner's other parts, and the game
const char* g_userdir;
static D1MouseUiMode g_ui;
static int g_film, g_panel, g_world, g_vehicle, g_sword, g_wanted = 1, g_asked_null;
static D1CarryGame g_game;
static u32 g_asks;
static int g_hold;
D1MouseUiMode d1_mouse_ui_mode(void) { return g_ui; }
int d1_mouse_film(void) { return g_film; }
int d1_ui_open(void) { return g_panel; }
int d1_mouse_in_vehicle(void) { return g_vehicle; }
int d1_mouse_in_sword(void) { return g_sword; }
int d1_vr_wanted(void) { return g_wanted; }
int d1_vr_on(void) { return g_wanted; }
int d1_vr_first_person(void) { return g_world; }
int d1_carry_game(D1CarryGame* out) { *out = g_game; return g_game.known; }
void d1_carry_game_ask(const D1CarryOut* o) {
    g_asked_null = !o;
    g_asks |= o ? o->ask : 0;
    g_hold = o && o->hold_reload;
}
void d1_vr_between(const D1VrPose* a, const D1VrPose* b, float t, D1VrPose* out) {  // (as d1vr.c's)
    float d = 0, len = 0, q[4];
    for (int i = 0; i < 4; i++) d += a->q[i] * b->q[i];
    for (int i = 0; i < 4; i++) { q[i] = a->q[i] + ((d < 0 ? -b->q[i] : b->q[i]) - a->q[i]) * t; len += q[i] * q[i]; }
    for (int i = 0; i < 3; i++) out->pos[i] = a->pos[i] + (b->pos[i] - a->pos[i]) * t;
    for (int i = 0; i < 4; i++) out->q[i] = q[i] / sqrtf(len);
}
float d1_vr_env(const char* name, float def, float lo, float hi) {
    const char* e = getenv(name);
    float v = e && *e ? strtof(e, NULL) : def;
    return v >= lo && v <= hi ? v : def;
}

// The player: 1.75 m, the eyes at the room's middle, facing -z. Places in cm from the neck: right, up, ahead (tools/carry_play.h).
#define AIMING 14, -27, 34
#define AT_REST -14, -30, 28
#define FORE_END 14, -25, 64
#define OVER_SHOULDER 15, 14, -4
#define MAG_AT_HIP -24, -42, 8
#define DEG 0.01745329252f
static D1VrHead g_head;
static D1VrHands g_h[2];
static u8 g_on[2] = {1, 1};
static float g_l1, g_r1, g_l2, g_r2;
static D1VrCarried g_got;
static s64 g_time;
static float g_moves;  // the gun hand's way to the right in a frame, m
static void tilt(float down, float q[4]) { q[0] = sinf(-down / 2 * DEG); q[1] = q[2] = 0; q[3] = cosf(-down / 2 * DEG); }
static void hand(int h, float right, float up, float ahead) {
    D1VrHand* a = &g_h[0].hand[h];
    a->placed = a->seen = 1;
    a->grip = (D1VrPose){{right / 100, (up - 14.7f) / 100, (10.5f - ahead) / 100}, {0, 0, 0, 1}};
    tilt(-60, a->grip.q);
    a->aim = (D1VrPose){{a->grip.pos[0], a->grip.pos[1] + 0.02f, a->grip.pos[2] - 0.05f}, {0, 0, 0, 1}};
}
static void look_down(float degrees) {
    for (int e = 0; e < 2; e++) {
        // the neck stays where it is: the eyes are 14.7 up and 10.5 ahead of it
        float c = cosf(degrees * DEG), s = sinf(degrees * DEG);
        g_head.eye[e] = (D1VrPose){{e ? 0.032f : -0.032f, (14.7f * c - 10.5f * s) / 100 - 0.147f, 0.105f - (10.5f * c + 14.7f * s) / 100}, {0, 0, 0, 1}};
        tilt(degrees, g_head.eye[e].q);
    }
}
static void frame(void) {
    g_ms += 11;
    g_time += 11111111;
    g_h[0].hand[1].grip.pos[0] += g_moves;
    g_h[0].hand[1].aim.pos[0] += g_moves;
    g_h[0].gun = 1;
    g_h[0].kick = 1;
    g_h[0].time = g_time;
    D1VrHands two[2] = {g_h[0], g_h[0]};
    two[1].time += 11111111;
    two[1].hand[1].grip.pos[0] += g_moves;
    two[1].hand[1].aim.pos[0] += g_moves;
    g_l1 = two[0].hand[0].squeeze; g_l2 = two[0].hand[0].trigger;
    g_r1 = two[0].hand[1].squeeze; g_r2 = two[0].hand[1].trigger;
    d1_vr_carry_frame(&g_head, two, g_on, &g_l1, &g_r1, &g_l2, &g_r2, &g_got);
    g_h[1] = two[1];
    g_h[0].gun = two[0].gun;
    g_h[0].kick = two[0].kick;
}
static void frames(int ms) { for (int t = 0; t < ms; t += 11) frame(); }
static void go(int h, float right, float up, float ahead, int ms) {  // evenly, as hands do about that fast
    D1VrHand* a = &g_h[0].hand[h];
    float from[3] = {a->grip.pos[0] * 100, a->grip.pos[1] * 100 + 14.7f, 10.5f - a->grip.pos[2] * 100}, squeeze = a->squeeze, trigger = a->trigger;
    for (int t = 11; t < ms; t += 11) {
        float k = (float)t / (float)ms;
        hand(h, from[0] + (right - from[0]) * k, from[1] + (up - from[1]) * k, from[2] + (ahead - from[2]) * k);
        a->squeeze = squeeze, a->trigger = trigger;
        frame();
    }
    hand(h, right, up, ahead);
    a->squeeze = squeeze, a->trigger = trigger;
    frame();
}
static void fresh(void) {
    g_said[0] = 0;
    g_ui = D1_UI_MODE_NONE;
    g_film = g_panel = g_vehicle = g_sword = 0;
    g_world = g_wanted = 1;
    g_on[0] = g_on[1] = 1;
    g_moves = 0;
    g_asks = 0;
    memset(g_h, 0, sizeof g_h);
    look_down(0);
    hand(0, AT_REST);
    hand(1, AIMING);
    g_game = (D1CarryGame){.known = 1, .slot = 0, .next = 0, .has = {1, 1, 1, 0}, .weapon = 0x100, .kind = D1C_UNKNOWN, .mag = 20, .size = 30, .reserve = 100, .per_load = 30, .load_s = 2, .holds = 1, .direct = 1};
    d1_vr_carry_start(0);
    frames(500);
}

static void test_two_hands(void) {
    fresh();
    assert(said("holsters on, reloads on, two hands on, sights on; a player of 175 cm"));
    // away from the gun a squeeze is the game's
    g_h[0].hand[0].squeeze = 1;
    frame();
    assert(g_l1 == 1 && !g_r1);
    g_h[0].hand[0].squeeze = 0;
    frames(100);
    // at the fore-end it holds the gun: no grenade, and with the gun hand's grip no super either
    go(0, FORE_END, 300);
    g_h[0].hand[0].squeeze = 0.8f;
    for (int i = 0; i < 90; i++) { frame(); assert(!g_l1); }
    assert(C.out.two && said("left hand: two hands (primary, "));
    // for whoever draws the player's arms: who holds what, and the hand lies on the gun
    assert(g_h[1].hand[0].holds == D1VR_GUN_TOO && g_h[1].hand[1].holds == D1VR_GUN);
    for (int i = 0; i < 3; i++) assert(fabsf(g_h[1].hand[0].shown.pos[i] - C.out.hand[0].pos[i]) < 1e-4f && fabsf(g_h[1].hand[0].shown.pos[i] - g_h[1].hand[0].grip.pos[i]) < 0.08f);
    go(0, 14, -25, 90, 200);  // slid past the end of it: drawn at the end
    frames(200);
    assert(C.out.two && g_h[1].hand[0].shown.pos[2] - g_h[1].hand[0].grip.pos[2] > 0.03f);
    go(0, FORE_END, 200);
    frames(200);
    assert(g_h[0].kick > 0 && g_h[0].kick < 1);
    g_h[0].hand[1].squeeze = 1;
    for (int i = 0; i < 90; i++) { frame(); assert(!g_l1); }
    assert(C.out.two && g_r1 == 1);  // melee, alone
    g_h[0].hand[1].squeeze = 0;
    // the barrel runs through both hands: the other one higher, the gun points up, though its own hand hasn't turned
    frames(300);
    float up = C.past[0].aim.q[0];
    go(0, 14, -13, 64, 300);
    frames(300);
    assert(2 * (C.past[0].aim.q[0] - up) > 10 * DEG && 2 * (C.past[0].aim.q[0] - up) < 30 * DEG);
    // both moments the game blends between have it, and it lies in the palm
    for (int i = 0; i < 3; i++) assert(fabsf(g_h[1].hand[1].grip.pos[i] - C.out.at.pos[i]) < 1e-4f);
    assert(fabsf(g_h[1].hand[1].aim.q[0] - C.past[0].aim.q[0]) < 1e-3f);
    g_h[0].hand[0].squeeze = 0;
    frames(200);
    assert(!C.out.two);
}

// One hand: the gun is where the controller points, for any moment near now; also while it moves
static void test_pose(void) {
    fresh();
    g_moves = 0.01f;  // 0.9 m/s
    frames(300);
    D1VrPose p;
    const D1VrHand* a = &g_h[0].hand[1];
    for (int i = 0; i < 3; i++) assert(fabsf(C.past[0].aim.pos[i] - a->aim.pos[i]) < 1e-3f);  // (the pointing pose, not the palm; a heavy gun in one hand wanders a little)
    assert(d1_vr_carry_aim(g_time - 22222222, &p) && fabsf(p.pos[0] - (a->aim.pos[0] - 0.02f)) < 1e-3f);
    assert(d1_vr_carry_aim(g_time + 11111111, &p) && fabsf(p.pos[0] - (a->aim.pos[0] + 0.01f)) < 1e-3f);
    assert(fabsf(g_h[1].hand[1].aim.pos[0] - (a->aim.pos[0] + 0.01f)) < 1e-3f);
    assert(d1_vr_carry_aim(g_time + 900000000, &p) && p.pos[0] < a->aim.pos[0] + 0.05f);  // but not far beyond
    // it stops: what it did before is not made up from that
    g_moves = 0;
    frame();
    frame();
    assert(d1_vr_carry_aim(g_time - 33333333, &p) && fabsf(p.pos[0] - (a->aim.pos[0] - 0.01f)) < 1e-3f);
    // a controller held crosswise: its pointing pose is still where it was in the hand
    float quarter[4] = {0, sinf(45 * DEG), 0, cosf(45 * DEG)};
    memcpy(g_h[0].hand[1].aim.q, quarter, sizeof quarter);
    frames(300);
    for (int i = 0; i < 3; i++) assert(fabsf(C.past[0].aim.pos[i] - a->aim.pos[i]) < 1e-3f);
    g_h[0].hand[1].placed = 0;
    frame();
    assert(!d1_vr_carry_aim(g_time, &p));  // the hand isn't seen: nobody is told where it points
}

static void test_holster(void) {
    fresh();
    go(1, OVER_SHOULDER, 400);
    frames(50);
    g_h[0].hand[1].squeeze = 1;
    frame();
    assert(!g_r1);
    frame();
    assert(!g_r1 && (g_asks & D1C_ASK_SWAP));  // no melee: the special is asked for
    g_game.slot = g_game.next = 1;
    g_game.weapon = 0x200;
    frames(50);
    assert(!g_r1 && said("right hand: drawn (special, "));
    g_h[0].hand[1].squeeze = 0;
    // each part can be off on its own, and all of it
    static const char* const off[] = {"D1_VR_HOLSTERS", "D1_VR_CARRY"};
    for (int i = 0; i < 2; i++) {
        env(off[i], "0");
        fresh();
        go(1, OVER_SHOULDER, 400);
        frames(50);
        g_h[0].hand[1].squeeze = 1;
        frames(33);
        assert(g_r1 == 1 && !g_asks);
        env(off[i], "");
    }
    assert(said("D1_VR_CARRY=0"));
}

// A mark's face: along the way asked for, and toward the eye as far as that allows
static void test_facing(void) {
    srand(5);
    for (int n = 0; n < 5000; n++) {
        float v[3][3], y[3] = {0, 1, 0}, z[3] = {0, 0, 1};
        for (int i = 0; i < 9; i++) v[i / 3][i % 3] = (float)rand() / (float)RAND_MAX - 0.5f;
        if (!unit3(v[1])) continue;
        if (n % 10 == 0) for (int i = 0; i < 3; i++) v[2][i] = v[0][i] + v[1][i];  // seen from its end
        D1VrPose p;
        stand(v[0], v[1], v[2], &p);
        turned(p.q, y, y);
        turned(p.q, z, z);
        for (int i = 0; i < 3; i++) v[2][i] -= v[0][i];
        assert(dot3(y, v[1]) > 0.9999f && fabsf(dot3(z, v[1])) < 1e-3f && dot3(z, v[2]) > -1e-3f);
    }
}
static int marks(D1VrCarryMark* m) { return d1_vr_carry_marks(&g_head, m); }
static void test_reload(void) {
    D1VrCarryMark m[D1VC_MARKS];
    fresh();
    assert(!marks(m));
    g_game.mag = 0;
    frames(400);
    assert(g_hold && said("empty"));  // the game waits for the hand
    g_h[0].hand[1].trigger = 1;
    frame();
    assert(!g_r2);
    g_h[0].hand[1].trigger = 0;
    look_down(45);
    frames(400);
    int n = marks(m);
    assert(n >= 1 && (m[0].look == D1VC_MAGAZINE || m[0].look == D1VC_MAGAZINE_NEAR) && m[0].at.pos[0] < -0.1f && m[0].at.pos[1] < -0.3f);
    // it stands along its way in and shows its face
    float z[3] = {0, 0, 1}, y[3] = {0, 1, 0}, way[3], in[3] = {0, 0, -1}, to[3];
    turned(m[0].at.q, z, z);
    turned(m[0].at.q, y, y);
    turned(C.out.rack.at.q, in, way);
    for (int i = 0; i < 3; i++) to[i] = g_head.eye[0].pos[i] - m[0].at.pos[i];
    assert(dot3(y, way) > 0.999f && dot3(z, to) > 0);
    go(0, MAG_AT_HIP, 400);
    g_h[0].hand[0].squeeze = 1;
    frames(100);
    assert(!g_l1 && said("magazine taken") && g_h[1].hand[0].holds == D1VR_MAGAZINE);
    n = marks(m);
    assert(n >= 1 && fabsf(m[0].at.pos[0] - g_h[0].hand[0].grip.pos[0]) < 0.15f);
    look_down(0);
    go(0, 14, -40, 26, 400);
    frames(50);
    assert(marks(m) >= 1 && m[0].look == D1VC_MAGAZINE_NEAR);
    frames(1000);
    assert(said("seated") || said("slammed in"));
    assert(g_asks & D1C_ASK_RELOAD);
    g_game.phase = 2; g_game.phase_s = 1;
    frames(100);
    g_game.mag = 30; g_game.reserve = 70; g_game.phase = 0;
    frames(100);
    assert(said("loaded") && !marks(m));
    g_h[0].hand[0].squeeze = 0;
    g_h[0].hand[1].trigger = 1;
    frame();
    assert(g_r2 == 1);
    // without the weapon's numbers the game loads by itself. Two hands and the sights need the hands only; a moment without them, as in a
    // swap, is nothing yet
    for (int once = 0; once < 2; once++) {
        fresh();
        C.read_once = once;
        g_game = (D1CarryGame){.slot = -1, .next = -1};
        frames(4000);
        assert(!g_hold && !marks(m) && !said("can't be read"));
        frames(2000);
        go(0, FORE_END, 300);
        g_h[0].hand[0].squeeze = 1;
        frames(100);
        assert(C.out.two == !once && g_l1 == once && said("can't be read") == !once && !g_hold && !marks(m));
        g_h[0].hand[0].squeeze = 0;
        go(1, OVER_SHOULDER, 400);
        g_h[0].hand[1].squeeze = 1;
        frames(33);
        assert(g_r1 == 1 && !g_asks);
    }
}

static void test_out_of_play(void) {
    D1VrCarryMark m[D1VC_MARKS];
    for (int how = 0; how < 7; how++) {  // a menu, a film, the panel; no first-person picture, a vehicle, a sword, no head: every squeeze is the game's
        fresh();
        g_ui = how == 0 ? D1_UI_MODE_CURSOR : how == 1 ? D1_UI_MODE_PROMPT : D1_UI_MODE_NONE;
        g_film = how == 1;
        g_panel = how == 2;
        g_world = how != 3;
        g_vehicle = how == 4;
        g_sword = how == 5;
        go(1, OVER_SHOULDER, 400);
        g_h[0].hand[1].squeeze = 1;
        if (how == 6) {
            D1VrHands two[2] = {g_h[0], g_h[0]};
            two[0].time = g_time += 11111111;
            two[1].time = two[0].time + 11111111;
            g_r1 = 1;
            d1_vr_carry_frame(NULL, two, g_on, &g_l1, &g_r1, &g_l2, &g_r2, &g_got);
        } else {
            frames(33);
        }
        assert(g_r1 == 1 && !g_asks && !marks(m));
    }
    // a prompt at the edge of the picture isn't a menu
    fresh();
    g_ui = D1_UI_MODE_PROMPT;
    go(1, OVER_SHOULDER, 400);
    g_h[0].hand[1].squeeze = 1;
    frames(33);
    assert(!g_r1 && g_asks);
    // a hitch doesn't cost the magazine in the hand; a cutscene does
    for (int s = 0; s < 2; s++) {
        fresh();
        g_game.mag = 0;
        look_down(45);
        go(0, MAG_AT_HIP, 400);
        g_h[0].hand[0].squeeze = 1;
        frames(300);
        assert(C.out.mag.stage != D1C_MAG_NONE);
        g_world = 0;
        frames(s ? 5000 : 500);
        g_world = 1;
        frames(50);
        assert((C.out.mag.stage != D1C_MAG_NONE) == !s);
    }
    d1_vr_carry_rest();
    assert(g_asked_null && !marks(m));
    fresh();
    go(0, FORE_END, 300);
    g_h[0].hand[0].squeeze = 1;
    frames(300);
    assert(C.out.two);
    d1_vr_carry_recentred();
    frames(50);
    assert(!C.out.two);
}

static void put(const char* path, const char* text) {
    FILE* f = fopen(path, "wb");
    assert(f);
    fputs(text, f);
    fclose(f);
}
static void test_words(void) {
    static const char path[] = "vr_carry_test.txt";
    remove(path);
    env("D1_VR_CARRY_WORDS", path);
    env("D1_VR_HEIGHT", "182");
    fresh();
    assert(C.words.height == 182 && !said("is read"));
    put(path, "reach 20\nnonsense 3\nheight 160 # mine\n");
    frames(1100);
    assert(C.words.reach == 20 && C.words.height == 160 && said("1 not understood, the first: nonsense 3"));
    put(path, "\xEF\xBB\xBFslam 90\r\n");  // the ones that are gone from it are as before
    frames(1100);
    assert(C.words.slam == 90 && C.words.reach == 35 && C.words.height == 182 && said("vr_carry_test.txt is read"));
    remove(path);
    frames(1100);
    assert(C.words.slam == 120 && said("is gone"));
    env("D1_VR_CARRY_WORDS", "");
    env("D1_VR_HEIGHT", "");
    g_userdir = ".";
    fresh();
    assert(said("numbers from ./vr-hands.txt"));
    env("D1_VR_AIM", "head");  // the gun isn't in the hand: nothing to hold or raise, but still to draw and load
    fresh();
    assert(said("holsters on, reloads on, two hands off, sights off"));
    env("D1_VR_AIM", "");
    g_wanted = 0;
    g_said[0] = 0;
    d1_vr_carry_start(0);
    g_h[0].hand[0].squeeze = 1;
    frame();
    assert(!g_said[0] && g_l1 == 1);
}

int main(void) {
    test_two_hands();
    test_pose();
    test_holster();
    test_facing();
    test_reload();
    test_out_of_play();
    test_words();
    puts("vr_carry_test: ok");
    return 0;
}

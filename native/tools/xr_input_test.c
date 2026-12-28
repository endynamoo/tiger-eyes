// SPDX-License-Identifier: GPL-2.0-or-later
// The headset's controllers as the game's pad (src/d1xrinput.c, src/d1vrpad.h), against a made-up OpenXR runtime: no headset,
// controller or game needed. tools/xr_screen_test.c has the session around it.
// What it can't show: how the layout feels, and what a real runtime does with a held menu button.
#include <time.h>
static long g_ms = 5000;  // the test's own clock
static int test_clock(clockid_t id, struct timespec* t) { (void)id; t->tv_sec = g_ms / 1000; t->tv_nsec = g_ms % 1000 * 1000000; return 0; }
#undef clock_gettime
#define clock_gettime test_clock
// The layout, or another one in its place, to see that the pictures' names follow it
#include "../src/d1vrpad.h"
static __attribute__((unused)) int g_other_layout;
static __attribute__((unused)) int layout(D1VrPad* p, const D1VrControls* in, u64 now, PadState* out);
#define d1vp_step layout
#include "../src/d1xrinput.c"
#undef d1vp_step
#include "../src/d1vr.c"
#include "../src/d1vrcarry.c"
#undef clock_gettime
#include <stdarg.h>

#ifndef OPENXR_H_
void d1_log(const char* fmt, ...) { (void)fmt; }
int main(void) {
    puts("xr_input_test: SKIPPED, no OpenXR headers (openxr/openxr.h) for this build");
    return 0;
}
#else
#include "xr_actions_fake.h"
#include "../src/d1carry.h"
#include "../src/ui.h"

static char g_said[16384];
void d1_log(const char* fmt, ...) {
    size_t n = strlen(g_said);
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

#define STICK_L FAKE_L "input/thumbstick"
#define STICK_R FAKE_R "input/thumbstick"
#define CLICK_L FAKE_L "input/thumbstick/click"
#define CLICK_R FAKE_R "input/thumbstick/click"
#define TRIGGER_L FAKE_L "input/trigger/value"
#define TRIGGER_R FAKE_R "input/trigger/value"
#define GRIP_L FAKE_L "input/squeeze/value"
#define GRIP_R FAKE_R "input/squeeze/value"
#define KEY_A FAKE_R "input/a/click"
#define KEY_B FAKE_R "input/b/click"
#define KEY_X FAKE_L "input/x/click"
#define KEY_Y FAKE_L "input/y/click"
#define KEY_MENU FAKE_L "input/menu/click"

// Free grips: their buttons are under the held menu button, and the touchpad is a long press of A.
static int layout(D1VrPad* p, const D1VrControls* c, u64 now, PadState* out) {
    if (!g_other_layout) return d1vp_step(p, c, now, out);
    D1VrControls h = *c;
    static u64 since[2];
    u64* a_at = &since[p == &in.pad];
    *a_at = !c->a ? 0 : *a_at ? *a_at : now;
    h.l1 = c->menu ? c->l2 : 0;
    h.r1 = c->menu ? c->r2 : 0;
    if (c->menu) h.l2 = h.r2 = 0;
    h.menu = 0;
    int r = d1vp_step(p, &h, now, out);
    if (*a_at && now - *a_at > 1000) out->buttons = (out->buttons & ~(u32)D1VP_CROSS) | D1VP_TOUCHPAD;
    return r;
}
// What the weapon logic (src/d1vrcarry.c, and d1carry.c, linked in) is told by the rest of the runner: a Guardian with a full gun
const char* g_userdir;
static u32 g_asks;
static D1CarryGame g_gun = {.known = 1, .slot = 0, .has = {1, 1, 1, 0}, .weapon = 7, .mag = 20, .size = 20, .reserve = 100, .per_load = 20, .direct = 0};
static D1MouseUiMode g_ui;
static int g_away, g_no_picture;  // 1 on a vehicle, 2 with a sword; the game draws nothing in stereo
D1MouseUiMode d1_mouse_ui_mode(void) { return g_ui; }
int d1_mouse_film(void) { return 0; }
int d1_ui_open(void) { return 0; }
int d1_mouse_in_vehicle(void) { return g_away == 1; }
int d1_mouse_in_sword(void) { return g_away == 2; }
int d1_carry_game(D1CarryGame* out) { *out = g_gun; return g_gun.known; }
void d1_carry_game_ask(const D1CarryOut* o) { if (o) g_asks |= o->ask; }

static const XrSession k_session = (XrSession)(uintptr_t)2;
static u32 g_ever;  // every button of the pad seen so far
static void begin(const char* holds) {  // a run up to the moment the player has the controllers in the hands
    g_said[0] = 0;
    memset(&in, 0, sizeof in);
    hand_over(NULL, NULL, 0);
    atomic_store(&g_xrin_rumble, 0);
    const char* ext = NULL;
    u32 n = d1_xrin_extensions(fake_actions, &ext);
    assert(n == (u32)K.has_plus && (!n || !strcmp(ext, "XR_META_touch_controller_plus")));
    d1_xrin_attach((XrInstance)(uintptr_t)1, k_session);
    K.holds = holds;
}
static void fresh(void) { memset(&K, 0, sizeof K); begin(FAKE_TOUCH); }
static XrTime g_when = 777;
static int frame(void) {  // a headset frame, 90 a second
    g_ms += 11;
    K.asked = 0;
    static const D1VrHead ahead = {{{{-0.032f, 0, 0}, {0, 0, 0, 1}}, {{0.032f, 0, 0}, {0, 0, 0, 1}}}, {{0}}};
    if (g_when > 777) {
        g_when += 11000000;
        V.id = V.pair[1].id = 1;  // the world is being drawn in stereo
        if (!g_no_picture) V.pair[1].ns = vr_now();
    }
    return d1_xrin_frame(k_session, (XrSpace)(uintptr_t)3, g_when, 11000000, &ahead);
}
static PadState pad(void) {
    PadState p = {0};
    int got = d1_xrin_get(&p);
    assert(got);
    g_ever |= p.buttons;
    return p;
}
static PadState after(int ms) {  // as the game sees it then
    for (int t = 0; t < ms; t += 11) assert(!frame());
    return pad();
}
static int rests(PadState p) { return !p.buttons && p.lx == 128 && p.ly == 128 && p.rx == 128 && p.ry == 128 && !p.l2 && !p.r2; }
static void press(const char* path) { fake_push(path, 1, 0); }
static void release(const char* path) { fake_push(path, 0, 0); }

static void test_buttons(void) {
    static const struct { const char* part; u32 bit; } same[] = {
        {KEY_A, D1VP_CROSS}, {KEY_B, D1VP_CIRCLE}, {KEY_X, D1VP_SQUARE}, {KEY_Y, D1VP_TRIANGLE}, {GRIP_L, D1VP_L1}, {GRIP_R, D1VP_R1}, {CLICK_L, D1VP_L3},
        {TRIGGER_L, D1VP_L2}, {TRIGGER_R, D1VP_R2}};
    fresh();
    assert(said("controls ready: Oculus Touch, Valve Index, simple controller") && in.ok && !said("refused"));
    assert(!frame() && rests(pad()) && said("the controllers are the game's") && said("right controller: " FAKE_TOUCH));
    for (unsigned i = 0; i < sizeof same / sizeof *same; i++) {
        press(same[i].part);
        for (int n = 0; n < 200; n++) {  // for as long as it is held, and nothing else
            PadState p = after(11);
            assert(p.buttons == same[i].bit && p.lx == 128 && p.rx == 128 && p.l2 == (same[i].bit == D1VP_L2 ? 255 : 0) && p.r2 == (same[i].bit == D1VP_R2 ? 255 : 0));
        }
        release(same[i].part);
        assert(rests(after(11)));
    }
    press(GRIP_L); press(GRIP_R);  // the super
    assert(after(11).buttons == (D1VP_L1 | D1VP_R1));
    release(GRIP_L); release(GRIP_R); after(11);
    // a hand that holds the controller isn't squeezing it, and a tiring one hasn't let go
    fake_push(GRIP_R, 0.5f, 0); assert(rests(after(11)));
    fake_push(GRIP_R, 0.65f, 0); assert(after(11).buttons == D1VP_R1);
    fake_push(GRIP_R, 0.5f, 0); assert(after(11).buttons == D1VP_R1);
    fake_push(GRIP_R, 0.3f, 0); assert(rests(after(11)));
    fake_push(TRIGGER_R, 0.03f, 0); assert(rests(after(11)));
    fake_push(TRIGGER_R, 0.4f, 0);
    PadState p = after(11);
    assert(p.r2 > 60 && p.r2 < 128 && !p.buttons);
}

static void test_sticks(void) {
    fresh();
    static const struct { float x, y; int lx, ly; } way[] = {{0, 1, 128, 0}, {0, -1, 128, 255}, {1, 0, 255, 128}, {-1, 0, 0, 128}, {0.05f, -0.08f, 128, 128}, {0, 0.96f, 128, 0}};
    for (unsigned i = 0; i < sizeof way / sizeof *way; i++)
        for (int right = 0; right < 2; right++) {
            fake_push(right ? STICK_R : STICK_L, way[i].x, way[i].y);
            PadState p = after(11);
            assert((right ? p.rx : p.lx) == way[i].lx && (right ? p.ry : p.ly) == way[i].ly && (right ? p.lx : p.rx) == 128 && (right ? p.ly : p.ry) == 128 && !p.buttons);
            fake_push(right ? STICK_R : STICK_L, 0, 0);
        }
    int last = 128;
    for (float x = 0; x <= 1; x += 0.02f) {  // no jump at the dead zone's edge, and never backwards
        fake_push(STICK_L, x, 0);
        int v = after(11).lx;
        assert(v >= last && v - last < 8);
        last = v;
    }
    assert(last == 255);
    fake_push(STICK_L, NAN, 0);
    assert(rests(after(11)));
}

static void test_stick_click(void) {
    fresh();
    after(11);
    // short: R3, once it is known to be that
    press(CLICK_R);
    assert(rests(after(110)));
    release(CLICK_R);
    int seen = 0;
    for (int n = 0; n < 30; n++) seen += after(11).buttons == D1VP_R3;
    assert(seen * 11 >= 99 && seen * 11 <= 121 && rests(pad()));  // three of the game's looks
    // held: the view, once, and no R3 before or after
    int asked = 0;
    press(CLICK_R);
    for (int n = 0; n < 200; n++) {
        int r = frame();
        assert(rests(pad()) && (!r || n * 11 >= D1VP_RECENTER_MS - 11));
        asked += r;
    }
    assert(asked == 1 && said("recentred") && K.buzz[1].given == 1);
    release(CLICK_R);
    assert(rests(after(11)) && rests(after(200)));
    // a thumb that turns hard may press the stick in for long: no recentre, and a short one is R3 as on any pad
    press(CLICK_R);
    fake_push(STICK_R, 1, 0);
    PadState p = after(2000);
    assert(p.rx == 255 && !p.buttons);
    release(CLICK_R);
    assert(!after(11).buttons);
    press(CLICK_R); after(100); release(CLICK_R);
    p = after(11);
    assert(p.buttons == D1VP_R3 && p.rx == 255);
}

static void test_chords(void) {
    fresh();
    after(11);
    static const struct { float x, y; u32 bit; } way[] = {{0, 1, D1VP_UP}, {0, -1, D1VP_DOWN}, {-1, 0, D1VP_LEFT}, {1, 0, D1VP_RIGHT}, {0.75f, 0.6f, D1VP_RIGHT}};
    for (unsigned i = 0; i < sizeof way / sizeof *way; i++)
        for (int click_first_up = 0; click_first_up < 2; click_first_up++) {
            press(CLICK_R);
            after(250);
            fake_push(STICK_L, way[i].x, way[i].y);
            for (int n = 0; n < 150; n++) {  // held for longer than a recentre takes: only the d-pad
                PadState p = after(11);
                assert(p.buttons == way[i].bit && p.lx == 128 && p.ly == 128);
            }
            if (click_first_up) {
                release(CLICK_R);
                PadState p = after(300);
                assert(p.buttons == way[i].bit && p.lx == 128 && p.ly == 128);  // doesn't start to walk
                fake_push(STICK_L, 0, 0);
            } else {
                fake_push(STICK_L, 0, 0);
                assert(rests(after(11)));
                release(CLICK_R);
            }
            assert(rests(after(11)) && rests(after(300)));
            fake_push(STICK_L, way[i].x, way[i].y);
            PadState p = after(11);
            assert(!p.buttons && (p.lx != 128 || p.ly != 128));  // and now it walks again
            fake_push(STICK_L, 0, 0);
            after(11);
        }
    // a flick is long enough for the game to see
    press(CLICK_R); after(220);
    fake_push(STICK_L, 0, 1); after(22);
    fake_push(STICK_L, 0, 0);
    int seen = 0;
    for (int n = 0; n < 30; n++) seen += after(11).buttons == D1VP_UP;
    assert(seen * 11 >= 66 && seen * 11 <= 110);
    release(CLICK_R); after(300);

    static const struct { const char* key; u32 own, chord; } with[] = {{KEY_X, D1VP_SQUARE, D1VP_TOUCHPAD}, {KEY_Y, D1VP_TRIANGLE, D1VP_R3}};
    for (int i = 0; i < 2; i++) {
        press(CLICK_R); after(33);
        press(with[i].key);
        for (int n = 0; n < 150; n++) assert(after(11).buttons == with[i].chord);
        release(CLICK_R);  // first: the button still isn't the other one
        assert(after(300).buttons == with[i].chord);
        release(with[i].key);
        assert(rests(after(11)) && rests(after(300)));
        // the button was there first: it stays what it was
        press(with[i].key); after(33);
        press(CLICK_R);
        assert(after(100).buttons == with[i].own);
        release(CLICK_R);
        assert(after(11).buttons == (with[i].own | D1VP_R3));
        release(with[i].key);
        after(300);
    }
    // quick ones, let go before the stick click could have meant a recentre: still no R3 afterwards
    static const struct { const char* part; u32 bit; } quick[] = {{STICK_L, D1VP_RIGHT}, {KEY_X, D1VP_TOUCHPAD}};
    for (int i = 0; i < 2; i++) {
        press(CLICK_R); after(220);
        press(quick[i].part);
        assert(after(110).buttons == quick[i].bit);
        release(quick[i].part); after(11);
        release(CLICK_R);
        for (int n = 0; n < 30; n++) assert(rests(after(11)));
    }
    // the rest of the controllers works on meanwhile
    press(CLICK_R); press(TRIGGER_R); press(GRIP_L); press(KEY_A); press(CLICK_L);
    assert(after(100).buttons == (D1VP_R2 | D1VP_L1 | D1VP_CROSS | D1VP_L3));
    fake_all_up();
    after(300);
}

// The turning thumb presses its stick in for a moment, just as the walking one strafes from left to right
static void test_accident(void) {
    fresh();
    fake_push(STICK_L, -1, 0);
    assert(after(200).lx == 0);
    press(CLICK_R);
    assert(after(33).lx == 0);  // walking on
    fake_push(STICK_L, 0, 0); after(11);
    fake_push(STICK_L, 1, 0);
    assert(!after(33).buttons);
    release(CLICK_R);
    PadState p = after(11);
    assert(p.lx == 255 && p.buttons == D1VP_R3);  // and at once again; no emote
    p = after(500);
    assert(p.lx == 255 && !p.buttons);
}

static void test_menu(void) {
    fresh();
    after(11);
    press(KEY_MENU);
    assert(rests(after(150)));
    release(KEY_MENU);
    int seen = 0;
    for (int n = 0; n < 30; n++) seen += after(11).buttons == D1VP_OPTIONS;
    assert(seen * 11 >= 99 && seen * 11 <= 121);
    press(KEY_MENU);  // Virtual Desktop's own press: it lets go for the player after 1.2 s
    assert(rests(after(1220)));
    release(KEY_MENU);
    assert(rests(after(11)) && rests(after(300)));
}

static void test_everything_reachable(void) {  // by the tests above, which count
    assert(g_ever == (D1VP_L3 | D1VP_R3 | D1VP_OPTIONS | D1VP_UP | D1VP_RIGHT | D1VP_DOWN | D1VP_LEFT | D1VP_L2 | D1VP_R2 | D1VP_L1 | D1VP_R1 | D1VP_TRIANGLE |
                      D1VP_CIRCLE | D1VP_CROSS | D1VP_SQUARE | D1VP_TOUCHPAD));
}

static unsigned g_seed;
static int rnd(int n) { g_seed = g_seed * 1103515245u + 12345u; return (int)(g_seed >> 16) % n; }
// Two hands that press anything at any time. Whatever they do, one press never is two buttons, and nothing stays down.
static void test_any_order(void) {
    static const char* const key[] = {KEY_X, KEY_Y, KEY_A, KEY_B, KEY_MENU, CLICK_L, CLICK_R};
    g_seed = 99;
    int chords = 0, own = 0;
    for (int run = 0; run < 400; run++) {
        fresh();
        after(11);
        int down[7] = {0};
        u32 x = 0, y = 0, was = 0;
        for (int n = 0; n < 200; n++) {
            int k = rnd(12);
            if (k < 7) { down[k] = !down[k]; fake_push(key[k], (float)down[k], 0); }
            else if (k == 7) fake_push(STICK_L, 0, 0);
            else if (k < 10) fake_push(STICK_L, (float)(rnd(3) - 1), (float)(rnd(3) - 1));
            int look = 1 + rnd(12);
            for (int i = 0; i < look; i++) {
                frame();
                PadState p = pad();
                u32 dir = p.buttons & (D1VP_UP | D1VP_DOWN | D1VP_LEFT | D1VP_RIGHT);
                assert(!(dir & (dir - 1)));
                if (p.lx != 128 || p.ly != 128) assert(!dir || dir == was);  // the last of a flick, at most
                was = dir;
                x = down[0] ? x | (p.buttons & (D1VP_SQUARE | D1VP_TOUCHPAD)) : 0;
                y = down[1] ? y | (p.buttons & D1VP_TRIANGLE) : 0;
                assert(x != (D1VP_SQUARE | D1VP_TOUCHPAD) && (down[0] || !(p.buttons & (D1VP_SQUARE | D1VP_TOUCHPAD))) && (down[1] || !(p.buttons & D1VP_TRIANGLE)));
                chords += x == D1VP_TOUCHPAD || dir;
                own += x == D1VP_SQUARE;
                assert(!(p.buttons & D1VP_CROSS) == !down[2] && !(p.buttons & D1VP_CIRCLE) == !down[3] && !(p.buttons & D1VP_L3) == !down[5]);
            }
        }
        fake_all_up();
        frame();
        for (int i = 0; i < 12; i++) frame();
        assert(rests(pad()));
    }
    assert(chords > 1000 && own > 1000);
}

static void test_focus(void) {
    fresh();
    after(11);
    press(TRIGGER_R); press(KEY_A); fake_push(STICK_L, 0, 1);
    PadState p = after(11);
    assert(p.r2 == 255 && p.buttons == (D1VP_R2 | D1VP_CROSS) && p.ly == 0);
    K.sync = XR_SESSION_NOT_FOCUSED;  // the headset's own menu
    int syncs = K.syncs;
    assert(!frame() && K.syncs == syncs + 1 && !d1_xrin_get(&p) && said("the headset's menu has them"));
    K.sync = XR_SUCCESS;  // closed with the trigger, which is still down: no shot
    p = after(300);
    assert(!p.buttons && !p.r2 && p.ly == 0);
    release(KEY_A);
    assert(!after(100).r2);
    release(TRIGGER_R); after(11);
    press(TRIGGER_R);
    assert(after(11).r2 == 255);
    // a menu press the headset's menu cut off is not one
    release(TRIGGER_R); fake_push(STICK_L, 0, 0); after(11);
    press(KEY_MENU); press(CLICK_R); after(100);
    K.sync = XR_SESSION_NOT_FOCUSED; frame();
    fake_all_up();
    K.sync = XR_SUCCESS;
    assert(rests(after(11)) && rests(after(900)));
    K.sync = XR_ERROR_RUNTIME_FAILURE;
    frame(); frame();
    assert(!d1_xrin_get(&p) && said("xrSyncActions failed"));
    K.sync = XR_SUCCESS;
    // the headset's thread is stuck: nothing stays down
    after(11);
    press(TRIGGER_R);
    assert(after(11).r2 == 255);
    g_ms += 400; assert(d1_xrin_get(&p));
    g_ms += 200; assert(!d1_xrin_get(&p));
    assert(!frame() && d1_xrin_get(&p));
    d1_xrin_stop();
    assert(!d1_xrin_get(&p) && !frame() && !d1_xrin_get(&p));
}

static void test_beside_a_pad(void) {
    PadState s = {D1VP_CROSS, 128, 40, 140, 128, 200, 0}, v = {D1VP_L1, 255, 100, 90, 128, 90, 255};
    d1vp_mix(&s, &v);
    assert(s.buttons == (D1VP_CROSS | D1VP_L1) && s.lx == 255 && s.ly == 40 && s.rx == 90 && s.ry == 128 && s.l2 == 200 && s.r2 == 255);
    PadState before = s, rest = d1vp_rest();
    d1vp_mix(&s, &rest);
    assert(!memcmp(&s, &before, sizeof s));  // controllers on the table change nothing
    assert(!d1vp_held(&rest) && d1vp_held(&s));
    PadState a_little = rest;
    a_little.lx = 170;
    assert(!d1vp_held(&a_little));
}

static void test_rumble(void) {
    fresh();
    after(500);
    assert(!K.buzz[0].given && !K.buzz[1].given && !K.buzz[0].stopped && !K.buzz[1].stopped);
    d1_xrin_rumble(255, 0);
    after(11);
    assert(K.buzz[1].given == 1 && K.buzz[1].strength == 1 && K.buzz[0].given == 1 && K.buzz[0].strength == 0.5f && said("first vibration"));
    after(990);  // goes on without a gap, and without a call at every frame
    assert(K.buzz[1].given >= 990 / 120 && K.buzz[1].given <= 990 / 60 + 1 && K.buzz[1].lasts > 60 * 1000000 && K.buzz[1].lasts <= 200 * 1000000);
    d1_xrin_rumble(0, 0);
    after(11);
    assert(K.buzz[0].stopped == 1 && K.buzz[1].stopped == 1);
    int n = K.buzz[1].given;
    after(500);
    assert(K.buzz[1].given == n && K.buzz[1].stopped == 1);
    d1_xrin_rumble(0, 255);  // the small motor: the gun's hand only
    after(11);
    assert(K.buzz[1].strength > 0.5f && K.buzz[1].strength < 0.7f && !K.buzz[0].strength);
    d1_xrin_rumble(3, 3);
    after(11);
    assert(!K.buzz[1].strength);
    d1_xrin_rumble(255, 255);
    K.sync = XR_SESSION_NOT_FOCUSED;
    n = K.buzz[1].given;
    frame(); frame();
    assert(K.buzz[1].given == n);
    env("D1_VR_RUMBLE", "0");
    fresh();
    d1_xrin_rumble(255, 255);
    after(200);
    assert(!K.buzz[0].given && !K.buzz[1].given);
    env("D1_VR_RUMBLE", "");
}

static void test_kinds(void) {
    memset(&K, 0, sizeof K);
    K.has_plus = 1;
    begin(FAKE_PLUS);
    assert(said("Oculus Touch, Touch Plus, Valve Index, simple controller"));
    after(11);
    press(KEY_X); assert(after(11).buttons == D1VP_SQUARE);

    memset(&K, 0, sizeof K);
    begin(FAKE_INDEX);
    after(11);
    static const struct { const char* part; u32 bit; } index[] = {{FAKE_L "input/a/click", D1VP_SQUARE}, {FAKE_L "input/b/click", D1VP_TRIANGLE}, {FAKE_R "input/a/click", D1VP_CROSS},
        {FAKE_R "input/b/click", D1VP_CIRCLE}, {FAKE_L "input/squeeze/force", D1VP_L1}, {FAKE_R "input/squeeze/force", D1VP_R1}, {FAKE_L "input/squeeze/value", 0}};
    for (unsigned i = 0; i < sizeof index / sizeof *index; i++) {
        press(index[i].part);
        assert(after(11).buttons == index[i].bit);
        release(index[i].part);
    }
    press(FAKE_L "input/trackpad/force"); after(100); release(FAKE_L "input/trackpad/force");
    assert(after(11).buttons == D1VP_OPTIONS);

    memset(&K, 0, sizeof K);
    begin(FAKE_SIMPLE);
    after(11);
    press(FAKE_R "input/select/click"); assert(after(11).buttons == D1VP_CROSS); release(FAKE_R "input/select/click");
    press(FAKE_L "input/select/click"); assert(after(11).buttons == D1VP_CIRCLE); release(FAKE_L "input/select/click");
    press(FAKE_R "input/menu/click"); assert(after(11).buttons == D1VP_SQUARE); release(FAKE_R "input/menu/click");

    // one controller asleep: the other works; both: as if there were none
    PadState p;
    fresh();
    K.off[0] = 1;
    press(KEY_A); press(KEY_X); after(11); release(KEY_A); after(11); press(KEY_A);
    assert(after(11).buttons == D1VP_CROSS && said("left controller: none") == 0);
    K.off[1] = 1;
    frame();
    assert(!d1_xrin_get(&p));
    K.off[0] = 0;
    frame();
    assert(d1_xrin_get(&p));
}

static void test_hands(void) {
    D1VrHands h;
    fresh();
    assert(!d1_xrin_hands(&h));
    K.at[0] = (XrPosef){{0, 0, 0, 1}, {-0.3f, 1, -0.2f}};
    K.at[1] = (XrPosef){{0, 0.6f, 0, 0.8f}, {0.3f, 1.1f, -0.4f}};
    fake_push(GRIP_L, 0.3f, 0); fake_push(TRIGGER_R, 0.7f, 0);
    after(11);
    assert(d1_xrin_hands(&h) && h.gun == 1 && h.time == 777 && K.located_in == (XrSpace)(uintptr_t)3);
    for (int i = 0; i < 2; i++) assert(h.hand[i].placed && h.hand[i].seen && h.hand[i].grip.pos[0] == (i ? 0.3f : -0.3f));
    assert(h.hand[1].grip.q[1] == 0.6f && h.hand[1].grip.q[3] == 0.8f && fabsf(h.hand[1].aim.pos[2] + 0.45f) < 1e-6f && h.hand[1].aim.pos[1] == 1.1f);
    assert(h.hand[0].squeeze == 0.3f && h.hand[0].trigger == 0 && h.hand[1].squeeze == 0 && h.hand[1].trigger == 0.7f);
    // between two headset frames a hand goes on as the headset says it will, for two frames at most
    K.moves = 0.1f;
    after(11);
    assert(d1_xrin_hands(&h) && h.time == 777 && fabsf(h.hand[1].grip.pos[0] - 0.3f) < 1e-6f);
    g_ms += 11;
    assert(d1_xrin_hands(&h) && h.time == 777 + 11000000 && fabsf(h.hand[1].grip.pos[0] - 0.4f) < 1e-6f && fabsf(h.hand[1].aim.pos[0] - 0.4f) < 1e-6f);
    g_ms += 100;
    assert(d1_xrin_hands(&h) && fabsf(h.hand[1].grip.pos[0] - 0.5f) < 1e-6f);
    K.moves = 0;
    K.guessed[0] = 1;                   // behind the back
    K.at[1].orientation.w = 0;          // nowhere
    after(11);
    assert(d1_xrin_hands(&h) && h.hand[0].placed && !h.hand[0].seen && !h.hand[1].placed && !h.hand[1].seen && h.hand[1].trigger == 0.7f);
    K.sync = XR_SESSION_NOT_FOCUSED;
    frame();
    assert(!d1_xrin_hands(&h));
    memset(&K, 0, sizeof K);
    K.no_spaces = 1;
    begin(FAKE_TOUCH);
    after(11);
    press(KEY_A);
    assert(after(11).buttons == D1VP_CROSS && d1_xrin_hands(&h) && !h.hand[0].placed && !h.hand[1].placed);
}

// Everything the other way round: what a left-handed player does with a part is what a right-handed one does with the other hand's
static void test_left_handed(void) {
    static const struct { const char* part; u32 bit; } touch[] = {{KEY_X, D1VP_CROSS}, {KEY_Y, D1VP_CIRCLE}, {KEY_A, D1VP_SQUARE}, {KEY_B, D1VP_TRIANGLE}, {GRIP_R, D1VP_L1},
        {GRIP_L, D1VP_R1}, {CLICK_R, D1VP_L3}, {TRIGGER_R, D1VP_L2}, {TRIGGER_L, D1VP_R2}};
    env("D1_VR_HAND", "left");
    fresh();
    assert(said("Oculus Touch, Valve Index, simple controller; the gun is in the left hand"));
    after(11);
    for (unsigned i = 0; i < sizeof touch / sizeof *touch; i++) {
        press(touch[i].part);
        assert(after(11).buttons == touch[i].bit);
        release(touch[i].part);
        assert(rests(after(11)));
    }
    fake_push(STICK_R, 0, 1); assert(after(11).ly == 0); fake_push(STICK_R, 0, 0);
    fake_push(STICK_L, 1, 0); assert(after(11).rx == 255); fake_push(STICK_L, 0, 0);
    press(CLICK_L); after(250); fake_push(STICK_R, 0, 1);
    assert(after(11).buttons == D1VP_UP);
    fake_all_up(); after(300);
    press(KEY_MENU); after(100); release(KEY_MENU);  // Touch has it on the left only
    assert(after(11).buttons == D1VP_OPTIONS);
    d1_xrin_rumble(255, 0);
    after(11);
    assert(K.buzz[0].strength == 1 && K.buzz[1].strength == 0.5f);
    K.at[0] = (XrPosef){{0, 0, 0, 1}, {-0.3f, 1, -0.2f}};
    fake_push(TRIGGER_L, 0.7f, 0);
    after(11);
    D1VrHands h;
    assert(d1_xrin_hands(&h) && h.gun == 0 && h.hand[0].placed && h.hand[0].grip.pos[0] == -0.3f && h.hand[0].trigger == 0.7f && !h.hand[1].trigger);
    memset(&K, 0, sizeof K);
    begin(FAKE_INDEX);
    after(11);
    press(FAKE_L "input/a/click"); assert(after(11).buttons == D1VP_CROSS); release(FAKE_L "input/a/click");
    press(FAKE_R "input/trackpad/force"); after(100); release(FAKE_R "input/trackpad/force");
    assert(after(11).buttons == D1VP_OPTIONS);
    memset(&K, 0, sizeof K);
    begin(FAKE_SIMPLE);
    after(11);
    press(FAKE_L "input/select/click"); assert(after(11).buttons == D1VP_CROSS); release(FAKE_L "input/select/click");
    env("D1_VR_HAND", "both");
    fresh();
    assert(said("neither left nor right") && !in.left);
    env("D1_VR_HAND", "");
}

// What a picture's name says, pressed on the controllers: the game gets that very button, and no other.
static void part_of(const char** name, const char* holds, char path[96], float* x, float* y, char* way) {
    const char* s = *name;
    int touch = !strcmp(holds, FAKE_TOUCH), simple = !strcmp(holds, FAKE_SIMPLE), right = *s == 'A' || *s == 'B';
    if ((*s == 'L' || *s == 'R')) right = *s++ == 'R';
    char what = *s++;
    *way = *s && strchr("!_^v<>", *s) ? *s++ : 0;
    *name = s;
    *x = 1;
    *y = 0;
    const char* part = what == 'T' ? simple ? "select/click" : "trigger/value" : what == 'G' ? touch ? "squeeze/value" : "squeeze/force" : what == 'M' ? "menu/click"
                     : what == 'P' ? "trackpad/force" : what == 'S' ? *way == '!' || *way == '_' ? "thumbstick/click" : "thumbstick" : NULL;  // (a held one is held longer)
    char key[] = {(char)(what | 0x20), '/', 'c', 'l', 'i', 'c', 'k', 0};
    if (!part) assert(what == 'A' || what == 'B' || what == 'X' || what == 'Y');
    snprintf(path, 96, "%sinput/%s", right ? FAKE_R : FAKE_L, part ? part : key);
    if (what == 'S' && !strcmp(part, "thumbstick")) {
        *x = (float)(*way == '>') - (float)(*way == '<') + (float)!*way;
        *y = (float)(*way == '^') - (float)(*way == 'v');
    }
}
static u32 seen_in(int ms) {
    u32 all = 0;
    for (int t = 0; t < ms; t += 11) {
        frame();
        PadState p = pad();
        all |= p.buttons | (p.lx != 128 || p.ly != 128 ? D1_XRIN_LSTICK : 0) | (p.rx != 128 || p.ry != 128 ? D1_XRIN_RSTICK : 0);
    }
    return all;
}
static u32 pressed_by(const char* name, const char* holds) {
    char one[96], two[96], way;
    float x, y;
    u32 got = 0;
    part_of(&name, holds, one, &x, &y, &way);
    fake_push(one, x, y);
    if (*name == '+') {
        assert(!seen_in(300) || g_other_layout);
        name++;
        part_of(&name, holds, two, &x, &y, &way);
        fake_push(two, x, y);
        got = seen_in(80);
        fake_push(two, 0, 0);
        got |= seen_in(110);
        fake_push(one, 0, 0);
        assert(!(seen_in(300) & ~got) || g_other_layout);
    } else {
        got = seen_in(way == '_' ? 1600 : 80);
        if (way == '_') got &= ~(u32)D1VP_CROSS;  // (before it was long)
        fake_push(one, 0, 0);
        got |= seen_in(300);
    }
    assert(!*name);
    return got;
}
static void test_shows(void) {
    static const char* const holds[] = {FAKE_TOUCH, FAKE_INDEX, FAKE_SIMPLE};
    for (int other = 0; other < 2; other++)
        for (int left = 0; left < 2; left++)
            for (int k = 0; k < 3; k++) {
                env("D1_VR_HAND", left ? "left" : "");
                g_other_layout = other;
                memset(&K, 0, sizeof K);
                begin(holds[k]);
                after(11);
                int shown_n = 0;
                char name[D1_XRIN_NAME], fixed[D1_XRIN_NAME];
                for (int bit = 0; bit < 23; bit++) {
                    if (!d1_xrin_shows(1u << bit, D1_XRIN_AUTO, name)) { assert(!name[0]); continue; }
                    shown_n++;
                    u32 got = pressed_by(name, holds[k]);
                    if (got != 1u << bit) printf("%s, %s%s: %s gives %06x, not %06x\n", holds[k], left ? "left" : "right", other ? ", other layout" : "", name, got, 1u << bit);
                    assert(got == 1u << bit);
                    assert(k == 2 || (d1_xrin_shows(1u << bit, k ? D1_XRIN_INDEX : D1_XRIN_TOUCH, fixed) && !strcmp(name, fixed)));
                }
                assert(shown_n == (k == 2 ? other ? 4 : 4 : other ? 17 : 18));  // every button there is; options has no place in the other one
            }
    // the names themselves
    static const struct { u32 button; const char *touch, *index, *touch_left; } want[] = {
        {D1VP_CROSS, "A", "RA", "X"}, {D1VP_CIRCLE, "B", "RB", "Y"}, {D1VP_SQUARE, "X", "LA", "A"}, {D1VP_TRIANGLE, "Y", "LB", "B"},
        {D1VP_L2, "LT", "LT", "RT"}, {D1VP_R2, "RT", "RT", "LT"}, {D1VP_L1, "LG", "LG", "RG"}, {D1VP_R1, "RG", "RG", "LG"},
        {D1VP_L3, "LS!", "LS!", "RS!"}, {D1VP_R3, "RS!", "RS!", "LS!"}, {D1VP_OPTIONS, "LM", "LP", "LM"}, {D1VP_TOUCHPAD, "RS_+X", "RS_+LA", "LS_+A"},
        {D1_XRIN_LSTICK, "LS", "LS", "RS"}, {D1_XRIN_RSTICK, "RS", "RS", "LS"}, {D1VP_UP, "RS_+LS^", "RS_+LS^", "LS_+RS^"},
        {D1VP_LEFT, "RS_+LS<", "RS_+LS<", "LS_+RS<"}, {D1VP_UP | D1VP_DOWN, "RS_+LS|", "RS_+LS|", "LS_+RS|"},
        {D1VP_UP | D1VP_DOWN | D1VP_LEFT | D1VP_RIGHT, "RS_+LS", "RS_+LS", "LS_+RS"}, {D1VP_CROSS | D1VP_CIRCLE, "", "", ""}, {D1VP_UP | D1VP_CROSS, "", "", ""}, {0, "", "", ""}};
    g_other_layout = 0;
    for (int left = 0; left < 2; left++) {
        env("D1_VR_HAND", left ? "left" : "");
        for (int started = 0; started < 2; started++) {  // the same before there is a headset
            memset(&shown.known, 0, sizeof shown.known);
            if (started) fresh();
            for (unsigned i = 0; i < sizeof want / sizeof *want; i++) {
                char name[D1_XRIN_NAME];
                assert(d1_xrin_shows(want[i].button, D1_XRIN_TOUCH, name) == (want[i].touch[0] != 0) && !strcmp(name, left ? want[i].touch_left : want[i].touch));
                if (!left) assert(d1_xrin_shows(want[i].button, D1_XRIN_INDEX, name) == (want[i].index[0] != 0) && !strcmp(name, want[i].index));
            }
        }
    }
    env("D1_VR_HAND", "");
    // it follows the controllers in the hands, one of them asleep too; and a layout that changes while the game runs
    char name[D1_XRIN_NAME];
    fresh();
    after(11);
    assert(d1_xrin_shows(D1VP_SQUARE, D1_XRIN_AUTO, name) && !strcmp(name, "X"));
    K.holds = FAKE_INDEX;
    after(1100);
    assert(d1_xrin_shows(D1VP_SQUARE, D1_XRIN_AUTO, name) && !strcmp(name, "LA"));
    K.off[1] = 1;
    after(1100);
    assert(d1_xrin_shows(D1VP_SQUARE, D1_XRIN_AUTO, name) && !strcmp(name, "LA"));
    g_other_layout = 1;
    after(3300);
    assert(d1_xrin_shows(D1VP_L1, D1_XRIN_TOUCH, name) && !strcmp(name, "LM_+LT") && d1_xrin_shows(D1VP_TOUCHPAD, D1_XRIN_TOUCH, name) && !strcmp(name, "A_"));
    g_other_layout = 0;
}

// The weapon logic at work (D1_VR=2): the squeezes that are the gun's are not grenade and melee, and not the super
static void test_weapons(void) {
    #define PALM(right, up, ahead) (XrPosef){{0, 0, 0, 1}, {right, up, -(ahead)}}
    env("D1_VR", "2");
    env("D1_VR_LAYOUT", "buttons");
    d1_vr_ready(1);
    for (int left = 0; left < 2; left++) {
        const char *grip = left ? GRIP_R : GRIP_L, *gun_grip = left ? GRIP_L : GRIP_R;
        const int o = left, g = !left;  // the hands
        const float m = left ? -1 : 1;
        env("D1_VR_HAND", left ? "left" : "");
        fresh();
        g_when = 1000000000;
        K.at[g] = PALM(m * 0.14f, -0.42f, 0.24f);
        K.at[o] = PALM(m * -0.14f, -0.45f, 0.18f);
        after(300);
        press(grip); press(gun_grip);  // the hands apart: the super, as ever
        assert(after(22).buttons == (D1VP_L1 | D1VP_R1));
        release(grip); release(gun_grip);
        after(300);
        K.at[o] = PALM(m * 0.14f, -0.40f, 0.54f);  // the other hand to the fore-end
        after(300);
        press(grip);
        for (int i = 0; i < 40; i++) assert(!after(11).buttons);
        D1VrHands h;
        assert(d1_xrin_hands(&h) && h.gun == g && h.kick < 1);
        press(gun_grip);
        for (int i = 0; i < 40; i++) assert(after(11).buttons == D1VP_R1);
        release(gun_grip);
        // the gun follows both hands, for the aim and for the mark
        K.at[o].position.y += 0.12f;
        after(300);
        D1VrPose aim;
        assert(d1_xrin_hands(&h) && h.hand[g].aim.q[0] > 0.05f && d1_xrin_points((XrSpace)(uintptr_t)3, g_when, &aim) && aim.q[0] > 0.05f);
        assert(fabsf(aim.pos[0] - m * 0.14f) < 0.01f);
        release(grip);
        after(300);
        assert(d1_xrin_hands(&h) && fabsf(h.hand[g].aim.q[0]) < 0.02f);
        // over the shoulder: the special, by triangle here, as the stand-in for the game isn't asked directly; and a buzz of its own there
        K.at[o] = PALM(m * -0.14f, -0.45f, 0.18f);
        K.at[g] = PALM(m * 0.15f, 0, -0.145f);
        after(100);
        int before = K.buzz[g].given, others = K.buzz[o].given;
        d1_xrin_rumble(30, 0);  // the game's own, weaker, gives way to it, there only
        press(gun_grip);
        u32 seen = 0;
        float strongest = 0;
        for (int i = 0; i < 20; i++) { seen |= after(11).buttons; strongest = fmaxf(strongest, K.buzz[g].strength); }
        assert(seen == D1VP_TRIANGLE && K.buzz[g].given > before && K.buzz[o].given > others && strongest > 0.4f && K.buzz[o].strength < 0.2f);
        d1_xrin_rumble(0, 0);
        release(gun_grip);
        g_gun.slot = 1; g_gun.weapon = 8;
        after(300);
        // raised to the eye: L2, all the way
        K.at[g] = PALM(0, -0.09f, 0.3f);
        after(500);
        assert(pad().l2 == 255 && (pad().buttons & D1VP_L2));
        K.at[g] = PALM(m * 0.14f, -0.42f, 0.24f);
        after(500);
        assert(!pad().l2 && !(pad().buttons & D1VP_L2));
        g_gun.slot = 0; g_gun.weapon = 7;
    }
    // handed over: the trigger of the hand that has it fires, and it is that hand which points
    env("D1_VR_HAND", "");
    fresh();
    K.at[1] = PALM(0.05f, -0.42f, 0.30f);
    K.at[0] = PALM(-0.14f, -0.45f, 0.18f);
    after(300);
    K.at[0] = PALM(0.0f, -0.42f, 0.30f);
    after(200);
    press(GRIP_L); after(400);
    press(GRIP_R); after(100);
    release(GRIP_R); after(200);
    K.at[1] = PALM(0.2f, -0.45f, 0.18f);
    after(200);
    D1VrHands h;
    assert(d1_xrin_hands(&h) && h.gun == 0);
    release(GRIP_L); after(300);
    d1_xrin_rumble(255, 0);  // and that hand feels all of it
    after(11);
    assert(K.buzz[0].strength == 1 && K.buzz[1].strength == 0.5f);
    d1_xrin_rumble(0, 0);
    press(TRIGGER_L);
    assert(after(22).buttons == D1VP_R2);
    D1VrPose aim;
    assert(d1_xrin_points((XrSpace)(uintptr_t)3, g_when, &aim) && fabsf(aim.pos[0]) < 0.01f);
    g_when = 777;
    env("D1_VR_LAYOUT", "");
    atomic_store(&g_ready, 0);
    V.id = 0;
    env("D1_VR", "");
}

// ---- the second layout: the grips hold things (D1_VR_LAYOUT=hands) ----
static u32 g_all;    // buttons seen since it was cleared
static int g_first[2], g_ends[2], g_super, g_turned, g_t;  // ms from there: L1's and R1's first, their last, both at once; the turning stick left the middle
static void look_out(void) { g_all = 0; g_first[0] = g_first[1] = g_ends[0] = g_ends[1] = g_super = -1; g_turned = g_t = 0; }
static void for_ms(int ms) {
    for (int t = 0; t < ms; t += 11, g_t += 11) {
        assert(!frame());
        PadState p = pad();
        g_all |= p.buttons;
        for (int i = 0; i < 2; i++)
            if (p.buttons & (i ? D1VP_R1 : D1VP_L1)) { if (g_first[i] < 0) g_first[i] = g_t; g_ends[i] = g_t; }
        if ((p.buttons & D1VP_L1) && (p.buttons & D1VP_R1) && g_super < 0) g_super = g_t;
        g_turned |= p.rx != 128;
        assert(p.ry == 128);  // up and down never reach the view
    }
}
static void play(int left) {  // on foot with a gun in the hands, both at rest
    env("D1_VR_HAND", left ? "left" : "");
    fresh();
    g_when = 1000000000;
    K.at[!left] = (XrPosef){{0, 0, 0, 1}, {left ? -0.14f : 0.14f, -0.42f, -0.24f}};
    K.at[left] = (XrPosef){{0, 0, 0, 1}, {left ? 0.14f : -0.14f, -0.45f, -0.18f}};
    after(100);
    look_out();
}
static void test_hands_layout(void) {
    env("D1_VR", "2");
    d1_vr_ready(1);
    char name[D1_XRIN_NAME];
    for (int left = 0; left < 2; left++) {
        const char *grenade = left ? TRIGGER_R : TRIGGER_L, *lever = left ? STICK_L : STICK_R, *fire = left ? TRIGGER_L : TRIGGER_R, *click = left ? CLICK_L : CLICK_R;
        const char *walk = left ? STICK_R : STICK_L, *own_x = left ? KEY_A : KEY_X, *own_y = left ? KEY_B : KEY_Y;
        const char *shows[4] = {left ? "RT" : "LT", left ? "LS!" : "RS!", left ? "LS^" : "RS^", left ? "RG" : "LG"};
        play(left);
        assert(d1_vr_carry_layout(0) && said("the grips hold things now"));
        // what the prompts show: the super is a trigger and a stick's click
        assert(d1_xrin_shows(D1VP_L1, D1_XRIN_TOUCH, name) && !strcmp(name, shows[0]) && d1_xrin_shows(D1VP_R1, D1_XRIN_TOUCH, name) && !strcmp(name, shows[1]));
        assert(d1_xrin_shows(D1VP_L2, D1_XRIN_TOUCH, name) && !strcmp(name, shows[2]) && d1_xrin_shows(D1VP_L1, D1_XRIN_INDEX, name) && !strcmp(name, shows[0]));
        assert(d1_xrin_shows(D1_XRIN_RSTICK, D1_XRIN_TOUCH, name) && !strcmp(name, left ? "LS" : "RS"));
        // the grips press nothing, alone or both
        press(GRIP_L); for_ms(300); press(GRIP_R); for_ms(300); release(GRIP_L); release(GRIP_R); for_ms(300);
        assert(!g_all);
        // the grenade, held: it waits for a melee that doesn't come, and then stays for as long as the trigger
        look_out(); press(grenade); for_ms(500); release(grenade); for_ms(200);
        assert(g_all == D1VP_L1 && g_first[0] >= D1VP_SUPER_MS - 11 && g_first[0] <= D1VP_SUPER_MS + 11 && g_ends[0] >= 480 && g_ends[0] < 520);
        // a tap counts at once when it ends, and long enough for the game to see it
        look_out(); press(grenade); for_ms(33); release(grenade); for_ms(400);
        assert(g_all == D1VP_L1 && g_first[0] <= 44 && g_ends[0] - g_first[0] >= 80 && g_ends[0] < 160);
        // the melee: a click, when it is let go; never R3 as well
        for (int hold = 22; hold < 700; hold += 99) {
            look_out(); press(click); for_ms(hold); assert(!g_all);
            release(click); for_ms(400);
            assert(g_all == D1VP_R1 && g_first[1] <= hold + 11 && g_ends[1] - g_first[1] >= 80 && g_ends[1] - g_first[1] < 130);
        }
        look_out();  // walking, and with a thumb that turns as it clicks
        fake_push(walk, 0, 1); for_ms(55); press(click); fake_push(lever, 0.7f, 0); for_ms(300); release(click); for_ms(200); fake_push(lever, 0, 0); fake_push(walk, 0, 0); for_ms(100);
        assert(g_all == D1VP_R1 && g_turned);
        // the super with the grenade first: both in one moment, neither before
        for (int apart = 0; apart <= 600; apart += 22) {
            look_out(); press(grenade); for_ms(apart);
            press(click); for_ms(200);
            assert(g_super >= 0 && g_super == g_first[1] && g_super <= apart + 11 && g_all == (D1VP_L1 | D1VP_R1));
            if (apart < D1VP_SUPER_MS - 11) assert(g_first[0] == g_super);
            else if (apart > D1VP_SUPER_MS + 11) assert(g_first[0] <= D1VP_SUPER_MS + 11);  // the grenade is out, and both are held: as on a pad
            assert(pad().buttons == (D1VP_L1 | D1VP_R1));
            if (apart & 2) release(grenade); else release(click);  // nothing is left of it when one is let go first
            for_ms(22); look_out(); for_ms(200); assert(!g_all);
            release(grenade); release(click); for_ms(300); assert(!g_all);
        }
        // and with the click first: however long that lasts already
        for (int apart = 11; apart <= 600; apart += 33) {
            look_out(); press(click); for_ms(apart); assert(!g_all);
            press(grenade); for_ms(33);
            assert(g_super >= 0 && g_super == g_first[0] && g_super == g_first[1] && g_super <= apart + 11);
            release(click); release(grenade); for_ms(300);
            assert(g_all == (D1VP_L1 | D1VP_R1) && g_ends[0] == g_ends[1] && g_ends[0] - g_super >= 80);  // short, but the game sees it
            look_out(); press(grenade); for_ms(200); release(grenade); for_ms(200);
            assert(g_all == D1VP_L1);  // and the next one is a grenade again
        }
        // taps as fast as they come: each is seen, one after the other, and no super
        look_out();
        press(grenade); for_ms(22); release(grenade); for_ms(11); press(click); for_ms(22); release(click); for_ms(11);
        press(grenade); for_ms(300); release(grenade); for_ms(200);
        assert(g_super < 0 && g_all == (D1VP_L1 | D1VP_R1) && g_first[1] > g_first[0] + 80 && g_ends[1] - g_first[1] >= 80 && g_ends[0] > 300);
        // what is under the click stays there, and is no melee: Ghost, R3, an emote, the recentre
        look_out(); press(click); for_ms(100); press(own_x); for_ms(100); assert(pad().buttons == D1VP_TOUCHPAD); release(click); for_ms(50); release(own_x); for_ms(300);
        assert(g_all == D1VP_TOUCHPAD);
        look_out(); press(click); for_ms(100); press(own_y); for_ms(100); assert(pad().buttons == D1VP_R3); release(own_y); release(click); for_ms(300);
        assert(g_all == D1VP_R3);
        look_out(); press(click); for_ms(50); fake_push(walk, 0, 1); for_ms(300); fake_push(walk, 0, 0); for_ms(100); release(click); for_ms(300);
        assert(g_all == D1VP_UP);
        // a chord that has begun makes no super of the grenade; and after a super the click still held is neither chord nor recentre
        look_out(); press(click); for_ms(100); press(own_x); for_ms(100); press(grenade); for_ms(300);
        assert(g_super < 0 && pad().buttons == (D1VP_TOUCHPAD | D1VP_L1)); release(grenade); release(own_x); release(click); for_ms(300); assert(!(g_all & D1VP_R1));
        look_out(); press(click); press(grenade); for_ms(300); release(grenade); for_ms(200); press(own_x); for_ms(1000);
        assert(g_super >= 0 && !(g_all & D1VP_TOUCHPAD) && pad().buttons == D1VP_SQUARE); release(own_x); release(click); for_ms(300);
        look_out(); press(click);
        int came = 0;
        for (int t = 0; t < 1200; t += 11) came += frame(), g_all |= pad().buttons;
        release(click); for_ms(300); assert(came == 1 && !g_all);
        // the gun raised to the eye aims, and throws nothing
        XrPosef rest = K.at[!left];
        look_out(); K.at[!left].position = (XrVector3f){0, -0.09f, -0.3f}; for_ms(500);
        assert(g_all == D1VP_L2 && pad().l2 == 255);
        press(grenade); for_ms(200); assert(pad().buttons == (D1VP_L2 | D1VP_L1)); release(grenade);
        K.at[!left] = rest; for_ms(500); assert(!pad().buttons);
        // the stick pulled down does nothing, straight or slanted; and a turn that slides up doesn't aim
        look_out(); fake_push(lever, 0, -1); for_ms(300); fake_push(lever, 0, 0); for_ms(100); assert(!g_all && !g_turned);
        fake_push(lever, 0.6f, -0.8f); for_ms(100); fake_push(lever, 1, 0); for_ms(55); fake_push(lever, 0.6f, 0.8f); for_ms(55); fake_push(lever, 0, 1); for_ms(200);
        fake_push(lever, 0, 0); for_ms(100); fake_push(lever, 0, 0.6f); for_ms(200); fake_push(lever, 0, 0); for_ms(100);  // (not far enough)
        assert(!g_all && g_turned);
        // held up it aims, all the way, and lets go
        look_out(); fake_push(lever, 0, 0.9f); for_ms(100);
        assert(g_all == D1VP_L2 && pad().l2 == 255);
        press(fire); for_ms(33); assert(pad().r2 == 255 && pad().l2 == 255); release(fire);
        fake_push(lever, 0, 0.3f); for_ms(33); assert(!pad().l2 && !pad().buttons); fake_push(lever, 0, 0); for_ms(100);
        // a click while the thumb pushes up: only the click
        look_out(); press(click); for_ms(55); fake_push(lever, 0, 1); for_ms(100); release(click); for_ms(200); fake_push(lever, 0, 0); for_ms(200);
        assert(g_all == D1VP_R1);
        // The first layout takes over in a menu: what is down stays without meaning until it is let go
        for (int to_menu = 1; to_menu >= 0; to_menu--) {  // a click across the change is neither's
            g_ui = to_menu ? D1_UI_MODE_NONE : D1_UI_MODE_CURSOR; after(33); press(click); after(55);
            g_ui = to_menu ? D1_UI_MODE_CURSOR : D1_UI_MODE_NONE; after(55); release(click);
            for (int i = 0; i < 30; i++) assert(!after(11).buttons);
        }
        look_out(); press(grenade); press(GRIP_L); press(GRIP_R); for_ms(300);
        assert(pad().buttons == D1VP_L1);
        g_ui = D1_UI_MODE_CURSOR;
        after(22); look_out();
        for (int i = 0; i < 20; i++) assert(!after(11).buttons && !pad().l2);
        assert(!d1_vr_carry_layout(0) && d1_xrin_shows(D1VP_L1, D1_XRIN_TOUCH, name) && !strcmp(name, shows[3]));
        assert(d1_xrin_shows(D1VP_L1, D1_XRIN_TOUCH | D1_XRIN_ON_FOOT, name) && !strcmp(name, shows[0]));
        fake_all_up(); after(33);
        press(left ? GRIP_R : GRIP_L); assert(after(11).buttons == D1VP_L1); release(left ? GRIP_R : GRIP_L); after(22);
        press(grenade); assert(after(11).buttons == D1VP_L2 && pad().l2 == 255);
        fake_push(lever, 0, -1); assert(after(11).ry == 255); fake_push(lever, 0, 0); after(11);
        g_ui = D1_UI_MODE_NONE;  // and back: the trigger that is still down throws nothing
        after(33); look_out(); for_ms(300); assert(!g_all && d1_vr_carry_layout(0)); release(grenade); for_ms(100);
        look_out(); press(grenade); for_ms(200); assert(g_all == D1VP_L1); fake_all_up(); for_ms(200);
        // the headset's own menu, closed with a hand on the gun: that grip holds nothing up
        K.at[left].position = (XrVector3f){left ? -0.14f : 0.14f, -0.40f, -0.54f}; after(200);
        press(left ? GRIP_R : GRIP_L); after(100);
        K.sync = XR_SESSION_NOT_FOCUSED; frame(); K.sync = XR_SUCCESS; after(33);
        press(fire); assert(after(33).buttons == D1VP_R2); fake_all_up(); after(100);
        press(left ? GRIP_L : GRIP_R); after(100);  // nor one that holds nothing
        K.sync = XR_SESSION_NOT_FOCUSED; frame(); K.sync = XR_SUCCESS; after(33);
        press(fire); assert(after(33).buttons == D1VP_R2); fake_all_up(); after(100);
    }
    // a sword, a vehicle, no picture for a while, a gun that can't be read: the first one. A hitch: nothing changes
    for (int how = 0; how < 6; how++) {
        play(0);
        g_away = how == 0 ? 1 : how == 1 ? 2 : 0;
        if (how == 2 || how == 3) g_no_picture = 1;
        if (how == 4) g_gun.known = 0;
        after(how == 2 ? 700 : how == 5 ? 7000 : how == 3 ? 1500 : how == 4 ? 5500 : 33);
        assert(d1_vr_carry_layout(0) == (how == 2 || how == 5));
        if (!d1_vr_carry_layout(0)) { press(GRIP_L); assert(after(22).buttons == D1VP_L1); release(GRIP_L); after(100); press(TRIGGER_L); assert(after(22).buttons == D1VP_L2); }
        g_away = g_no_picture = 0;
        g_gun.known = 1;
    }
    // asked for, or meant otherwise
    static const struct { const char *layout, *aim, *carry; int hands, told; } set[] = {{"hands", "", "", 1, 0}, {"buttons", "", "", 0, 0}, {"", "head", "", 0, 0}, {"", "", "0", 0, 0}, {"fists", "", "", 1, 1}};
    for (unsigned i = 0; i < sizeof set / sizeof *set; i++) {
        env("D1_VR_LAYOUT", set[i].layout); env("D1_VR_AIM", set[i].aim); env("D1_VR_CARRY", set[i].carry);
        play(0);
        assert(d1_vr_carry_layout(0) == set[i].hands && said("neither hands nor buttons") == set[i].told);
    }
    env("D1_VR_LAYOUT", ""); env("D1_VR_AIM", ""); env("D1_VR_CARRY", "");
    g_when = 777;
    atomic_store(&g_ready, 0);
    V.id = 0;
    env("D1_VR", "");
    fresh();
    assert(!d1_vr_carry_layout(0));
}

static void test_without(void) {
    PadState p;
    memset(&K, 0, sizeof K);
    K.no_actions = 1;
    begin(FAKE_TOUCH);
    assert(!in.ok && said("the runtime has no xrStringToPath") && !frame() && !d1_xrin_get(&p));
    memset(&K, 0, sizeof K);
    K.refuse_all = 1;
    begin(FAKE_TOUCH);
    assert(!in.ok && said("took none of the layouts") && !K.attached && !frame() && !d1_xrin_get(&p));
    memset(&K, 0, sizeof K);
    K.refuse = FAKE_INDEX;
    begin(FAKE_TOUCH);
    assert(in.ok && said("refused Valve Index") && said("controls ready: Oculus Touch, simple controller"));
    memset(&K, 0, sizeof K);
    env("D1_VR_INPUT", "0");
    begin(FAKE_TOUCH);
    assert(!in.ok && !K.set && !K.attached && said("D1_VR_INPUT=0") && !frame() && !K.syncs && !d1_xrin_get(&p));
    env("D1_VR_INPUT", "");
    d1_xrin_rumble(255, 255);  // the game's own, with nobody to feel it
    d1_xrin_stop();
}

int main(void) {
    test_buttons();
    test_sticks();
    test_stick_click();
    test_chords();
    test_accident();
    test_menu();
    test_everything_reachable();
    test_any_order();
    test_focus();
    test_beside_a_pad();
    test_rumble();
    test_kinds();
    test_hands();
    test_left_handed();
    test_shows();
    test_weapons();
    test_hands_layout();
    test_without();
    puts("xr_input_test: ok");
    return 0;
}
#endif

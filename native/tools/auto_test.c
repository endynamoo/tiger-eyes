// SPDX-License-Identifier: GPL-2.0-or-later
// Scripted runs (src/d1auto.c): the script's grammar, what counts as seen, the buttons, and how a run ends.
#undef NDEBUG
#include "../src/d1auto.c"
#include <assert.h>
#include <stdarg.h>

static char g_said[16384];
static pthread_mutex_t g_sm = PTHREAD_MUTEX_INITIALIZER;
static atomic_int g_shots, g_end = -1;
void d1_log(const char* fmt, ...) {
    char l[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(l, sizeof l - 1, fmt, ap);
    va_end(ap);
    l[n++] = '\n';
    pthread_mutex_lock(&g_sm);
    if (strlen(g_said) + (size_t)n < sizeof g_said) strncat(g_said, l, (size_t)n);
    pthread_mutex_unlock(&g_sm);
    d1_auto_log(0, l, (size_t)n);  // as loader.c does
}
void d1_shot_request(void) { atomic_fetch_add(&g_shots, 1); d1_log("[shot] saved a.png"); }  // as vk.c says it
// A Guardian who turns when the view is turned and walks where it looks
static _Atomic float g_yaw, g_pitch;
static float g_pos[3];
static double g_pos_t;
static atomic_int g_menu, g_known = 1, g_wall;
static _Atomic float g_cx, g_cy;
static PadState pad(void);
void d1_mouse_turn(float left, float up) { g_yaw = g_yaw + left; g_pitch = g_pitch + up; }
int d1_camera_facing(float f[3]) {
    f[0] = cosf(g_yaw) * cosf(g_pitch); f[1] = sinf(g_yaw) * cosf(g_pitch); f[2] = sinf(g_pitch);
    return g_known;
}
int d1_player_pos(float p[3]) {  // 40 units a second at full stick; asked by the script's thread only
    double t = auto_now(), dt = fmin(t - g_pos_t, 0.1);
    float ahead = (127.5f - (float)pad().ly) / 127.5f;
    g_pos_t = t;
    if (ahead > 0.1f && !g_wall) {
        g_pos[0] += cosf(g_yaw) * ahead * 40 * (float)dt;
        g_pos[1] += sinf(g_yaw) * ahead * 40 * (float)dt;
    }
    memcpy(p, g_pos, sizeof g_pos);
    return g_known;
}
static atomic_int g_device = D1_INPUT_DEV_KBM;
void d1_input_note_device(D1InputDevice d) { g_device = d; }
D1MouseUiMode d1_mouse_ui_mode(void) { return (D1MouseUiMode)g_menu; }
void d1_mouse_cursor_norm(float* x, float* y) { *x = g_cx; *y = g_cy; }
void d1_mouse_sync_cursor_norm(float x, float y) { g_cx = x; g_cy = y; }
void d1_end_process(int code) { atomic_store(&g_end, code); for (;;) sleep(1); }  // the program would be gone
void d1_exit_summary(int code) { d1_end_process(code); }

static int reads(const char* s, char* err) {
    char text[4096];
    snprintf(text, sizeof text, "%s", s);
    return parse(text, err, 200);
}
static void test_grammar(void) {
    char err[200];
    assert(reads("# a comment\r\n\r\nuntil 300 Entering state 'setup:orbit'  \r\n  tap cross+l1 5 60 a b\nnever x y\nwait 0.5\npress r2\npress l1+r1 2\n"
                 "hold right -0.5 1 2\nshot\nshot in orbit\nplay", err) && A.n == 10);
    assert(A.step[0].line == 3 && A.step[0].secs == 300 && !strcmp(A.step[0].text, "Entering state 'setup:orbit'"));
    assert(A.step[1].buttons == (0x4000 | 0x400) && A.step[1].every == 5 && A.step[1].secs == 60 && !strcmp(A.step[1].text, "a b"));
    assert(A.step[4].buttons == 0x200 && A.step[4].secs == 0.15 && A.step[5].secs == 2);
    assert(A.step[6].right && A.step[6].x == -0.5f && A.step[6].y == 1 && !strcmp(A.step[8].text, "in orbit"));
    static const struct { const char *text, *why; } bad[] = {
        {"", "no steps"}, {"# only this", "no steps"}, {"never x", "no steps"}, {"jump 3", "line 1: no such step"}, {"wait", "line 1: wait"},
        {"wait soon", "wait"}, {"wait 1 2", "wait"}, {"until 5", "until"}, {"until x y", "until"}, {"press x", "press"}, {"press cross+", "press"},
        {"press cross 1 2", "press"}, {"pad 1 - 0 0 0", "pad"}, {"pad 1 0 0 0 0", "pad"}, {"point 1.5 0", "point"}, {"turn 10", "turn"},
        {"walk 1 2", "walk"}, {"walk 1 2 3 0.1", "walk"}, {"walk 1 2 3 4 5", "walk"}, {"where now", "where"}, {"live\nwait 1", "line 2: live is the last"}, {"wait 1\nend", "line 2: end is for live"}, {"tap cross 0 5 x", "tap"}, {"hold up 0 0 1", "hold"}, {"hold left 2 0 1", "hold"}, {"wait 1\nplay\nwait 1", "line 3: play is the last"}};
    assert(reads("pad 2 l1+r2 0 -1 0.5 0\npad 1 - 1 0 0 0\npoint 0.25 1\nturn -90 10\nwalk -3.5 40 20\nwhere\nlive", err) && A.n == 7);
    assert(A.step[0].buttons == 0x600 && A.step[0].y == -1 && A.step[0].rx == 0.5f && !A.step[1].buttons && A.step[1].x == 1);
    assert(A.step[2].x == 0.25f && A.step[3].x == -90 && A.step[3].y == 10 && A.step[4].secs == 20 && A.step[6].op == OP_LIVE);
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) assert(!reads(bad[i].text, err) && strstr(err, bad[i].why));
}

static pthread_t start(const char* script) {
    char err[200];
    memset(A.part, 0, sizeof A.part);
    A.npart[0] = A.npart[1] = 0;
    A.lines = 0; A.never = -1; A.buttons = 0; A.stick[0] = A.stick[1] = 0;
    g_said[0] = 0;
    atomic_store(&g_shots, 0);
    atomic_store(&g_end, -1);
    assert(reads(script, err));
    atomic_store(&g_on, 1);
    pthread_t t;
    assert(!pthread_create(&t, NULL, auto_thread, NULL));
    return t;
}
static void game(const char* s) { d1_auto_log(1, s, strlen(s)); }
static PadState pad(void) {
    PadState p = {0, 0x80, 0x80, 0x80, 0x80, 0, 0};
    d1_auto_pad(&p);
    return p;
}
static int wait_buttons(u32 b, double secs) {
    for (double end = auto_now() + secs; auto_now() < end; usleep(1000)) if (pad().buttons == b) return 1;
    return 0;
}
static int ends(pthread_t t) {
    pthread_detach(t);
    for (double end = auto_now() + 20; atomic_load(&g_end) == -1 && auto_now() < end; usleep(1000)) {}
    return atomic_load(&g_end);
}

static void test_runs(void) {
    // a line in pieces, lines that came early, buttons and sticks at the right time
    pthread_t t = start("until 5 state 'title'\nwait 0.2\nuntil 5 early\ntap cross 0.05 5 at orbit\nhold right 1 -1 0.3\npress l2+r2 0.3\nshot x\n");
    game("Entering sta");
    d1_log("[vk] something else");
    game("te 'title'\nearly bird\nand more\n");
    assert(wait_buttons(0x4000, 3) && wait_buttons(0, 1) && wait_buttons(0x4000, 3));  // pressed, let go, pressed again
    game("now at orbit\n");
    double end = auto_now() + 3;
    while (pad().rx != 255 && auto_now() < end) usleep(1000);
    assert(pad().rx == 255 && pad().ry == 0 && pad().lx == 0x80);
    assert(wait_buttons(0x300, 3) && pad().l2 == 255 && pad().r2 == 255);
    assert(ends(t) == 0 && strstr(g_said, "[auto] PASS") && atomic_load(&g_shots) == 1);
    PadState p = pad();
    assert(!p.buttons && p.rx == 0x80);

    // too late; our own lines, which quote the text, don't count
    t = start("until 0.3 never said\n");
    assert(ends(t) == FAILED && strstr(g_said, "FAIL at line 1") && atomic_load(&g_shots) == 1);
    // a text from before the last one that was met is old news
    t = start("until 5 two\nuntil 0.3 one\n");
    game("one\ntwo\n");
    assert(ends(t) == FAILED && strstr(g_said, "FAIL at line 2"));
    // but not when it comes again, however the two are mixed
    t = start("until 5 one\nuntil 5 two\nuntil 5 one\n");
    game("one\ntwo\none\n");
    assert(ends(t) == 0);
    // never: at once, in the middle of a wait
    t = start("wait 30\nnever graphics card stopped\n");
    usleep(50000);
    double t0 = auto_now();
    game("the graphics card stopped responding\n");
    assert(ends(t) == FAILED && auto_now() - t0 < 5 && strstr(g_said, "FAIL at line 2") && strstr(g_said, "was logged"));
    // a line longer than the buffer
    t = start("until 5 tail\n");
    char* big = malloc(5000);
    memset(big, 'x', 5000);
    d1_auto_log(1, big, 5000);
    free(big);
    game("the tail\n");
    assert(ends(t) == 0);
    // play: no end
    t = start("wait 0.05\nplay\n");
    pthread_join(t, NULL);
    assert(atomic_load(&g_end) == -1 && !strstr(g_said, "PASS"));
}

static void test_guardian(void) {
    g_yaw = 3.0f; g_pitch = 0; g_menu = D1_UI_MODE_NONE;  // over the seam of the circle
    pthread_t t = start("turn -30 20\npad 0.3 r2 0 -1 1 0\nwhere\n");
    g_device = D1_INPUT_DEV_KBM;  // the player has touched the mouse
    assert(!pad().buttons && g_device == D1_INPUT_DEV_KBM);  // nothing held: still the player's
    double end = auto_now() + 5;
    while (pad().rx != 255 && auto_now() < end) usleep(1000);
    assert(g_device == D1_INPUT_DEV_GAMEPAD);
    assert(pad().buttons == 0x200 && pad().ly == 0 && pad().rx == 255 && pad().r2 == 255);
    assert(ends(t) == 0 && fabsf(g_yaw - (3.0f + 30 * k_deg)) < 0.01f && fabsf(g_pitch - 20 * k_deg) < 0.01f);
    assert(strstr(g_said, "menu none, at ") && strstr(g_said, "facing -158") && pad().ly == 0x80);

    g_yaw = 0; memset(g_pos, 0, sizeof g_pos);
    t = start("walk -10 -20 10\n");  // behind it
    assert(ends(t) == 0 && hypotf(g_pos[0] + 10, g_pos[1] + 20) < 1.6f && pad().ly == 0x80);
    t = start("walk 25 25 10 8\n");
    assert(ends(t) == 0 && hypotf(g_pos[0] - 25, g_pos[1] - 25) < 8 && hypotf(g_pos[0] - 25, g_pos[1] - 25) > 3);  // as near as was asked, no nearer
    g_wall = 1;
    t = start("walk 30 0 0.5\n");
    assert(ends(t) == FAILED && strstr(g_said, "still ") && pad().ly == 0x80);
    g_wall = 0;
    g_known = 0;
    t = start("turn 5 0\n");
    assert(ends(t) == FAILED && strstr(g_said, "isn't known"));
    g_known = 1;
    t = start("point 0.5 0.5\n");
    assert(ends(t) == FAILED && strstr(g_said, "no menu with a cursor"));
}

static char g_dir[300];
static void send(const char* lines) {
    char path[400];
    snprintf(path, sizeof path, "%s/steps.txt", g_dir);
    FILE* f = fopen(path, "ab");
    assert(f && fputs(lines, f) >= 0 && !fclose(f));
}
static const char* answers(const char* until) {  // all of them, once `until` is there
    static char all[8192];
    char path[400];
    snprintf(path, sizeof path, "%s/answers.txt", g_dir);
    for (double end = auto_now() + 10; auto_now() < end; usleep(2000)) {
        FILE* f = fopen(path, "rb");
        if (!f) continue;
        all[fread(all, 1, sizeof all - 1, f)] = 0;
        fclose(f);
        if (strstr(all, until)) return all;
    }
    fprintf(stderr, "no \"%s\" in:\n%s\n", until, all);
    assert(!"answered");
    return all;
}
static pthread_t start_live(const char* script) {
    char path[400];
    snprintf(path, sizeof path, "%s/steps.txt", g_dir); remove(path);
    snprintf(path, sizeof path, "%s/answers.txt", g_dir); remove(path);
    return start(script);
}
static void test_live(void) {
    static char env[] = "D1_AUTO_LIVE=build/check";
    putenv(env);
    snprintf(g_dir, sizeof g_dir, "%s", getenv("D1_AUTO_LIVE"));
    g_menu = D1_UI_MODE_CURSOR;
    pthread_t t = start_live("never card stopped\nuntil 5 up\nlive\n");
    game("up\n");
    answers("0 ok ready\n");
    send("1 poi");
    usleep(60000);
    send("nt 0.25 0.75\n2 where\r\n3 shot here\n");  // a line that came in two pieces
    const char* a = answers("3 ok a.png\n");
    assert(strstr(a, "1 ok\n") && strstr(a, "2 ok menu cursor, cursor 0.250 0.750"));
    // one that fails ends its batch, and not the run
    send("4 until 0.1 never said\n5 press cross\n");
    a = answers("5 no skipped\n");
    assert(strstr(a, "4 no \"never said\" was not logged in time\n"));
    // a line that is no step: nothing of its batch is done
    send("6 press cross\n7 jump\n8 shot\n");
    a = answers("6 no skipped\n");
    assert(strstr(a, "7 no line 2: no such step: jump\n") && strstr(a, "8 no skipped\n") && atomic_load(&g_shots) == 1);
    send("9 never x\n");
    answers("9 no that step is for scripts\n");
    // what is logged during an earlier step of the batch counts for a later one
    send("10 wait 0.3\n11 until 1 meanwhile\n");
    usleep(150000);
    game("meanwhile\n");
    answers("11 ok\n");
    assert(atomic_load(&g_end) == -1);
    send("12 end\n");
    assert(ends(t) == 0 && strstr(answers("12 ok\n"), "12 ok\n") && strstr(g_said, "[auto] PASS"));

    t = start_live("never card stopped\nlive\n");
    answers("0 ok ready\n");
    send("1 wait 30\n");
    usleep(100000);
    game("the card stopped\n");
    assert(ends(t) == FAILED && strstr(answers("1 no"), "1 no the run is over"));
}

int main(void) {
    assert(!d1_auto_on() && !pad().buttons);
    test_grammar();
    test_runs();
    test_guardian();
    test_live();
    puts("auto_test: ok");
    return 0;
}

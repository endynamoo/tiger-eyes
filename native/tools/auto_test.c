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
void d1_shot_request(void) { atomic_fetch_add(&g_shots, 1); }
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
        {"press cross 1 2", "press"}, {"tap cross 0 5 x", "tap"}, {"hold up 0 0 1", "hold"}, {"hold left 2 0 1", "hold"}, {"wait 1\nplay\nwait 1", "line 3: play is the last"}};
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

int main(void) {
    assert(!d1_auto_on() && !pad().buttons);
    test_grammar();
    test_runs();
    puts("auto_test: ok");
    return 0;
}

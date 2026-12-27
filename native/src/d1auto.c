// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: a run that plays itself from a script (D1_AUTO=<file>).
//
// One step a line, one after the other. Times are seconds; TEXT is the rest of the line, looked for in the log (our lines
// and the game's own); # starts a comment line.
//
//   until SECS TEXT               go on when TEXT is logged; the run fails if that takes longer than SECS
//   tap BUTTONS EVERY SECS TEXT   press BUTTONS every EVERY seconds until TEXT is logged, for at most SECS
//   never TEXT                    from the start of the run: it fails as soon as TEXT is logged
//   wait SECS
//   press BUTTONS [SECS]          default 0.15; several at once: l1+r1
//   hold left|right X Y SECS      a stick, -1 to 1; right and down are positive
//   shot [NAME]                   a screenshot, as F12 takes it
//   play                          the last step: the game goes on, and is the player's
//
// BUTTONS: cross circle square triangle l1 r1 l2 r2 l3 r3 options touchpad up down left right
//
// until and tap also count a TEXT that came while an earlier step was still running, but not one from before the last
// until or tap that was met. At the end the run stops with exit code 0, and "[auto] PASS" in the log; a step that fails takes a
// screenshot and stops it with 3 and "[auto] FAIL". The buttons go in where the game reads its controller, so the window needs
// neither focus nor a controller, and a player's own input still works beside it.
#include "d1auto.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { OP_UNTIL, OP_TAP, OP_NEVER, OP_WAIT, OP_PRESS, OP_HOLD, OP_SHOT, OP_PLAY };
enum { MAX_STEPS = 256, SEEN = 32, LINE = 1024, FAILED = 3 };
typedef struct {
    int op, line;
    double secs, every;
    u32 buttons;
    int right;       // hold: the stick
    float x, y;
    char text[200];  // to look for; shot: its name
    unsigned long long seen[SEEN];  // the numbers of the log lines that had it, the newest SEEN
    unsigned nseen;
} Step;

static struct {
    pthread_mutex_t m;
    Step step[MAX_STEPS];
    int n;
    unsigned long long lines;  // logged so far
    int never;                 // the step whose text must not come, and came; -1
    char part[2][LINE];        // a line not finished yet, by source
    size_t npart[2];
    u32 buttons;               // held now
    int stick[2];
    float x[2], y[2];
} A = {.m = PTHREAD_MUTEX_INITIALIZER, .never = -1};
static atomic_int g_on;

static const struct { const char* name; u32 bit; } k_buttons[] = {
    {"l3", 2}, {"r3", 4}, {"options", 8}, {"up", 0x10}, {"right", 0x20}, {"down", 0x40}, {"left", 0x80}, {"l2", 0x100}, {"r2", 0x200},
    {"l1", 0x400}, {"r1", 0x800}, {"triangle", 0x1000}, {"circle", 0x2000}, {"cross", 0x4000}, {"square", 0x8000}, {"touchpad", 0x100000}};

static double auto_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

// ---- reading the script ----
static char* word(char** at) {  // the next word of the line, or NULL
    char* w = *at + strspn(*at, " \t");
    if (!*w) return NULL;
    char* end = w + strcspn(w, " \t");
    *at = end;
    if (*end) { *end = 0; *at = end + 1; }
    return w;
}
static int number(char** at, double lo, double hi, double* out) {
    char *w = word(at), *end;
    if (!w) return 0;
    *out = strtod(w, &end);
    return !*end && *out >= lo && *out <= hi;
}
static int buttons(char** at, u32* out) {
    char* w = word(at);
    *out = 0;
    while (w && *w) {
        size_t n = strcspn(w, "+");
        u32 bit = 0;
        for (unsigned i = 0; i < sizeof k_buttons / sizeof *k_buttons; i++)
            if (strlen(k_buttons[i].name) == n && !strncmp(k_buttons[i].name, w, n)) bit = k_buttons[i].bit;
        if (!bit) return 0;
        *out |= bit;
        w += n;
        if (*w == '+' && !*++w) return 0;
    }
    return *out != 0;
}
static int rest(char* at, char* out, size_t n) {
    at += strspn(at, " \t");
    size_t len = strlen(at);
    while (len && strchr(" \t\r", at[len - 1])) len--;
    if (!len || len >= n) return 0;
    memcpy(out, at, len);
    out[len] = 0;
    return 1;
}
// 0 and what is wrong, or 1. text is taken apart.
static int parse(char* text, char* err, size_t nerr) {
    int line = 0, acts = 0;
    A.n = 0;
    for (char *l = text, *next; l; l = next) {
        next = strchr(l, '\n');
        if (next) *next++ = 0;
        line++;
        l[strcspn(l, "\r")] = 0;
        char* at = l;
        while (*at == ' ' || *at == '\t') at++;
        if (!*at || *at == '#') continue;
        char* op = word(&at);
        if (A.n == MAX_STEPS) { snprintf(err, nerr, "line %d: more than %d steps", line, MAX_STEPS); return 0; }
        if (A.n && A.step[A.n - 1].op == OP_PLAY) { snprintf(err, nerr, "line %d: play is the last step", line); return 0; }
        Step* s = &A.step[A.n];
        *s = (Step){.line = line};
        double x = 0, y = 0;
        int ok;
        if (!strcmp(op, "until")) s->op = OP_UNTIL, ok = number(&at, 0, 86400, &s->secs) && rest(at, s->text, sizeof s->text);
        else if (!strcmp(op, "tap")) s->op = OP_TAP, ok = buttons(&at, &s->buttons) && number(&at, 0.05, 3600, &s->every) && number(&at, 0, 86400, &s->secs) && rest(at, s->text, sizeof s->text);
        else if (!strcmp(op, "never")) s->op = OP_NEVER, ok = rest(at, s->text, sizeof s->text);
        else if (!strcmp(op, "wait")) s->op = OP_WAIT, ok = number(&at, 0, 86400, &s->secs) && !word(&at);
        else if (!strcmp(op, "press")) {
            s->op = OP_PRESS; s->secs = 0.15;
            ok = buttons(&at, &s->buttons) && (!at[strspn(at, " \t")] || (number(&at, 0.01, 600, &s->secs) && !word(&at)));
        } else if (!strcmp(op, "hold")) {
            char* w = word(&at);
            s->op = OP_HOLD; s->right = w && !strcmp(w, "right");
            ok = w && (s->right || !strcmp(w, "left")) && number(&at, -1, 1, &x) && number(&at, -1, 1, &y) && number(&at, 0.01, 600, &s->secs) && !word(&at);
            s->x = (float)x; s->y = (float)y;
        } else if (!strcmp(op, "shot")) { s->op = OP_SHOT; ok = 1; rest(at, s->text, sizeof s->text); }
        else if (!strcmp(op, "play")) s->op = OP_PLAY, ok = !word(&at);
        else { snprintf(err, nerr, "line %d: no such step: %s", line, op); return 0; }
        if (!ok) { snprintf(err, nerr, "line %d: %s is not written as d1auto.c says", line, op); return 0; }
        acts += s->op != OP_NEVER;
        A.n++;
    }
    if (!acts) { snprintf(err, nerr, "it has no steps"); return 0; }
    return 1;
}

// ---- the log ----
static void line_done(const char* l) {  // under A.m
    if (!strncmp(l, "[auto]", 6)) return;  // ours: they quote the texts
    A.lines++;
    for (int i = 0; i < A.n; i++) {
        Step* s = &A.step[i];
        if ((s->op != OP_UNTIL && s->op != OP_TAP && s->op != OP_NEVER) || !strstr(l, s->text)) continue;
        if (s->op == OP_NEVER) { if (A.never < 0) A.never = i; }
        else s->seen[s->nseen++ % SEEN] = A.lines;
    }
}
void d1_auto_log(int source, const char* text, size_t n) {
    if (!d1_auto_on()) return;
    source = !!source;
    pthread_mutex_lock(&A.m);
    char* part = A.part[source];
    for (size_t i = 0; i < n; i++) {
        if (text[i] != '\n' && A.npart[source] < LINE - 1) { part[A.npart[source]++] = text[i] ? text[i] : ' '; continue; }
        part[A.npart[source]] = 0;
        line_done(part);
        A.npart[source] = 0;
        if (text[i] != '\n') part[A.npart[source]++] = text[i];  // a longer line is looked at in pieces
    }
    pthread_mutex_unlock(&A.m);
}

// ---- the controller ----
void d1_auto_pad(PadState* p) {
    if (!d1_auto_on()) return;
    pthread_mutex_lock(&A.m);
    p->buttons |= A.buttons;
    if (A.buttons & 0x100) p->l2 = 255;
    if (A.buttons & 0x200) p->r2 = 255;
    if (A.stick[0]) { p->lx = (u8)(127.5f + A.x[0] * 127.5f); p->ly = (u8)(127.5f + A.y[0] * 127.5f); }
    if (A.stick[1]) { p->rx = (u8)(127.5f + A.x[1] * 127.5f); p->ry = (u8)(127.5f + A.y[1] * 127.5f); }
    pthread_mutex_unlock(&A.m);
}

// ---- the run ----
static int broke(void) {  // a text that must never come has come
    pthread_mutex_lock(&A.m);
    int i = A.never;
    pthread_mutex_unlock(&A.m);
    return i;
}
static int pause_for(double secs) {  // 0: a never was broken
    for (double end = auto_now() + secs; auto_now() < end; usleep(5000))
        if (broke() >= 0) return 0;
    return broke() < 0;
}
static void hold(u32 b, int stick, float x, float y, int on) {
    pthread_mutex_lock(&A.m);
    A.buttons = on ? b : 0;
    if (stick >= 0) { A.stick[stick] = on; A.x[stick] = x; A.y[stick] = y; }
    pthread_mutex_unlock(&A.m);
}
static int press(u32 b, double secs) {
    hold(b, -1, 0, 0, 1);
    int ok = pause_for(secs);
    hold(0, -1, 0, 0, 0);
    return ok;
}
// The first line after *mark that had the step's text; *mark moves there.
static int met(const Step* s, unsigned long long* mark) {
    unsigned long long first = 0;
    pthread_mutex_lock(&A.m);
    for (unsigned i = 0; i < s->nseen && i < SEEN; i++)
        if (s->seen[i] > *mark && (!first || s->seen[i] < first)) first = s->seen[i];
    pthread_mutex_unlock(&A.m);
    if (first) *mark = first;
    return first != 0;
}
static const Step* run(void) {  // the step that failed, or NULL
    unsigned long long mark = 0;
    for (int i = 0; i < A.n; i++) {
        const Step* s = &A.step[i];
        double t0 = auto_now(), next = t0;
        int ok = 1;
        switch (s->op) {
        case OP_NEVER: continue;
        case OP_UNTIL: case OP_TAP:
            d1_log("[auto] line %d: %s \"%s\", up to %g s", s->line, s->op == OP_TAP ? "pressing until" : "waiting for", s->text, s->secs);
            while (ok && !met(s, &mark)) {
                double t = auto_now();
                if (t - t0 >= s->secs) return s;
                if (s->op == OP_TAP && t >= next) {
                    ok = press(s->buttons, 0.15);
                    next = fmax(t + s->every, auto_now() + 0.1);  // let go in between, or the game sees one long press
                }
                else ok = pause_for(0.02);
            }
            if (ok) d1_log("[auto] line %d: seen after %.1f s", s->line, auto_now() - t0);
            break;
        case OP_WAIT: ok = pause_for(s->secs); break;
        case OP_PRESS: ok = press(s->buttons, s->secs); break;
        case OP_HOLD:
            hold(0, s->right, s->x, s->y, 1);
            ok = pause_for(s->secs);
            hold(0, s->right, 0, 0, 0);
            break;
        case OP_SHOT:
            d1_log("[auto] line %d: screenshot %s", s->line, s->text);
            d1_shot_request();
            ok = pause_for(1);  // one at a time
            break;
        case OP_PLAY: d1_log("[auto] line %d: the script is done, the game is the player's", s->line); return NULL;
        }
        if (!ok) return &A.step[broke()];
    }
    return NULL;
}
static void* auto_thread(void* arg) {
    (void)arg;
    double t0 = auto_now();
    const Step* bad = run();
    if (!bad && A.step[A.n - 1].op == OP_PLAY) return NULL;
    if (bad) {
        d1_log("[auto] FAIL at line %d after %.0f s: \"%s\" %s", bad->line, auto_now() - t0, bad->text, bad->op == OP_NEVER ? "was logged" : "was not logged in time");
        d1_shot_request();
        usleep(1500000);
    } else d1_log("[auto] PASS in %.0f s", auto_now() - t0);
    d1_exit_summary(bad ? FAILED : 0);
}

int d1_auto_on(void) { return atomic_load_explicit(&g_on, memory_order_relaxed); }

void d1_auto_start(void) {
    const char* path = getenv("D1_AUTO");
    if (!path || !*path) return;
    static char text[65536];
    char err[200] = "it can't be read";
    FILE* f = fopen(path, "rb");
    size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    int whole = f && feof(f);
    if (f) fclose(f);
    text[n] = 0;
    pthread_t t;
    if (!whole || !parse(text, err, sizeof err)) {  // a test that quietly ran without its script would pass for nothing
        d1_log("[auto] FAIL: the script D1_AUTO names is no good: %s", err);
        d1_end_process(FAILED);
    }
    atomic_store(&g_on, 1);
    if (pthread_create(&t, NULL, auto_thread, NULL)) { d1_log("[auto] FAIL: no thread"); d1_end_process(FAILED); }
    pthread_detach(t);
    d1_log("[auto] this run plays itself: %d steps", A.n);
}

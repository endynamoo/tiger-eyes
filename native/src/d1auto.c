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
//   pad SECS BUTTONS LX LY RX RY  buttons (- for none) and both sticks together: run, turn and fire
//   point X Y                     a menu's cursor, 0 to 1 across and down the picture
//   turn RIGHT UP                 the view by so many degrees; fails if it doesn't get there
//   walk X Y SECS [NEAR]          straight to a place on the ground, in the game's own units, within NEAR of it (1.5); fails if not there in time
//   where                         logs the kind of menu that is open, its cursor, the Guardian's place, and where the view faces
//   shot [NAME]                   a screenshot, as F12 takes it
//   play                          the last step: the game goes on, and is the player's
//   live                          the last step: the steps after it come one at a time while the game runs (below)
//
// BUTTONS: cross circle square triangle l1 r1 l2 r2 l3 r3 options touchpad up down left right
//
// until and tap also count a TEXT that came while an earlier step was still running, but not one from before the last
// until or tap that was met. At the end the run stops with exit code 0, and "[auto] PASS" in the log; a step that fails takes a
// screenshot and stops it with 3 and "[auto] FAIL". The buttons go in where the game reads its controller, so the window needs
// neither focus nor a controller, and a player's own input still works beside it.
//
// live reads D1_AUTO_LIVE/steps.txt as it grows: lines of an id and a step, from tools/ps4_setup/d1-pilot.py. Each is answered in
// answers.txt: the id, ok or no, and what there is to say. A step that fails ends its batch (the lines found together), not the
// run. The step `end` ends that, as passed. never still holds.
#include "d1auto.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ui.h"

enum { OP_UNTIL, OP_TAP, OP_NEVER, OP_WAIT, OP_PRESS, OP_HOLD, OP_PAD, OP_POINT, OP_TURN, OP_WALK, OP_WHERE, OP_SHOT, OP_PLAY, OP_LIVE, OP_END };
enum { MAX_STEPS = 256, MAX_LIVE = 32, SEEN = 32, LINE = 1024, FAILED = 3 };
static const float k_deg = 0.017453292f;
typedef struct {
    int op, line;
    double secs, every;
    u32 buttons;
    int right;       // hold: the stick
    float x, y;      // hold, point, turn, walk; pad: the left stick
    float rx, ry;    // pad: the right one; walk: rx is how near
    char text[200];  // to look for; shot: its name
    unsigned long long seen[SEEN];  // the numbers of the log lines that had it, the newest SEEN
    unsigned nseen;
} Step;

static struct {
    pthread_mutex_t m;
    Step step[MAX_STEPS + MAX_LIVE];
    int n;
    unsigned long long lines;  // logged so far
    int never;                 // the step whose text must not come, and came; -1
    char part[2][LINE];        // a line not finished yet, by source
    size_t npart[2];
    u32 buttons;               // held now
    int stick[2];
    float x[2], y[2];
    unsigned shots;            // screenshots saved, and the last one's file name
    char shot[80];
} A = {.m = PTHREAD_MUTEX_INITIALIZER, .never = -1};
static atomic_int g_on;
static char g_why[240];        // what was wrong with the step that failed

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
// One line, which is taken apart. 1: a step. 0: nothing in it. -1: err says what is wrong.
static int parse_line(char* l, int line, Step* s, char* err, size_t nerr) {
    char* at = l;
    while (*at == ' ' || *at == '\t') at++;
    if (!*at || *at == '#') return 0;
    char* op = word(&at);
    *s = (Step){.line = line};
    double x = 0, y = 0, rx = 0, ry = 0;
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
    } else if (!strcmp(op, "pad")) {
        s->op = OP_PAD;
        ok = number(&at, 0.01, 600, &s->secs);
        at += strspn(at, " \t");
        if (at[0] == '-' && (at[1] == ' ' || at[1] == '\t')) at++;
        else ok = ok && buttons(&at, &s->buttons);
        ok = ok && number(&at, -1, 1, &x) && number(&at, -1, 1, &y) && number(&at, -1, 1, &rx) && number(&at, -1, 1, &ry) && !word(&at);
    } else if (!strcmp(op, "point")) s->op = OP_POINT, ok = number(&at, 0, 1, &x) && number(&at, 0, 1, &y) && !word(&at);
    else if (!strcmp(op, "turn")) s->op = OP_TURN, ok = number(&at, -180, 180, &x) && number(&at, -170, 170, &y) && !word(&at);
    else if (!strcmp(op, "walk")) s->op = OP_WALK, ok = number(&at, -1e5, 1e5, &x) && number(&at, -1e5, 1e5, &y) && number(&at, 0.1, 600, &s->secs) &&
        (rx = 1.5, !at[strspn(at, " \t")] || (number(&at, 0.2, 50, &rx) && !word(&at)));
    else if (!strcmp(op, "where")) s->op = OP_WHERE, ok = !word(&at);
    else if (!strcmp(op, "shot")) { s->op = OP_SHOT; ok = 1; rest(at, s->text, sizeof s->text); }
    else if (!strcmp(op, "play")) s->op = OP_PLAY, ok = !word(&at);
    else if (!strcmp(op, "live")) s->op = OP_LIVE, ok = !word(&at);
    else if (!strcmp(op, "end")) s->op = OP_END, ok = !word(&at);
    else { snprintf(err, nerr, "line %d: no such step: %.60s", line, op); return -1; }
    s->x = (float)x; s->y = (float)y; s->rx = (float)rx; s->ry = (float)ry;
    if (!ok) { snprintf(err, nerr, "line %d: %s is not written as d1auto.c says", line, op); return -1; }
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
        if (A.n == MAX_STEPS) { snprintf(err, nerr, "line %d: more than %d steps", line, MAX_STEPS); return 0; }
        Step* s = &A.step[A.n];
        int got = parse_line(l, line, s, err, nerr);
        if (got < 0) return 0;
        if (!got) continue;
        int last = A.n ? A.step[A.n - 1].op : OP_WAIT;
        if (last == OP_PLAY || last == OP_LIVE) { snprintf(err, nerr, "line %d: %s is the last step", line, last == OP_PLAY ? "play" : "live"); return 0; }
        if (s->op == OP_END) { snprintf(err, nerr, "line %d: end is for live steps: a script ends by itself", line); return 0; }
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
    if (!strncmp(l, "[shot] saved ", 13)) { A.shots++; snprintf(A.shot, sizeof A.shot, "%s", l + 13); }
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
    // In play the last device used has the buttons: after a touch of the mouse, the keyboard's would clear ours (d1mouse.c).
    if (A.buttons || A.stick[0] || A.stick[1]) d1_input_note_device(D1_INPUT_DEV_GAMEPAD);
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
static void let_go(void) {
    pthread_mutex_lock(&A.m);
    A.buttons = 0;
    A.stick[0] = A.stick[1] = 0;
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

// ---- seeing where it is ----
static float wrap(float a) { return a - 2 * (float)M_PI * roundf(a / (2 * (float)M_PI)); }
static int facing(float* yaw, float* pitch) {  // radians: left and up are positive
    float f[3];
    if (!d1_camera_facing(f)) return 0;
    *yaw = atan2f(f[1], f[0]);
    *pitch = asinf(fmaxf(-1, fminf(1, f[2])));
    return 1;
}
static void where(char* out, size_t n) {
    static const char* const k_menu[] = {[D1_UI_MODE_NONE] = "none", [D1_UI_MODE_CURSOR] = "cursor", [D1_UI_MODE_MODAL] = "popup", [D1_UI_MODE_PROMPT] = "prompt"};
    D1MouseUiMode mode = d1_mouse_ui_mode();
    float p[3], yaw, pitch, cx, cy;
    int k = snprintf(out, n, "menu %s", k_menu[mode]);
    if (mode == D1_UI_MODE_CURSOR) {
        d1_mouse_cursor_norm(&cx, &cy);
        k += snprintf(out + k, n - (size_t)k, ", cursor %.3f %.3f", cx, cy);
    }
    if (d1_player_pos(p)) k += snprintf(out + k, n - (size_t)k, ", at %.2f %.2f %.2f", p[0], p[1], p[2]);
    if (facing(&yaw, &pitch)) snprintf(out + k, n - (size_t)k, ", facing %.1f up %.1f", yaw / k_deg, pitch / k_deg);
}

// Each of these: 1 done, 0 not (g_why says it), -1 a never was broken.
static int turn(float right, float up) {
    float yaw, pitch;
    if (!facing(&yaw, &pitch)) { snprintf(g_why, sizeof g_why, "the view's direction isn't known here"); return 0; }
    float to_yaw = yaw - right * k_deg, to_pitch = fmaxf(-1.45f, fminf(1.45f, pitch + up * k_deg));  // the game's own stop is at 1.49
    for (double end = auto_now() + 4; auto_now() < end;) {
        if (!facing(&yaw, &pitch)) break;
        float dy = wrap(to_yaw - yaw), dp = to_pitch - pitch;
        if (fabsf(dy) < 0.3f * k_deg && fabsf(dp) < 0.3f * k_deg) return 1;
        d1_mouse_turn(dy * 0.4f, dp * 0.4f);  // what is asked for shows a few frames later: a part at a time doesn't overshoot
        if (!pause_for(0.05)) return -1;
    }
    snprintf(g_why, sizeof g_why, "the view did not get there");
    return 0;
}
static int walk(float x, float y, double secs, float near) {
    float p[3], yaw, pitch, left = 0;
    int ok = 0;
    snprintf(g_why, sizeof g_why, "the Guardian's place isn't known here");
    for (double end = auto_now() + secs; auto_now() < end;) {
        if (!d1_player_pos(p) || !facing(&yaw, &pitch)) break;
        left = hypotf(x - p[0], y - p[1]);
        snprintf(g_why, sizeof g_why, "still %.1f away, at %.2f %.2f %.2f", left, p[0], p[1], p[2]);
        if (left < near) { ok = 1; break; }
        float off = wrap(atan2f(y - p[1], x - p[0]) - yaw);
        d1_mouse_turn(off * 0.3f, -pitch * 0.3f);
        // slower for the last step, or it goes past; and not on until it looks there
        hold(0, 0, 0, fabsf(off) >= 0.6f ? 0.0f : left < 1.2f ? -0.6f : -1.0f, 1);
        if (!pause_for(0.05)) { ok = -1; break; }
    }
    let_go();
    return ok;
}
static int picture(char* said, size_t n) {
    pthread_mutex_lock(&A.m);
    unsigned was = A.shots;
    pthread_mutex_unlock(&A.m);
    d1_shot_request();
    for (double end = auto_now() + 5; auto_now() < end;) {  // one at a time
        if (!pause_for(0.02)) return -1;
        pthread_mutex_lock(&A.m);
        int saved = A.shots != was;
        if (saved) snprintf(said, n, "%s", A.shot);
        pthread_mutex_unlock(&A.m);
        if (saved) return 1;
    }
    snprintf(g_why, sizeof g_why, "no screenshot was saved");
    return 0;
}

// ---- the steps ----
static int step_do(const Step* s, unsigned long long* mark, char* said, size_t nsaid) {
    double t0 = auto_now(), next = t0;
    int ok = 1;
    *said = 0;
    switch (s->op) {
    case OP_UNTIL: case OP_TAP:
        d1_log("[auto] line %d: %s \"%s\", up to %g s", s->line, s->op == OP_TAP ? "pressing until" : "waiting for", s->text, s->secs);
        while (ok && !met(s, mark)) {
            double t = auto_now();
            if (t - t0 >= s->secs) { snprintf(g_why, sizeof g_why, "\"%s\" was not logged in time", s->text); return 0; }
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
        let_go();
        break;
    case OP_PAD:
        hold(s->buttons, 0, s->x, s->y, 1);
        hold(s->buttons, 1, s->rx, s->ry, 1);
        ok = pause_for(s->secs);
        let_go();
        break;
    case OP_POINT:
        if (d1_mouse_ui_mode() != D1_UI_MODE_CURSOR) { snprintf(g_why, sizeof g_why, "no menu with a cursor is open"); return 0; }
        d1_mouse_sync_cursor_norm(s->x, s->y);
        ok = pause_for(0.15);  // the menu takes it at its next frame, and marks what is under it
        break;
    case OP_TURN: return turn(s->x, s->y);
    case OP_WALK: return walk(s->x, s->y, s->secs, s->rx);
    case OP_WHERE:
        where(said, nsaid);
        d1_log("[auto] line %d: %s", s->line, said);
        break;
    case OP_SHOT:
        d1_log("[auto] line %d: screenshot %s", s->line, s->text);
        return picture(said, nsaid);
    }
    return ok ? 1 : -1;
}

// ---- steps that come while the game runs ----
static void answer(const char* id, int ok, const char* said) {
    char path[700];
    snprintf(path, sizeof path, "%s/answers.txt", getenv("D1_AUTO_LIVE"));
    FILE* f = fopen(path, "ab");
    if (!f) { d1_log("[auto] live: the answers can't be written"); return; }
    fprintf(f, "%s %s%s%s\n", id, ok > 0 ? "ok" : "no", *said ? " " : "", said);
    fclose(f);
}
// The whole lines after *at, which moves past them.
static size_t new_lines(const char* path, long* at, char* text, size_t cap) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fseek(f, *at, SEEK_SET) ? 0 : fread(text, 1, cap - 1, f);
    fclose(f);
    if (n == cap - 1 && !memchr(text, '\n', n)) { *at += (long)n; n = 0; }  // no step is that long
    while (n && text[n - 1] != '\n') n--;
    text[n] = 0;
    *at += (long)n;
    return n;
}
static const Step* live(unsigned long long* mark) {
    static char text[4096], id[MAX_LIVE][24];
    static Step batch[MAX_LIVE];
    char path[700], said[240];
    int base = A.n;
    long at = 0;
    snprintf(path, sizeof path, "%s/steps.txt", getenv("D1_AUTO_LIVE"));
    d1_log("[auto] live: ready for steps");
    answer("0", 1, "ready");
    for (;;) {
        if (!pause_for(0.02)) return &A.step[broke()];
        if (!new_lines(path, &at, text, sizeof text)) continue;
        int n = 0, bad = 0, line = 0;
        for (char *l = text, *next; *l; l = next) {
            next = strchr(l, '\n');
            *next++ = 0;
            l[strcspn(l, "\r")] = 0;
            char* w = word(&l);
            if (!w) continue;
            char name[24];
            snprintf(name, sizeof name, "%s", w);
            line++;
            // a batch with a line that is no step isn't begun: what comes after it was meant to follow it
            int got = bad ? 0 : n == MAX_LIVE ? -1 : parse_line(l, line, &batch[n], said, sizeof said);
            if (n == MAX_LIVE) snprintf(said, sizeof said, "more than %d steps at once", MAX_LIVE);
            if (got > 0 && (batch[n].op == OP_NEVER || batch[n].op == OP_PLAY || batch[n].op == OP_LIVE)) {
                got = -1;
                snprintf(said, sizeof said, "that step is for scripts");
            }
            if (got <= 0) {
                answer(name, 0, bad ? "skipped" : got ? said : "no step");
                bad = 1;
                continue;
            }
            memcpy(id[n++], name, sizeof name);
        }
        if (!bad) {
            pthread_mutex_lock(&A.m);
            memcpy(A.step + base, batch, (size_t)n * sizeof *batch);
            A.n = base + n;  // from here on their texts are looked for
            pthread_mutex_unlock(&A.m);
        }
        for (int i = 0; i < n; i++) {
            const Step* s = &A.step[base + i];
            if (bad) { answer(id[i], 0, "skipped"); continue; }
            if (s->op == OP_END) { answer(id[i], 1, ""); return NULL; }
            int ok = step_do(s, mark, said, sizeof said);
            answer(id[i], ok, ok > 0 ? said : ok ? "the run is over: a text came that never should" : g_why);
            if (ok < 0) return &A.step[broke()];
            bad = !ok;
        }
    }
}

static const Step* run(void) {  // the step that failed, or NULL
    unsigned long long mark = 0;
    char said[240];
    for (int i = 0; i < A.n; i++) {
        const Step* s = &A.step[i];
        if (s->op == OP_NEVER) continue;
        if (s->op == OP_LIVE) return live(&mark);
        if (s->op == OP_PLAY) { d1_log("[auto] line %d: the script is done, the game is the player's", s->line); return NULL; }
        int ok = step_do(s, &mark, said, sizeof said);
        if (ok < 0) return &A.step[broke()];
        if (!ok) return s;
    }
    return NULL;
}
static void* auto_thread(void* arg) {
    (void)arg;
    double t0 = auto_now();
    const Step* bad = run();
    if (!bad && A.step[A.n - 1].op == OP_PLAY) return NULL;
    if (bad) {
        if (bad->op == OP_NEVER) snprintf(g_why, sizeof g_why, "\"%s\" was logged", bad->text);
        d1_log("[auto] FAIL at line %d after %.0f s: %s", bad->line, auto_now() - t0, g_why);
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
    int good = whole && parse(text, err, sizeof err);
    const char* dir = getenv("D1_AUTO_LIVE");
    if (good && A.step[A.n - 1].op == OP_LIVE && (!dir || !*dir)) {
        good = 0;
        snprintf(err, sizeof err, "live needs a folder, D1_AUTO_LIVE");
    }
    if (!good) {  // a test that quietly ran without its script would pass for nothing
        d1_log("[auto] FAIL: the script D1_AUTO names is no good: %s", err);
        d1_end_process(FAILED);
    }
    atomic_store(&g_on, 1);
    if (pthread_create(&t, NULL, auto_thread, NULL)) { d1_log("[auto] FAIL: no thread"); d1_end_process(FAILED); }
    pthread_detach(t);
    d1_log("[auto] this run plays itself: %d steps", A.n);
}

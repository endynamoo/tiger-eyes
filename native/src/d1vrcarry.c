// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: d1carry.c's surroundings. What it is told (when is a Guardian with a gun being played, by whose settings), and what becomes of
// its answers (the pad, the gun's pose for the aim and the picture, vibration, marks, the log).
//
// Settings: D1_VR_CARRY=0 turns all of it off; D1_VR_HOLSTERS, D1_VR_RELOAD, D1_VR_TWO_HANDS and D1_VR_SIGHTS=0 one part each;
// D1_VR_HEIGHT is the player's, cm. Every number of d1carry.h is a word in a text file, D1_VR_CARRY_WORDS or vr-hands.txt beside
// settings.ini, which is read again whenever it changes, while the game runs. The file has the last word.
// D1_VR_LAYOUT: whose the grips are, hands or buttons.
#include "d1vrcarry.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "d1carry.h"
#include "ui.h"

enum { PAST = 8, WORDS_MOST = 16384, LOG_MOST = 600 };
#define GAP 0.1            // s between two frames after which the last ones say nothing about the next
#define AWAY_AFTER 1000    // ms without a first-person picture (a hitch, a cut) before the hands are out of play
#define UNREAD_AFTER 5000  // ms of play in which the weapon can't be read before the hands do without that

static struct {
    int on, left, all;                  // all: D1_VR_CARRY_LOG=1, every event is logged
    D1Carry* carry;
    D1CarryConfig words, given;         // in force; as the settings alone have them
    char file[1024];
    time_t stamp;                       // the file's, when it was read; 0: there is none
    long long bytes;
    u64 looked_ms, played_ms;
    D1CarryIn in;
    D1CarryOut out;
    int shown;                          // out is this frame's
    struct { s64 time; D1VrPose aim; } past[PAST];  // the gun's, newest first
    int npast, had;                     // how many; the hand it was in
    int read_once, said_unread;         // the game's weapon could be read before
    int hands, said_hands;              // D1_VR_LAYOUT is hands
    u64 read_ms;                        // when it was read last
    u64 unread_ms;                      // the first frame of play in which it could not
    int lines;
    const char* why;
} C;
static atomic_int g_layout, g_on_foot;  // C's one part for other threads: the hands layout, now and on foot
int d1_vr_carry_layout(int on_foot) { return atomic_load_explicit(on_foot ? &g_on_foot : &g_layout, memory_order_relaxed); }

static u64 carry_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000 + (u64)t.tv_nsec / 1000000 + 1;
}
static void turned(const float q[4], const float v[3], float out[3]) {  // v rotated by q
    float t[3] = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0])};
    float r[3] = {v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1], v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2], v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0]};
    memcpy(out, r, sizeof r);
}

// ---- Settings ----
static void read_words(void) {  // once a second
    struct stat st;
    int there = C.file[0] && !stat(C.file, &st);
    if (there ? st.st_mtime == C.stamp && (long long)st.st_size == C.bytes : !C.stamp) return;
    C.words = C.given;
    if (!there) {
        C.stamp = 0;
        d1_log("[carry] %s is gone: the hands are as the settings have them", C.file);
        return;
    }
    FILE* f = fopen(C.file, "rb");
    char* text = f ? malloc(WORDS_MOST) : NULL;
    if (text) {
        char wrong[96];
        text[fread(text, 1, WORDS_MOST - 1, f)] = 0;
        int bad = d1_carry_words(&C.words, strncmp(text, "\xEF\xBB\xBF", 3) ? text : text + 3, wrong, sizeof wrong);  // (an editor's mark)
        if (bad) d1_log("[carry] %s: %d not understood, the first: %s", C.file, bad, wrong);
        else d1_log("[carry] %s is read", C.file);
        free(text);
        C.stamp = st.st_mtime ? st.st_mtime : 1;
        C.bytes = (long long)st.st_size;
    }
    if (f) fclose(f);  // (if it could not be read, somebody is writing it: again in a second)
}
static float part(const char* name) {
    const char* e = getenv(name);
    return !(e && !strcmp(e, "0"));
}
void d1_vr_carry_start(int left) {
    d1_carry_free(C.carry);
    memset(&C, 0, sizeof C);
    atomic_store(&g_layout, 0);
    atomic_store(&g_on_foot, 0);
    if (!d1_vr_wanted()) return;
    if (!part("D1_VR_CARRY")) { d1_log("[carry] D1_VR_CARRY=0: weapons are drawn, held and loaded with the buttons"); return; }
    C.left = left;
    C.had = -1;
    C.carry = d1_carry_new();
    C.on = C.carry != NULL;
    const char *log = getenv("D1_VR_CARRY_LOG"), *aim = getenv("D1_VR_AIM"), *file = getenv("D1_VR_CARRY_WORDS");
    C.all = log && !strcmp(log, "1");
    int by_hand = !(aim && !strcmp(aim, "head"));  // a gun aimed with the head isn't in the hand: there is nothing to hold or to raise
    d1_carry_defaults(&C.given);
    C.given.holsters = part("D1_VR_HOLSTERS");
    C.given.reload = part("D1_VR_RELOAD");
    C.given.two = C.given.handover = by_hand ? part("D1_VR_TWO_HANDS") : 0;
    C.given.sights = by_hand ? part("D1_VR_SIGHTS") : 0;
    C.given.height = d1_vr_env("D1_VR_HEIGHT", 175, 100, 230);
    C.words = C.given;
    const char* layout = getenv("D1_VR_LAYOUT");
    int buttons = layout && !strcmp(layout, "buttons");
    if (layout && *layout && !buttons && strcmp(layout, "hands")) d1_log("[carry] D1_VR_LAYOUT=%s is neither hands nor buttons: using hands", layout);
    C.hands = by_hand && !buttons;
    if (file && *file) snprintf(C.file, sizeof C.file, "%s", file);
    else if (g_userdir) snprintf(C.file, sizeof C.file, "%s/vr-hands.txt", g_userdir);
#define SAY(x) (C.given.x ? "on" : "off")
    d1_log("[carry] weapons in the hands: holsters %s, reloads %s, two hands %s, sights %s; a player of %.0f cm; numbers from %s", SAY(holsters), SAY(reload), SAY(two), SAY(sights),
           C.given.height, C.file[0] ? C.file : "nowhere");
#undef SAY
}

// ---- The log ----
static const char* slot_name(int slot) {
    static const char* const name[] = {"primary", "special", "heavy", "super's weapon"};
    return slot >= 0 && slot < 4 ? name[slot] : "gun";
}
static void say(void) {
    static const char* const side[] = {"left", "right"};
    const D1CarryOut* o = &C.out;
    for (int i = 0; i < o->count && C.lines < LOG_MOST; i++) {
        const D1CarrySaid* s = &o->said[i];
        int hover = s->event == D1C_EV_REACH || s->event == D1C_EV_HIP || s->event == D1C_EV_MAGNET_ON || s->event == D1C_EV_MAGNET_OFF || s->event == D1C_EV_DRY;
        if (hover && !C.all) continue;
        const float* b = o->body[s->hand & 1];
        const D1CarryGame* g = &C.in.game;
        d1_log("[carry] %s hand: %s (%s, %s, %d of %d and %d); %.0f out, %.0f up, %.0f ahead of the neck", side[s->hand & 1], d1_carry_event_name(s->event), slot_name(s->slot),
               d1_carry_kind_name(o->kind), g->mag, g->size, g->reserve, b[0], b[1], b[2]);
        if (++C.lines == LOG_MOST && !C.all) d1_log("[carry] (and so on; D1_VR_CARRY_LOG=1 logs all of it)");
        if (C.all) C.lines = 0;
    }
    if (o->why && o->why != C.why && C.lines < LOG_MOST) {
        const float* b = o->body[o->why_hand & 1];
        d1_log("[carry] %s hand: %s; %.0f out, %.0f up, %.0f ahead of the neck", side[o->why_hand & 1], o->why, b[0], b[1], b[2]);
        C.lines += !C.all;
    }
    if (o->why) C.why = o->why;
}

// ---- The gun's pose at any moment near now ----
static void remember(s64 time, const D1VrPose* aim, int hand) {
    if (hand != C.had || (C.npast && (time <= C.past[0].time || (double)(time - C.past[0].time) * 1e-9 > GAP))) C.npast = 0;
    C.had = hand;
    memmove(C.past + 1, C.past, sizeof C.past - sizeof *C.past);
    C.past[0].time = time;
    C.past[0].aim = *aim;
    if (C.npast < PAST) C.npast++;
}
int d1_vr_carry_aim(s64 time, D1VrPose* aim) {
    if (!C.npast) return 0;
    if (C.npast == 1) { *aim = C.past[0].aim; return 1; }
    int i = 1;
    while (i + 1 < C.npast && time < C.past[i].time) i++;
    float t = (float)((double)(time - C.past[i].time) / (double)(C.past[i - 1].time - C.past[i].time));
    d1_vr_between(&C.past[i].aim, &C.past[i - 1].aim, fmaxf(-1, fminf(t, 3)), aim);  // (a little beyond either end)
    return 1;
}

// ---- Each headset frame ----
static int mode_now(const D1VrHead* head) {
    if (d1_ui_over_world() || !head) return D1C_PAUSED;
    u64 now = carry_ms();
    if (d1_vr_first_person() && !d1_mouse_in_vehicle() && !d1_mouse_in_sword()) { C.played_ms = now; return D1C_PLAY; }
    return C.played_ms && now - C.played_ms < AWAY_AFTER ? D1C_PAUSED : D1C_AWAY;
}
// The weapon in the hands. If it can never be read, there is one all the same: enough for two hands and the sights, which only need the hands,
// and nothing that holsters or magazines would believe.
static void weapon_now(D1CarryGame* g, int play, u64 now) {
    if (d1_carry_game(g)) { C.read_once = 1; C.read_ms = now; return; }
    if (C.read_once || !play) return;
    if (!C.unread_ms) C.unread_ms = now;
    if (now - C.unread_ms < UNREAD_AFTER) return;
    if (!C.said_unread++) d1_log("[carry] the weapon can't be read from the game: two hands and sights work, holsters and magazines don't");
    *g = (D1CarryGame){.known = 1, .slot = D1C_SUPER, .next = D1C_SUPER, .weapon = 1, .kind = D1C_AUTO};
}
// Whose are the grips? In menus, on vehicles, with a sword and out of first person the game's own; a hitch in the picture changes nothing.
static void layout_now(u64 now) {
    int foot = !d1_ui_over_world() && !d1_mouse_in_vehicle() && !d1_mouse_in_sword() && C.played_ms && now - C.played_ms < AWAY_AFTER;
    int on = foot && C.hands && C.read_ms && now - C.read_ms < UNREAD_AFTER;
    if (on && !C.said_hands++) d1_log("[carry] the grips hold things now: grenade on the other hand's trigger, melee on the turning stick pushed down, both together the super");
    atomic_store_explicit(&g_layout, on, memory_order_relaxed);
    if (foot) atomic_store_explicit(&g_on_foot, on, memory_order_relaxed);
}
void d1_vr_carry_frame(const D1VrHead* head, D1VrHands hands[2], const u8 on[2], float* l1, float* r1, float* l2, float* r2, D1VrCarried* out) {
    memset(out, 0, sizeof *out);
    C.shown = 0;
    if (!C.on || !d1_vr_on()) return;
    u64 now = carry_ms();
    if (now - C.looked_ms >= 1000) { C.looked_ms = now; read_words(); }

    D1CarryIn* in = &C.in;
    in->time = (double)hands[0].time * 1e-9;
    in->mode = mode_now(head);
    in->gun = C.left ? D1C_LEFT : D1C_RIGHT;
    if (head) memcpy(in->eye, head->eye, sizeof in->eye);
    for (int h = 0; h < 2; h++) {
        const D1VrHand* a = &hands[0].hand[h];
        in->hand[h] = (D1CarryHand){.grip = a->grip, .aim = a->aim, .placed = a->placed, .seen = a->seen, .on = on[h], .squeeze = a->squeeze, .trigger = a->trigger};
    }
    weapon_now(&in->game, in->mode == D1C_PLAY, now);
    layout_now(now);
    D1CarryOut* o = &C.out;
    d1_carry_step(C.carry, &C.words, in, o);
    d1_carry_game_ask(o);
    d1_carry_pad(in, o, l1, r1, l2, r2);
    say();
    C.shown = in->mode == D1C_PLAY;
    out->press = o->press;
    for (int h = 0; h < 2; h++) {
        out->buzz[h].strength = o->buzz[h].strength;
        out->buzz[h].seconds = o->buzz[h].seconds;
        out->buzz[h].hz = o->buzz[h].hz;
    }

    // The gun: its place is the palm's; the controller's pointing pose lies elsewhere in the hand, and goes along.
    const D1VrHand* gun = &hands[0].hand[o->gun];
    if (gun->placed) {
        float back[4] = {-gun->aim.q[0], -gun->aim.q[1], -gun->aim.q[2], gun->aim.q[3]}, off[3];
        D1VrPose aim = o->at;
        for (int i = 0; i < 3; i++) off[i] = gun->aim.pos[i] - gun->grip.pos[i];
        turned(back, off, off);
        turned(aim.q, off, off);
        for (int i = 0; i < 3; i++) aim.pos[i] += off[i];
        remember(hands[0].time, &aim, o->gun);
    } else {
        C.npast = 0;
    }
    for (int h = 0; h < 2; h++) {
        D1VrHand *a = &hands[0].hand[h], *b = &hands[1].hand[h];
        a->holds = h == o->gun ? D1VR_GUN : o->two ? D1VR_GUN_TOO : o->mag.stage != D1C_MAG_NONE && !o->mag.own && o->mag.hand == h ? D1VR_MAGAZINE : D1VR_EMPTY;
        b->holds = a->holds;
        if (a->placed) a->shown = o->hand[h];
        for (int i = 0; i < 3; i++) b->shown.pos[i] = b->grip.pos[i] + (a->shown.pos[i] - a->grip.pos[i]);
    }
    for (int k = 0; k < 2; k++) {
        hands[k].gun = o->gun;
        hands[k].kick = o->kick;
        d1_vr_carry_aim(hands[k].time, &hands[k].hand[o->gun].aim);
    }
}
void d1_vr_carry_rest(void) {
    C.shown = C.npast = 0;
    if (C.on) d1_carry_game_ask(NULL);
}
void d1_vr_carry_recentred(void) {
    if (!C.on) return;
    D1Carry* fresh = d1_carry_new();
    if (!fresh) return;
    d1_carry_free(C.carry);
    C.carry = fresh;
    C.shown = C.npast = 0;
}

// ---- Marks ----
static float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross(const float a[3], const float b[3], float o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}
static int unit3(float v[3]) {
    float l = sqrtf(dot3(v, v));
    if (!(l > 1e-3f)) return 0;
    for (int i = 0; i < 3; i++) v[i] /= l;
    return 1;
}
// A piece that stands along `up` and is turned about it until it faces the eye
static void stand(const float at[3], const float up[3], const float eye[3], D1VrPose* out) {
    float x[3], y[3], z[3];
    memcpy(y, up, sizeof y);
    for (int i = 0; i < 3; i++) z[i] = eye[i] - at[i];
    float along = dot3(z, y);
    for (int i = 0; i < 3; i++) z[i] -= along * y[i];
    if (!unit3(z)) {  // seen exactly from its end: any side will do
        float any[3] = {fabsf(y[0]) < 0.7f, fabsf(y[0]) >= 0.7f, 0};
        cross(any, y, z);
        unit3(z);
    }
    cross(y, z, x);
    // the columns x, y, z as a turn
    float* q = out->q;
    float d[4] = {1 + x[0] - y[1] - z[2], 1 - x[0] + y[1] - z[2], 1 - x[0] - y[1] + z[2], 1 + x[0] + y[1] + z[2]};
    int m = 0;
    for (int i = 1; i < 4; i++) if (d[i] > d[m]) m = i;
    float s = 0.5f / sqrtf(d[m]);
    q[0] = m == 0 ? d[0] : m == 1 ? x[1] + y[0] : m == 2 ? z[0] + x[2] : y[2] - z[1];
    q[1] = m == 1 ? d[1] : m == 0 ? x[1] + y[0] : m == 2 ? y[2] + z[1] : z[0] - x[2];
    q[2] = m == 2 ? d[2] : m == 0 ? z[0] + x[2] : m == 1 ? y[2] + z[1] : x[1] - y[0];
    q[3] = m == 3 ? d[3] : m == 0 ? y[2] - z[1] : m == 1 ? z[0] - x[2] : x[1] - y[0];
    for (int i = 0; i < 4; i++) q[i] *= s;
    memcpy(out->pos, at, sizeof out->pos);
}
int d1_vr_carry_marks(const D1VrHead* head, D1VrCarryMark out[D1VC_MARKS]) {
    if (!C.shown) return 0;
    static const float in_way[3] = {0, 0, -1};
    const D1CarryOut* o = &C.out;
    float eye[3], way[3], at[3];
    int n = 0;
    for (int i = 0; i < 3; i++) eye[i] = (head->eye[0].pos[i] + head->eye[1].pos[i]) / 2;
    // The magazine: on its way to the gun, or waiting at the hip; for a gun with rounds left only while the eyes are down there, for a hand
    // is near it most of the time. Its pose is its mouth; the rest of it is behind that.
    int held = o->mag.stage != D1C_MAG_NONE;
    if (held || (o->rack.show > 0.3f && (!C.in.game.mag || o->eyes_down > 0.5f))) {
        const D1VrPose* p = held ? &o->mag.at : &o->rack.at;
        turned(p->q, in_way, way);
        for (int i = 0; i < 3; i++) at[i] = p->pos[i] - way[i] * 0.05f;
        int near = held ? o->well > 0.6f || o->mag.stage != D1C_MAG_HAND : o->rack.glow > 0.8f;
        out[n] = (D1VrCarryMark){.w = 0.035f, .h = 0.10f, .look = near ? D1VC_MAGAZINE_NEAR : D1VC_MAGAZINE};
        stand(at, way, eye, &out[n++].at);
    }
    // Where a weapon hangs: only once a hand is near or the eyes are on it, or it would always hang in the picture's corner
    for (int i = 0; i < 3; i++) {
        if (!o->holster[i].has || !(o->holster[i].glow > 0.3f || (i == D1C_PRIMARY && o->eyes_down > 0.7f))) continue;
        static const float up[3] = {0, 1, 0};
        out[n] = (D1VrCarryMark){.w = 0.05f, .h = 0.05f, .look = o->holster[i].glow >= 1 ? D1VC_PLACE_NEAR : D1VC_PLACE};
        stand(o->holster[i].at.pos, up, eye, &out[n++].at);
    }
    return n;
}

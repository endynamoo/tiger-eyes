// SPDX-License-Identifier: GPL-2.0-or-later
// A made-up player and a stand-in for the game, for src/d1carry.c: tools/carry_test.c checks, tools/carry_session.c prints.
// The game's side follows what was read in build 56578 (src/d1carry_game.c): how triangle picks a weapon, a reload in phases with the
// rounds coming inside one, the reload of an empty gun by itself. Its times are made up.
#pragma once
#include "../src/d1carry.c"
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

typedef struct { int mag, size, reserve; float per_load, load_s, empty_s; } PlayGun;
typedef struct {
    PlayGun gun[4];
    int slot, asked;         // in the hands; asked for, -1: nothing
    int tap_how;             // which of the game's two ways a tap of triangle is (0 or 1): content says so, so both are tried
    int stuck;               // it doesn't swap at all
    int deaf;                // it doesn't reload when asked
    int holds, direct, known;
    float swap_s;            // left
    int phase;
    float phase_s, phase_at;
    int brought;
    float empty_s, tri_s;    // how long triangle is down
    int tri, tri_done, square, fire;
    float cooldown;
    // what reached it
    int shots, grenades, melees, reloads, own_reloads, picks, clicks;
    int l1, r1, l2;
} PlayGame;

typedef struct { float x, y, z, yaw, pitch; } PlayAt;  // cm from the neck: to the gun hand's side, up, ahead; degrees: to that side, up
typedef struct {
    D1Carry* s;
    D1CarryConfig c;
    D1CarryIn in;
    D1CarryOut out;
    PlayGame g;
    PlayAt at[2], from[2], to[2];     // by role: 0 the gun hand, 1 the other
    float squeeze[2], trigger[2];
    int unseen[2], gone[2], asleep[2];
    float facing, look_yaw, look_pitch, stand;  // the body's turn and the head on it, degrees; the neck over the floor, m
    float sit_x, sit_z;                         // where the player is in the room, m
    float hz, game_hz, game_s;
    int ev[D1C_EVENTS], left;
    int loud;
    float buzzed[2];
    const char* why;
} Play;

static int play_hand(const Play* p, int role) { return p->left ? role : 1 - role; }  // left or right
static void play_say(const Play* p, const char* who, const char* fmt, ...) {
    if (!p->loud) return;
    printf("%7.2f  %-10s ", p->in.time, who);
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
}

static void play_new(Play* p, int left) {
    memset(p, 0, sizeof *p);
    p->s = d1_carry_new();
    assert(p->s);
    d1_carry_defaults(&p->c);
    p->left = left;
    p->hz = 90;
    p->game_hz = 60;
    p->stand = 1.50f;
    // A scout rifle, a shotgun, a rocket launcher.
    p->g.gun[0] = (PlayGun){18, 18, 200, 18, 1.9f, 2.3f};
    p->g.gun[1] = (PlayGun){5, 5, 14, 1, 0.55f, 0.55f};
    p->g.gun[2] = (PlayGun){2, 2, 4, 2, 2.8f, 2.8f};
    p->g.asked = -1;
    p->g.tap_how = 1;
    p->g.holds = p->g.direct = p->g.known = 1;
    p->at[0] = (PlayAt){14, -27, 34, 0, 0};
    p->at[1] = (PlayAt){-14, -30, 28, 0, 0};
    p->in.mode = D1C_PLAY;
    p->in.gun = left ? D1C_LEFT : D1C_RIGHT;
    memcpy(p->to, p->at, sizeof p->to);
}
static void play_end(Play* p) { d1_carry_free(p->s); p->s = NULL; }

// ---- The game ----
static void play_pick(PlayGame* g, int how) {  // 0x743DF0
    int cur = g->asked >= 0 ? g->asked : g->slot, want = -1;
    if (g->stuck) return;
    if (how == 1) want = cur == 0 ? 1 : 0;
    else if (how == 2) want = cur == 2 ? 0 : 2;
    else for (int i = 1; i <= 3 && want < 0; i++) if (g->gun[(cur + i) % 4].size) want = (cur + i) % 4;
    if (want < 0 || !g->gun[want].size) return;
    g->picks++;
    if (want == g->slot) { g->asked = -1; g->swap_s = 0; return; }
    g->asked = want;
    g->swap_s = 0.5f;
}
static void play_phase(PlayGame* g, int phase) {
    PlayGun* w = &g->gun[g->slot];
    g->phase = phase;
    g->phase_at = 0;
    g->brought = 0;
    g->phase_s = phase == 1 || phase == 3 ? 0.35f : w->mag ? w->load_s : w->empty_s;
}
static int play_reload(PlayGame* g) {
    PlayGun* w = &g->gun[g->slot];
    if (g->phase || g->swap_s > 0 || w->mag >= w->size || w->reserve <= 0 || g->deaf) return 0;
    play_phase(g, w->per_load < (float)w->size ? 1 : 2);
    return 1;
}
static void play_game(Play* p, float dt, float l1, float r1, float l2, float r2) {
    PlayGame* g = &p->g;
    PlayGun* w = &g->gun[g->slot];
    if ((l1 >= 0.6f) && !g->l1) g->grenades++, play_say(p, "game", "a grenade is thrown (L1)");
    if ((r1 >= 0.6f) && !g->r1) g->melees++, play_say(p, "game", "a melee (R1)");
    if ((l2 >= 0.5f) != g->l2) play_say(p, "game", l2 >= 0.5f ? "aims down the sights (L2)" : "aims from the hip");
    g->l1 = l1 >= 0.6f, g->r1 = r1 >= 0.6f, g->l2 = l2 >= 0.5f;
    // triangle and square, or what is asked for directly
    if (p->out.press & D1C_PAD_TRIANGLE) {
        g->tri_s = g->tri ? g->tri_s + dt : 0;
        if (g->tri_s >= 0.5f && !g->tri_done) g->tri_done = 1, play_pick(g, 2);
        g->tri = 1;
    } else {
        if (g->tri && !g->tri_done) play_pick(g, g->tap_how);
        g->tri = g->tri_done = 0;
    }
    if ((p->out.press & D1C_PAD_SQUARE) && !g->square) g->reloads += play_reload(g);
    g->square = (p->out.press & D1C_PAD_SQUARE) != 0;
    if (p->out.ask & D1C_ASK_RELOAD) g->reloads += play_reload(g);
    // a swap
    if (g->swap_s > 0) {
        g->phase = 0;
        g->swap_s -= dt;
        if (g->swap_s <= 0) {
            g->slot = g->asked;
            g->asked = -1;
            play_say(p, "game", "the %s weapon is in the hands", g->slot == 0 ? "primary" : g->slot == 1 ? "special" : "heavy");
        }
        return;
    }
    // the trigger
    g->cooldown -= dt;
    int pull = r2 >= 0.5f;
    if (pull && w->mag > 0 && g->cooldown <= 0 && (!g->phase || w->per_load < (float)w->size)) {
        g->phase = 0;
        w->mag--;
        g->shots++;
        g->cooldown = 0.15f;
    } else if (pull && !g->fire && !w->mag) {
        g->clicks++;
    }
    g->fire = pull;
    // an empty gun, by itself (0x709450)
    if (!w->mag && w->reserve > 0 && !g->phase) {
        g->empty_s += dt;
        if (g->empty_s > 0.25f && !(g->holds && p->out.hold_reload)) {
            int was = g->deaf;
            g->deaf = 0;
            if (play_reload(g)) g->own_reloads++, play_say(p, "game", "reloads by itself");
            g->deaf = was;
        }
    } else {
        g->empty_s = 0;
    }
    // a reload
    if (!g->phase) return;
    g->phase_at += dt;
    if (g->phase == 2 && !g->brought && g->phase_at >= 0.65f * g->phase_s) {
        int n = (int)w->per_load < w->size - w->mag ? (int)w->per_load : w->size - w->mag;
        if (n > w->reserve) n = w->reserve;
        w->mag += n;
        w->reserve -= n;
        g->brought = 1;
        play_say(p, "game", "%d of %d rounds, %d in reserve", w->mag, w->size, w->reserve);
    }
    if (g->phase_at >= g->phase_s) {
        int shells = w->per_load < (float)w->size;
        if (g->phase == 1 || (g->phase == 2 && shells && w->mag < w->size && w->reserve > 0)) play_phase(g, 2);
        else if (g->phase == 2 && shells) play_phase(g, 3);
        else g->phase = 0;
    }
}
static void play_tell(const Play* p, D1CarryGame* o) {
    const PlayGame* g = &p->g;
    const PlayGun* w = &g->gun[g->slot];
    *o = (D1CarryGame){.slot = -1, .next = -1};
    if (!g->known || (g->swap_s > 0.2f && g->swap_s < 0.3f)) return;  // between two weapons nothing can be read
    *o = (D1CarryGame){.known = 1, .slot = g->slot, .next = g->asked >= 0 ? g->asked : g->slot, .weapon = 0x100u + (u32)g->slot, .mag = w->mag, .size = w->size,
                       .reserve = w->reserve, .per_load = w->per_load, .phase = g->phase, .phase_s = g->phase_s, .load_s = w->mag ? w->load_s : w->empty_s,
                       .holds = g->holds, .direct = g->direct};
    for (int i = 0; i < 4; i++) o->has[i] = g->gun[i].size > 0;
}

// ---- The player ----
static Q4 play_turn(float yaw, float pitch) { return qmul(qturn(v3(0, 1, 0), -yaw * DEG), qturn(v3(1, 0, 0), pitch * DEG)); }
static void play_poses(Play* p) {
    float m = p->left ? -1.0f : 1.0f, f = p->facing * DEG;
    V3 neck = v3(p->sit_x * 100, p->stand * 100, p->sit_z * 100);
    Q4 head = play_turn(p->facing + p->look_yaw * m, p->look_pitch);
    V3 eyes = sub(neck, rot(head, v3(0, -NECK_UP, NECK_BACK)));
    for (int e = 0; e < 2; e++) p->in.eye[e] = pose_out((P3){add(eyes, rot(head, v3(e ? 3.2f : -3.2f, 0, 0))), head});
    for (int r = 0; r < 2; r++) {
        D1CarryHand* h = &p->in.hand[play_hand(p, r)];
        PlayAt a = p->at[r];
        float x = a.x * m;
        V3 at = add(neck, v3(x * cosf(f) + a.z * sinf(f), a.y, x * sinf(f) - a.z * cosf(f)));
        Q4 aim = play_turn(p->facing + a.yaw * m, a.pitch);
        h->placed = !p->gone[r];
        h->seen = h->placed && !p->unseen[r];
        h->on = !p->asleep[r];
        h->squeeze = p->squeeze[r];
        h->trigger = p->trigger[r];
        if (!h->placed) continue;
        h->aim = pose_out((P3){at, aim});
        h->grip = pose_out((P3){at, qmul(aim, qturn(v3(1, 0, 0), 60 * DEG))});  // the fist leans on the handle
    }
}
static void play_events(Play* p) {
    static const char* const slot[] = {"primary", "special", "heavy", "super's weapon"};
    const D1CarryOut* o = &p->out;
    for (int i = 0; i < o->count; i++) {
        const D1CarrySaid* e = &o->said[i];
        p->ev[e->event]++;
        const char *who = e->hand == D1C_LEFT ? "left hand" : "right hand", *what = e->slot >= 0 && e->slot < 4 ? slot[e->slot] : "gun";
        const D1CarryGame* g = &p->in.game;
        static const char* const load[] = {"magazine", "magazine", "speed loader", "handful of shells", "box of rounds", "rocket", "cell"};
        const char* mag = load[p->c.kind[o->kind].feed];
        switch (e->event) {
            case D1C_EV_REACH: play_say(p, who, "at the %s's place: a tick, the grip is the holster's now", what); break;
            case D1C_EV_ASKED: play_say(p, who, "squeezed: the %s is asked for", what); break;
            case D1C_EV_DRAWN: play_say(p, who, "has the %s", what); break;
            case D1C_EV_REFUSED: play_say(p, who, "the game kept its weapon: two dull knocks"); break;
            case D1C_EV_TWO: play_say(p, who, "holds the %s, too: two hands", what); break;
            case D1C_EV_ONE: play_say(p, who, "lets go of the %s: one hand", what); break;
            case D1C_EV_HANDED: play_say(p, who, "has taken the %s over", what); break;
            case D1C_EV_SIGHTS_UP: play_say(p, who, "sights at the %s eye", o->eye ? "right" : "left"); break;
            case D1C_EV_SIGHTS_DOWN: play_say(p, who, "sights down"); break;
            case D1C_EV_EMPTY: play_say(p, who, "the %s is empty, %d in reserve", what, g->reserve); break;
            case D1C_EV_OUT: play_say(p, who, "the old %s drops with %d rounds, which are not lost", mag, g->mag); break;
            case D1C_EV_DRY: play_say(p, who, "the trigger clicks"); break;
            case D1C_EV_HIP: play_say(p, who, "at the %s on the hip: a tick, the grip takes it now", mag); break;
            case D1C_EV_TAKEN: play_say(p, who, o->mag.own ? "the gun on the hip: the %s jumps to it" : "has a %s", mag); break;
            case D1C_EV_NOTHING_LEFT: play_say(p, who, "nothing left at the hip"); break;
            case D1C_EV_MAGNET_ON: play_say(p, who, "near the well: the magnet has it"); break;
            case D1C_EV_MAGNET_OFF: play_say(p, who, "carried off again: the magnet lets go"); break;
            case D1C_EV_SEATED: play_say(p, who, "the %s is in", mag); break;
            case D1C_EV_SLAMMED: play_say(p, who, "slammed in: a perfect reload"); break;
            case D1C_EV_DROPPED: play_say(p, who, "the %s is dropped", mag); break;
            case D1C_EV_LOADING: play_say(p, who, "the game's own reload runs, %.1f s", g->phase_s); break;
            case D1C_EV_LOADED: play_say(p, who, "loaded"); break;
            case D1C_EV_NOT_LOADED: play_say(p, who, "the game did not reload: it may do it by itself now"); break;
            default: break;
        }
    }
    if (o->why && o->why != p->why) play_say(p, o->why_hand == D1C_LEFT ? "left hand" : "right hand", "(%s)", o->why);
    p->why = o->why ? o->why : NULL;
    for (int h = 0; h < 2; h++) p->buzzed[h] += o->buzz[h].strength * o->buzz[h].seconds;
}
static void play_step(Play* p) {
    float dt = 1 / p->hz, l1, r1, l2, r2;
    p->in.time += dt;
    play_poses(p);
    play_tell(p, &p->in.game);
    d1_carry_step(p->s, &p->c, &p->in, &p->out);
    play_events(p);
    d1_carry_pad(&p->in, &p->out, &l1, &r1, &l2, &r2);
    if (p->in.mode != D1C_PLAY) return;
    int asked = 0;
    for (p->game_s += dt; p->game_s >= 1 / p->game_hz; p->game_s -= 1 / p->game_hz) {
        u32 ask = p->out.ask;
        if (asked++) p->out.ask &= ~(u32)(D1C_ASK_SWAP | D1C_ASK_HEAVY);
        if (ask & D1C_ASK_SWAP && asked == 1) play_pick(&p->g, 1);
        if (ask & D1C_ASK_HEAVY && asked == 1) play_pick(&p->g, 2);
        play_game(p, 1 / p->game_hz, l1, r1, l2, r2);
    }
    if (!asked && (p->out.ask & (D1C_ASK_SWAP | D1C_ASK_HEAVY))) play_pick(&p->g, p->out.ask & D1C_ASK_HEAVY ? 2 : 1);
}
static void play_wait(Play* p, float s) {
    for (int n = (int)lroundf(s * p->hz); n > 0; n--) play_step(p);
}
static void play_to(Play* p, int role, float x, float y, float z, float yaw, float pitch) { p->to[role] = (PlayAt){x, y, z, yaw, pitch}; }
// Both hands go where they were sent, starting and ending softly, or evenly.
static void play_go_as(Play* p, float s, int soft) {
    int n = (int)lroundf(s * p->hz);
    memcpy(p->from, p->at, sizeof p->from);
    for (int i = 1; i <= n; i++) {
        float t = (float)i / (float)n;
        if (soft) t = smooth(t);
        for (int r = 0; r < 2; r++) {
            PlayAt a = p->from[r], b = p->to[r];
            p->at[r] = (PlayAt){mix(a.x, b.x, t), mix(a.y, b.y, t), mix(a.z, b.z, t), mix(a.yaw, b.yaw, t), mix(a.pitch, b.pitch, t)};
        }
        play_step(p);
    }
}
static void play_go(Play* p, float s) { play_go_as(p, s, 1); }
static void play_look(Play* p, float yaw, float pitch, float s) {
    float y = p->look_yaw, x = p->look_pitch;
    int n = (int)lroundf(s * p->hz);
    for (int i = 1; i <= n; i++) {
        float t = smooth((float)i / (float)n);
        p->look_yaw = mix(y, yaw, t);
        p->look_pitch = mix(x, pitch, t);
        play_step(p);
    }
}
static void play_squeeze(Play* p, int role, float v) { p->squeeze[role] = v; play_wait(p, 0.05f); }
static void play_click(Play* p, int role, float s) { p->squeeze[role] = 1; play_wait(p, s); p->squeeze[role] = 0; play_wait(p, 0.1f); }
static void play_empty(Play* p) {  // fires until nothing is left
    p->trigger[0] = 1;
    for (int i = 0; i < 90 * 10 && p->g.gun[p->g.slot].mag > 0; i++) play_step(p);
    p->trigger[0] = 0;
    play_wait(p, 0.1f);
}

// Places, cm from the neck, where the user's own hands were (RubiconVR docs/HOLSTERS.md and RELOAD.md, runs 68 to 78)
enum { GUN, OTHER };
#define AIMING 14, -27, 34, 0, 0
#define OTHER_READY -14, -30, 28, 0, 0
#define HANGING(side) (side) * 25, -54, 4, 0, -60       // arms hanging: 20 to 30 out, -62 to -45 up, -6 to 15 ahead
#define ELBOWS_BENT(side) (side) * 20, -30, 28, 0, 0    // [ours] at rest with the gun up
#define OVER_SHOULDER(side) (side) * 15, 14, -4, 0, 70  // six reaches: 12 to 18, 10 to 19, -10 to 5
#define MAG_AT_HIP -24, -42, 8, 0, -40
#define AT_WELL 14, -40, 26, 0, 0

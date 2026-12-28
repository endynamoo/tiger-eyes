// SPDX-License-Identifier: GPL-2.0-or-later
// src/d1carry.c with a made-up player and a stand-in for the game (carry_play.h): every flow, and the ways hands go wrong.
#include "carry_play.h"

static const char* g_case = "";
static int g_checks;
#define CHECK(ok, ...) do { g_checks++; if (!(ok)) { fprintf(stderr, "carry_test: %s: line %d: %s: ", g_case, __LINE__, #ok); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); exit(1); } } while (0)

typedef struct { int left, direct, tap_how; float hz, game_hz; } How;
static How g_how;
static void start(Play* p) {
    play_new(p, g_how.left);
    p->hz = g_how.hz;
    p->game_hz = g_how.game_hz;
    p->g.direct = g_how.direct;
    p->g.tap_how = g_how.tap_how;
    play_wait(p, 1.0f);
}
static void rest(Play* p) {
    play_to(p, GUN, AIMING);
    play_to(p, OTHER, OTHER_READY);
    play_go(p, 0.4f);
    play_wait(p, 1.0f);
}
static void draw(Play* p, int slot) {
    if (slot == 0) play_to(p, GUN, 24, -36, 3, 0, -50);
    else play_to(p, GUN, OVER_SHOULDER(slot == 1 ? 1 : -1));
    play_go(p, 0.4f);
    play_click(p, GUN, 0.15f);
    play_to(p, GUN, AIMING);
    play_go(p, 0.4f);
}
static void grab(Play* p) {  // a magazine from the hip, looking at it
    play_look(p, 0, -45, 0.2f);
    play_to(p, OTHER, MAG_AT_HIP);
    play_go(p, 0.4f);
    play_squeeze(p, OTHER, 1);
}
static void to_gun(Play* p) {
    play_look(p, 0, 0, 0.2f);
    play_to(p, OTHER, AT_WELL);
    play_go(p, 0.6f);
    play_squeeze(p, OTHER, 0);
    play_to(p, OTHER, OTHER_READY);
    play_go(p, 0.4f);
}

// ---- The flows, in every way of playing ----
static void holsters(void) {
    g_case = "holsters";
    Play p;
    start(&p);
    static const int way[] = {1, 0, 2, 0, 1, 2, 1, 0};  // every weapon from every other
    for (int i = 0; i < N(way); i++) {
        int ticks = p.ev[D1C_EV_REACH];
        draw(&p, way[i]);
        play_wait(&p, 1.6f);
        CHECK(p.g.slot == way[i], "asked for %d, has %d", way[i], p.g.slot);
        CHECK(p.ev[D1C_EV_DRAWN] == i + 1 && p.ev[D1C_EV_REACH] == ticks + 1, "%d drawn, %d ticks", p.ev[D1C_EV_DRAWN], p.ev[D1C_EV_REACH] - ticks);
        CHECK(p.out.gun == play_hand(&p, GUN), "the gun went to the other hand");
    }
    CHECK(!p.g.melees && !p.g.grenades && !p.ev[D1C_EV_REFUSED], "%d melees, %d refused", p.g.melees, p.ev[D1C_EV_REFUSED]);
    // Nothing hangs where the weapon in the hand comes from: there the grip stays the game's.
    draw(&p, 0);
    CHECK(p.g.slot == 0 && p.g.melees == 1 && p.ev[D1C_EV_DRAWN] == N(way), "%d melees", p.g.melees);
    // No heavy weapon at all
    p.g.gun[2].size = 0;
    draw(&p, 2);
    CHECK(p.g.slot == 0 && p.g.melees == 2 && !p.ev[D1C_EV_REFUSED], "%d melees", p.g.melees);
    play_end(&p);

    // Whoever swaps with the button is right, too, also in the middle of ours.
    start(&p);
    play_pick(&p.g, 1);
    play_wait(&p, 0.8f);
    CHECK(p.g.slot == 1 && p.out.holster[0].has && !p.out.holster[1].has, "the holsters don't follow the game");
    draw(&p, 2);
    play_wait(&p, 0.3f);
    play_pick(&p.g, 1);
    play_wait(&p, 2.5f);
    CHECK(p.g.slot != 1 && p.out.holster[p.g.slot].has == 0, "slot %d", p.g.slot);
    play_end(&p);

    // The game doesn't: told, and nothing is different.
    start(&p);
    p.g.stuck = 1;
    draw(&p, 1);
    play_wait(&p, 2.5f);
    CHECK(p.ev[D1C_EV_REFUSED] == 1 && !p.ev[D1C_EV_DRAWN] && p.g.slot == 0, "%d refused", p.ev[D1C_EV_REFUSED]);
    CHECK(!p.out.press && !p.out.ask, "still asking");
    p.g.stuck = 0;
    draw(&p, 1);
    play_wait(&p, 1.0f);
    CHECK(p.g.slot == 1, "not after a refusal");
    play_end(&p);
}

static void two_hands(void) {
    g_case = "two hands";
    Play p;
    start(&p);
    play_to(&p, OTHER, 7, -23, 60, 0, 0);
    play_go(&p, 0.4f);
    CHECK(!p.out.two, "without a squeeze");
    Q4 before = {p.out.at.q[0], p.out.at.q[1], p.out.at.q[2], p.out.at.q[3]};
    p.squeeze[OTHER] = 1;
    float most = 0;
    for (int i = 0; i < (int)(0.5f * p.hz); i++) {
        play_step(&p);
        Q4 now = {p.out.at.q[0], p.out.at.q[1], p.out.at.q[2], p.out.at.q[3]};
        most = fmaxf(most, qangle(before, now) * p.hz);
        before = now;
    }
    CHECK(p.out.two && p.out.hold > 0.99f && p.ev[D1C_EV_TWO] == 1, "hold %g", p.out.hold);
    CHECK(most < 200, "the barrel jumped into both hands, %g degrees a second", most);
    // The barrel runs through both: from the grip, the fore-end's own line passes the second hand.
    for (int i = 0; i < 40; i++) {
        play_to(&p, OTHER, 7 + 20 * sinf((float)i), -23 + 15 * cosf(1.7f * (float)i), 58, 0, 0);
        play_go(&p, 0.3f);
        play_wait(&p, 0.3f);
        const D1CarryFeel* k = &p.c.kind[p.out.kind];
        int g = play_hand(&p, GUN), o = play_hand(&p, OTHER);
        P3 at = pose_in(&p.out.at), hand = pose_in(&p.in.hand[o].grip), fist = pose_in(&p.in.hand[g].grip);
        V3 v = sub(hand.p, fist.p), l = rot(qconj(at.q), unit(v, v3(0, 0, -1))), line = unit(v3(0, k->fore_up, -clampf(len(v), k->fore0, k->fore1)), v3(0, 0, -1));
        float off = acosf(fminf(1, dot(l, line))) / DEG;
        CHECK(p.out.two && off < 1, "%g degrees off the second hand", off);
        CHECK(len(sub(pose_in(&p.out.hand[o]).p, hand.p)) < 20, "the hand is drawn far from itself");
    }
    float kick = p.out.kick;
    p.squeeze[OTHER] = 0;
    play_wait(&p, 0.5f);
    CHECK(!p.out.two && p.ev[D1C_EV_ONE] == 1 && p.out.kick > kick && p.out.hold == 0, "after letting go");
    CHECK(!p.g.grenades, "%d grenades", p.g.grenades);
    play_end(&p);

    // A pistol has no fore-end: the hand cups its grip.
    start(&p);
    p.g.gun[0] = (PlayGun){9, 9, 100, 9, 2, 2};
    play_to(&p, OTHER, 11, -30, 35, 0, 0);
    play_go(&p, 0.4f);
    play_squeeze(&p, OTHER, 1);
    play_wait(&p, 0.3f);
    CHECK(p.out.kind == D1C_HAND_CANNON && p.out.two, "kind %d", p.out.kind);
    play_end(&p);

    // Handed over, and fired with the other trigger; the other way back.
    start(&p);
    for (int i = 0; i < 2; i++) {
        int from = i ? OTHER : GUN, to = 1 - from;
        play_to(&p, GUN, 3, -25, 34, 0, 0);
        play_to(&p, OTHER, -3, -25, 34, 0, 0);
        play_go(&p, 0.4f);
        play_squeeze(&p, to, 1);
        play_wait(&p, 0.3f);
        play_click(&p, from, 0.15f);
        play_squeeze(&p, to, 0);
        CHECK(p.out.gun == play_hand(&p, to) && p.ev[D1C_EV_HANDED] == i + 1, "not handed over");
        rest(&p);
        int shots = p.g.shots;
        p.trigger[from] = 1, play_wait(&p, 0.2f), p.trigger[from] = 0;
        CHECK(p.g.shots == shots, "the empty hand fired");
        p.trigger[to] = 1, play_wait(&p, 0.2f), p.trigger[to] = 0;
        CHECK(p.g.shots > shots, "the hand with the gun didn't fire");
        play_wait(&p, 0.3f);
    }
    CHECK(!p.g.melees && !p.g.grenades, "%d melees, %d grenades", p.g.melees, p.g.grenades);
    play_end(&p);
}

static void at_the_eye(void) {
    g_case = "sights";
    Play p;
    start(&p);
    const D1CarryFeel* k = &p.c.kind[D1C_SCOUT];
    // The eyes are 14.7 over the neck and 10.5 ahead of it, 3.2 to each side.
    for (int e = 0; e < 2; e++) {
        float x = (e ? 3.2f : -3.2f) * (g_how.left ? -1.0f : 1.0f);
        play_to(&p, GUN, x, 14.7f - k->sight_up, 32, 0, 0);
        play_go(&p, 0.4f);
        play_wait(&p, 0.3f);
        CHECK(p.out.sights && p.out.eye == e && (p.out.press & D1C_PAD_L2) && p.g.l2, "eye %d", e);
        // It wanders about the way up, or trembles across the way down: up stays up.
        int changes = p.ev[D1C_EV_SIGHTS_UP] + p.ev[D1C_EV_SIGHTS_DOWN];
        for (int i = 0; i < 8; i++) {
            p.at[GUN].y = 14.7f - k->sight_up - p.c.sight_in + (i & 1 ? 1.5f : -1.5f);
            play_wait(&p, 0.3f);
        }
        CHECK(p.ev[D1C_EV_SIGHTS_UP] + p.ev[D1C_EV_SIGHTS_DOWN] == changes, "wandering ends it");
        for (int i = 0; i < 200; i++) {
            p.at[GUN].y = 14.7f - k->sight_up - p.c.sight_out + (i & 1 ? 1.5f : -1.5f);
            play_step(&p);
        }
        CHECK(p.ev[D1C_EV_SIGHTS_UP] + p.ev[D1C_EV_SIGHTS_DOWN] == changes, "flickers");
        play_to(&p, GUN, AIMING);
        play_go(&p, 0.3f);
        play_wait(&p, 0.3f);
        CHECK(!p.out.sights && !p.g.l2, "still up");
    }
    // Before the face but turned away is no aiming.
    play_to(&p, GUN, 3.2f, 5, 32, 60, 0);
    play_go(&p, 0.4f);
    play_wait(&p, 0.4f);
    CHECK(!p.out.sights, "the barrel points elsewhere");
    play_end(&p);
}

static void reloads(void) {
    g_case = "reload";
    Play p;
    start(&p);
    // Empty: it waits, however long, and clicks.
    play_empty(&p);
    CHECK(p.ev[D1C_EV_EMPTY] == 1, "%d", p.ev[D1C_EV_EMPTY]);
    play_wait(&p, 5);
    p.trigger[GUN] = 1, play_wait(&p, 0.2f), p.trigger[GUN] = 0;
    play_wait(&p, 0.2f);
    CHECK(!p.g.own_reloads && !p.g.phase && p.ev[D1C_EV_DRY] == 1 && !p.g.clicks, "%d own, %d dry, %d of the game's", p.g.own_reloads, p.ev[D1C_EV_DRY], p.g.clicks);
    CHECK(p.out.rack.show > 0.99f && p.out.rack.glow > 0.3f, "nothing glows at the hip");
    grab(&p);
    CHECK(p.ev[D1C_EV_TAKEN] == 1 && p.out.mag.stage == D1C_MAG_HAND && p.out.mag.hand == play_hand(&p, OTHER), "stage %d", p.out.mag.stage);
    CHECK(p.out.rack.show == 0, "it still hangs at the hip");
    CHECK(p.g.gun[0].mag == 0, "rounds from nowhere");
    to_gun(&p);
    CHECK(p.ev[D1C_EV_SEATED] + p.ev[D1C_EV_SLAMMED] == 1 && p.ev[D1C_EV_LOADING] == 1, "%d", p.ev[D1C_EV_SEATED]);
    play_wait(&p, 3);
    CHECK(p.g.gun[0].mag == 18 && p.ev[D1C_EV_LOADED] == 1 && p.g.reloads == 1 && !p.g.own_reloads, "%d rounds, %d reloads", p.g.gun[0].mag, p.g.reloads);
    CHECK(!p.g.grenades && !p.g.melees && !p.ev[D1C_EV_DROPPED], "%d grenades", p.g.grenades);

    // Dropped halfway: nothing is lost, and the next one is there.
    play_empty(&p);
    play_wait(&p, 0.5f);
    int reserve = p.g.gun[0].reserve;
    grab(&p);
    play_to(&p, OTHER, -28, -38, 18, 0, 0);
    play_go(&p, 0.2f);
    play_squeeze(&p, OTHER, 0);
    play_wait(&p, 0.3f);
    CHECK(p.ev[D1C_EV_DROPPED] == 1 && p.out.mag.stage == D1C_MAG_NONE && p.g.gun[0].reserve == reserve && !p.g.gun[0].mag, "%d dropped", p.ev[D1C_EV_DROPPED]);
    CHECK(!p.g.grenades, "the squeeze that held it threw a grenade");
    rest(&p);
    grab(&p);
    // Let go of once the magnet has it: it goes in all the same.
    play_look(&p, 0, 0, 0.2f);
    play_to(&p, OTHER, AT_WELL);
    int n = 0;
    for (; n < 400 && p.out.mag.stage != D1C_MAG_MAGNET; n++) {
        p.at[OTHER].x = fminf(p.at[OTHER].x + 60 / p.hz, 14);
        play_step(&p);
    }
    CHECK(n < 400, "no magnet");
    play_squeeze(&p, OTHER, 0);
    play_wait(&p, 4);
    CHECK(p.g.gun[0].mag == 18, "%d rounds", p.g.gun[0].mag);
    play_end(&p);

    // Slammed in: fast along the well's line.
    start(&p);
    play_empty(&p);
    grab(&p);
    play_look(&p, 0, 0, 0.2f);
    play_to(&p, OTHER, 14, -64, 22, 0, 0);
    play_go(&p, 0.35f);
    play_to(&p, OTHER, 14, -34, 27, 0, 0);
    play_go_as(&p, 0.14f, 0);
    play_squeeze(&p, OTHER, 0);
    play_wait(&p, 0.3f);
    CHECK(p.ev[D1C_EV_SLAMMED] == 1 && !p.ev[D1C_EV_SEATED], "%d slammed", p.ev[D1C_EV_SLAMMED]);
    play_end(&p);

    // A tap at the magazine on arrival, the eyes ahead, was a grenade: late, but the game gets it. The gun still waits.
    start(&p);
    play_empty(&p);
    play_wait(&p, 0.3f);
    play_to(&p, OTHER, MAG_AT_HIP);
    play_go(&p, 0.4f);
    play_click(&p, OTHER, 0.12f);
    play_wait(&p, 0.3f);
    CHECK(p.g.grenades == 1 && p.out.mag.stage == D1C_MAG_NONE && !p.ev[D1C_EV_DROPPED] && !p.g.gun[0].mag, "%d grenades", p.g.grenades);
    // The tracking jumps toward the well while the magnet has it: in, but no slam.
    grab(&p);
    play_look(&p, 0, 0, 0.2f);
    play_to(&p, OTHER, -24, -100, 10, 0, 0);  // well round the gun, or the magnet has it on the way
    play_go(&p, 0.4f);
    play_to(&p, OTHER, 14, -100, 30, 0, 0);
    play_go(&p, 0.4f);
    CHECK(p.out.mag.stage == D1C_MAG_HAND, "stage %d", p.out.mag.stage);
    for (int i = 0; i < 400 && p.out.mag.stage != D1C_MAG_MAGNET; i++) {
        p.at[OTHER].y += 30 / p.hz;
        play_step(&p);
    }
    CHECK(p.out.mag.stage == D1C_MAG_MAGNET, "no magnet, stage %d at %g", p.out.mag.stage, p.at[OTHER].y);
    p.at[OTHER].y += 16;
    play_wait(&p, 1);
    CHECK(p.ev[D1C_EV_SEATED] == 1 && !p.ev[D1C_EV_SLAMMED], "%d slammed", p.ev[D1C_EV_SLAMMED]);
    play_end(&p);

    // The gun onto the hip's magazine, and up again at once.
    start(&p);
    play_empty(&p);
    play_wait(&p, 0.3f);
    play_to(&p, GUN, -16, -38, 14, -10, -25);
    play_to(&p, OTHER, -30, -20, 25, 0, 0);
    play_go(&p, 0.4f);
    play_wait(&p, 0.1f);
    rest(&p);
    play_wait(&p, 2);
    CHECK(p.g.gun[0].mag == 18 && p.g.reloads == 1 && p.ev[D1C_EV_TAKEN] == 1 && !p.g.own_reloads, "%d rounds, %d taken", p.g.gun[0].mag, p.ev[D1C_EV_TAKEN]);
    play_end(&p);

    // Rounds left: only with the eyes on it. Full: never. Shell by shell: the game goes on by itself.
    start(&p);
    grab(&p);
    CHECK(!p.ev[D1C_EV_TAKEN] && p.g.grenades == 1, "a full gun took one");
    play_squeeze(&p, OTHER, 0);
    rest(&p);
    draw(&p, 1);
    play_wait(&p, 1);
    p.trigger[GUN] = 1, play_wait(&p, 0.35f), p.trigger[GUN] = 0;
    play_wait(&p, 0.5f);
    int left = p.g.gun[1].mag;
    CHECK(left > 0 && left < 5, "%d", left);
    play_look(&p, 0, 0, 0.1f);
    play_to(&p, OTHER, MAG_AT_HIP);
    play_go(&p, 0.4f);
    play_click(&p, OTHER, 0.2f);
    CHECK(!p.ev[D1C_EV_TAKEN] && p.g.grenades == 2, "%d taken without a look, %d grenades", p.ev[D1C_EV_TAKEN], p.g.grenades);
    rest(&p);
    grab(&p);
    to_gun(&p);
    CHECK(p.ev[D1C_EV_OUT] == 1, "the old one stayed in");
    play_wait(&p, 4);
    CHECK(p.g.gun[1].mag == 5 && p.g.reloads == 1, "%d shells", p.g.gun[1].mag);
    // Nothing in reserve
    p.g.gun[1].reserve = 0;
    play_empty(&p);
    grab(&p);
    CHECK(p.ev[D1C_EV_NOTHING_LEFT] == 1 && p.out.mag.stage == D1C_MAG_NONE, "%d", p.ev[D1C_EV_NOTHING_LEFT]);
    play_end(&p);

    // The game is deaf: asked a few times, told, and then it may do it by itself.
    start(&p);
    p.g.deaf = 1;
    play_empty(&p);
    grab(&p);
    to_gun(&p);
    play_wait(&p, 5);
    CHECK(p.ev[D1C_EV_NOT_LOADED] == 1 && p.g.own_reloads == 1 && p.g.gun[0].mag == 18, "%d told, %d own", p.ev[D1C_EV_NOT_LOADED], p.g.own_reloads);
    play_end(&p);

    // Nothing can hold its own reload back: then the game reloads as ever, a magazine in the hand is let go, and nothing is loaded twice.
    start(&p);
    p.g.holds = 0;
    p.g.gun[0].empty_s = 1.0f;
    play_empty(&p);
    CHECK(!p.out.take_trigger[p.out.gun] && !p.out.hold_reload, "holds what it can't");
    grab(&p);
    to_gun(&p);
    play_wait(&p, 3);
    CHECK(p.g.gun[0].mag == 18 && p.g.own_reloads == 1 && p.g.reloads == 0, "%d own, %d asked for", p.g.own_reloads, p.g.reloads);
    play_end(&p);

    // Another weapon while a magazine is in the hand
    start(&p);
    p.g.gun[1].mag = 0;  // one that wants a magazine as well, but not this one
    play_empty(&p);
    grab(&p);
    p.g.slot = 1;  // from one step to the next
    play_wait(&p, 0.2f);
    CHECK(p.out.mag.stage == D1C_MAG_NONE && p.ev[D1C_EV_DROPPED] == 1 && p.g.slot == 1, "stage %d", p.out.mag.stage);
    play_end(&p);
}

// ---- The traps ----
static void relaxed_arms(void) {
    g_case = "relaxed arms";
    Play p;
    start(&p);
    draw(&p, 1);  // so that the primary hangs at the hip
    play_wait(&p, 1);
    int melees = 0, grenades = 0, drawn = p.ev[D1C_EV_DRAWN];
    p.trigger[GUN] = 1, play_wait(&p, 0.2f), p.trigger[GUN] = 0;  // and a round is gone
    // Every place an arm hung in runs 68 and 69, squeezed at once, soon and late.
    for (float x = 20; x <= 30; x += 5)
        for (float y = -62; y <= -45; y += 5.6f)
            for (float z = -6; z <= 15; z += 7)
                for (int late = 0; late < 3; late++) {
                    rest(&p);
                    play_to(&p, GUN, x, y, z, 0, -60);
                    play_to(&p, OTHER, -x, y, z, 0, -60);
                    play_go(&p, 0.5f);
                    play_wait(&p, late == 0 ? 0 : late == 1 ? 0.6f : 3.0f);
                    play_click(&p, GUN, 0.2f);
                    play_click(&p, OTHER, 0.2f);
                    melees++, grenades++;
                    CHECK(p.ev[D1C_EV_DRAWN] == drawn && !p.ev[D1C_EV_TAKEN], "at %g %g %g, %d: a hanging arm took something", x, y, z, late);
                    CHECK(p.g.melees == melees && p.g.grenades == grenades, "at %g %g %g, %d: %d of %d melees, %d of %d grenades", x, y, z, late, p.g.melees, melees, p.g.grenades, grenades);
                }
    // Aiming (run 68) and at rest with the elbows bent, the nearest it came to a shoulder (run 69)
    static const float held[][3] = {{17, 10, 14}, {0, -25, 25}, {30, -25, 45}, {0, 0, 25}, {30, 0, 45}, {15, -12, 35}, {20, -11, 9}, {20, -30, 28}, {12, -35, 20}};
    for (int i = 0; i < N(held); i++) {
        play_to(&p, GUN, held[i][0], held[i][1], held[i][2], 0, 0);
        play_to(&p, OTHER, -held[i][0] - 20, held[i][1] - 5, held[i][2], 0, 0);  // well away from the gun
        play_go(&p, 0.4f);
        play_wait(&p, i & 1 ? 0.0f : 1.0f);
        play_click(&p, GUN, 0.2f);
        melees++;
        CHECK(p.g.melees == melees && p.ev[D1C_EV_DRAWN] == drawn, "held at %g %g %g", held[i][0], held[i][1], held[i][2]);
    }
    // It lies on the primary's very place, the eyes ahead: nobody who draws lies there for three seconds.
    rest(&p);
    play_to(&p, GUN, 24, -36, 2, 0, -40);
    play_to(&p, OTHER, OTHER_READY);
    play_go(&p, 0.4f);
    play_wait(&p, 3);
    play_click(&p, GUN, 0.2f);
    CHECK(p.g.melees == ++melees && p.ev[D1C_EV_DRAWN] == drawn, "a hand that lies at the hip");
    // Somebody sets the shoulders' places far too large: what is nearer to the hip is still at the hip.
    p.c.shoulder_size = 60, p.c.shoulder_front = 50;
    play_pick(&p.g, 1);  // so that the special hangs there
    play_to(&p, GUN, 24, -46, 0, 0, -60);
    play_go(&p, 0.4f);
    play_wait(&p, 3);
    play_click(&p, GUN, 0.2f);
    CHECK(p.g.melees == ++melees && p.ev[D1C_EV_DRAWN] == drawn && p.g.slot == 0, "a hanging arm is behind the shoulder");
    play_end(&p);

    // A gun raised beside the ear, 14 ahead of the neck: held, not put away.
    start(&p);
    play_to(&p, GUN, 17, 10, 14, 0, 60);
    play_go(&p, 0.4f);
    play_click(&p, GUN, 0.2f);
    CHECK(p.g.melees == 1 && !p.ev[D1C_EV_ASKED], "a raised gun was put away");
    play_end(&p);

    // The six reaches over the shoulder of run 69: all of them do take it.
    static const float reach[][3] = {{12, 10, 5}, {18, 19, -10}, {12, 19, -10}, {18, 10, 5}, {15, 14, -3}, {17, 12, 0}};
    for (int i = 0; i < N(reach); i++) {
        start(&p);
        play_to(&p, GUN, reach[i][0], reach[i][1], reach[i][2], 0, 70);
        play_go(&p, 0.35f);
        play_click(&p, GUN, 0.15f);
        play_wait(&p, 1.5f);
        CHECK(p.g.slot == 1 && !p.g.melees, "reach %d was not one", i);
        play_end(&p);
    }
}

static void lost_hands(void) {
    g_case = "lost hands";
    Play p;
    // Not seen from beside the head on, the place only guessed and sliding: still the holster.
    start(&p);
    play_to(&p, GUN, 16, 4, 12, 0, 60);
    play_go(&p, 0.25f);
    p.unseen[GUN] = 1;
    play_to(&p, GUN, OVER_SHOULDER(1));
    play_go(&p, 0.2f);
    p.gone[GUN] = 1;
    play_wait(&p, 0.8f);
    play_click(&p, GUN, 0.15f);
    p.gone[GUN] = p.unseen[GUN] = 0;
    play_to(&p, GUN, AIMING);
    play_go(&p, 0.4f);
    play_wait(&p, 0.8f);
    CHECK(p.g.slot == 1 && !p.g.melees, "slot %d, %d melees", p.g.slot, p.g.melees);
    // Gone before it got there, but on its way: it would have arrived.
    play_wait(&p, 0.5f);
    play_to(&p, GUN, OVER_SHOULDER(-1));
    memcpy(p.from, p.at, sizeof p.from);
    for (int i = 1, n = (int)(0.4f * p.hz); i <= n; i++) {
        float t = (float)i / (float)n;
        p.at[GUN] = (PlayAt){mix(14, -15, t), mix(-27, 14, t), mix(34, -4, t), 0, 0};
        play_step(&p);
        if (short_of(&p.c, p.s->hand[play_hand(&p, GUN)].raw, OFF) < 12) break;
    }
    p.gone[GUN] = 1;
    play_wait(&p, 0.3f);
    play_click(&p, GUN, 0.15f);
    p.gone[GUN] = 0;
    play_to(&p, GUN, AIMING);
    play_go(&p, 0.4f);
    play_wait(&p, 1.2f);
    CHECK(p.g.slot == 2 && !p.g.melees, "slot %d, %d melees", p.g.slot, p.g.melees);
    draw(&p, 1);
    play_wait(&p, 1.5f);
    // Lost for a moment with the arm at rest: no weapon, and the squeeze is the game's.
    play_to(&p, GUN, HANGING(1));
    play_go(&p, 0.5f);
    p.gone[GUN] = 1, play_wait(&p, 0.3f), p.gone[GUN] = 0;
    play_wait(&p, 0.2f);
    play_click(&p, GUN, 0.15f);
    CHECK(p.g.slot == 1 && p.g.melees == 1, "slot %d, %d melees", p.g.slot, p.g.melees);
    play_end(&p);

    // With a magazine in the hand
    start(&p);
    play_empty(&p);
    grab(&p);
    p.gone[OTHER] = 1, play_wait(&p, 0.4f), p.gone[OTHER] = 0;
    play_wait(&p, 0.1f);
    for (int i = 0; i < 5; i++) {  // a finger that slackens for a moment
        p.squeeze[OTHER] = 0, play_wait(&p, 0.05f);
        p.squeeze[OTHER] = 1, play_wait(&p, 0.1f);
    }
    CHECK(p.out.mag.stage == D1C_MAG_HAND && !p.g.grenades && p.ev[D1C_EV_TAKEN] == 1, "stage %d, %d grenades, %d taken", p.out.mag.stage, p.g.grenades, p.ev[D1C_EV_TAKEN]);
    to_gun(&p);
    play_wait(&p, 3);
    CHECK(p.g.gun[0].mag == 18, "%d rounds", p.g.gun[0].mag);
    // Lost for good: the game loads by itself, for nobody else can.
    play_empty(&p);
    p.gone[OTHER] = p.asleep[OTHER] = 1;
    play_wait(&p, 5);
    CHECK(p.g.own_reloads == 1 && p.g.gun[0].mag == 18, "%d own", p.g.own_reloads);
    play_end(&p);

    // The second hand on the gun: a moment is nothing, a long time ends it, and its closed grip throws nothing when it is back.
    start(&p);
    play_to(&p, OTHER, 7, -23, 60, 0, 0);
    play_go(&p, 0.4f);
    play_squeeze(&p, OTHER, 1);
    p.gone[OTHER] = 1, play_wait(&p, 0.3f), p.gone[OTHER] = 0;
    play_wait(&p, 0.2f);
    CHECK(p.out.two && p.ev[D1C_EV_ONE] == 0, "a moment ended it");
    p.gone[OTHER] = 1, play_wait(&p, 1.0f), p.gone[OTHER] = 0;
    play_wait(&p, 0.2f);
    CHECK(!p.out.two && p.ev[D1C_EV_ONE] == 1 && !p.g.grenades, "%d grenades", p.g.grenades);
    play_squeeze(&p, OTHER, 0);
    // The controller falls asleep closed and wakes up closed behind the shoulder: that is no new squeeze.
    rest(&p);
    play_squeeze(&p, GUN, 1);
    p.asleep[GUN] = p.gone[GUN] = 1;
    play_wait(&p, 1);
    play_to(&p, GUN, OVER_SHOULDER(1));
    play_go(&p, 0.3f);
    p.asleep[GUN] = p.gone[GUN] = 0;
    play_wait(&p, 0.5f);
    CHECK(p.g.slot == 0 && !p.ev[D1C_EV_ASKED], "waking up took a weapon");
    play_end(&p);

    // The tracking jumps by a metre and back: neither a slam nor a weapon.
    start(&p);
    play_empty(&p);
    grab(&p);
    play_look(&p, 0, 0, 0.2f);
    for (int i = 0; i < 6; i++) {
        PlayAt at = p.at[OTHER];
        p.at[OTHER] = (PlayAt){14, -36, 27, 0, 0};
        play_step(&p);
        p.at[OTHER] = at;
        play_wait(&p, 0.1f);
    }
    CHECK(!p.ev[D1C_EV_SLAMMED], "a jump was a slam");
    play_end(&p);
}

static void one_place(void) {
    g_case = "both hands at one place";
    Play p;
    start(&p);
    // Folded before the belly, both grips at once, one after the other, and again: nothing changes hands and no weapon either.
    play_to(&p, GUN, 2, -35, 28, 0, 0);
    play_to(&p, OTHER, -2, -35, 28, 0, 0);
    play_go(&p, 0.4f);
    for (int i = 0; i < 4; i++) {
        p.squeeze[0] = p.squeeze[1] = 1;
        play_wait(&p, 0.3f);
        p.squeeze[0] = p.squeeze[1] = 0;
        play_wait(&p, 0.3f);
    }
    for (int i = 0; i < 4; i++) play_click(&p, GUN, 0.2f);
    p.squeeze[OTHER] = 1, play_wait(&p, 0.05f);  // nearly together
    play_click(&p, GUN, 0.1f);
    play_squeeze(&p, OTHER, 0);
    play_wait(&p, 0.2f);
    CHECK(p.out.gun == play_hand(&p, GUN) && !p.ev[D1C_EV_HANDED] && !p.ev[D1C_EV_ASKED], "%d handed over", p.ev[D1C_EV_HANDED]);
    CHECK(p.g.melees == 9, "%d of 9 melees", p.g.melees);
    // Exactly the same place: nothing divides by nothing.
    p.at[OTHER] = p.at[GUN];
    p.squeeze[OTHER] = 1;
    play_wait(&p, 0.5f);
    for (int i = 0; i < 4; i++) CHECK(isfinite(p.out.at.q[i]) && isfinite(p.out.hand[0].pos[i % 3]), "not a number");
    play_squeeze(&p, OTHER, 0);
    // Both behind one shoulder: one of them takes it.
    rest(&p);
    play_to(&p, GUN, OVER_SHOULDER(-1));
    play_to(&p, OTHER, OVER_SHOULDER(-1));
    play_go(&p, 0.45f);
    p.squeeze[0] = p.squeeze[1] = 1;
    play_wait(&p, 0.2f);
    p.squeeze[0] = p.squeeze[1] = 0;
    play_wait(&p, 1.5f);
    CHECK(p.g.slot == 2 && p.ev[D1C_EV_DRAWN] == 1 && p.ev[D1C_EV_ASKED] == 1, "slot %d, asked %d times", p.g.slot, p.ev[D1C_EV_ASKED]);
    play_end(&p);
}

static void turning(void) {
    g_case = "turning";
    Play p;
    start(&p);
    // The whole body, all the way round, walking about the room: the holsters go with it.
    for (int i = 0; i < 9; i++) {
        float from = p.facing, x = p.sit_x;
        for (int k = 1, n = (int)p.hz; k <= n; k++) {
            p.facing = from + 45 * smooth((float)k / (float)n);
            p.sit_x = x + 0.1f * (float)k / (float)n;
            play_step(&p);
        }
        play_wait(&p, 0.5f);
        int slot = i % 2 ? 0 : 1;
        draw(&p, slot);
        play_wait(&p, 1);
        CHECK(p.g.slot == slot, "turned by %g: slot %d", p.facing, p.g.slot);
    }
    // A quick half turn, the arms hanging: nothing is taken on the way.
    int asked = p.ev[D1C_EV_ASKED], melees = p.g.melees;
    play_to(&p, GUN, HANGING(1));
    play_to(&p, OTHER, HANGING(-1));
    play_go(&p, 0.5f);
    for (int k = 0; k < (int)(0.5f * p.hz); k++) {
        p.facing += 180 / (0.5f * p.hz);
        p.squeeze[GUN] = (k / 8) & 1;
        play_step(&p);
    }
    p.squeeze[GUN] = 0;
    play_wait(&p, 0.3f);
    CHECK(p.ev[D1C_EV_ASKED] == asked && p.g.melees > melees, "%d", p.ev[D1C_EV_ASKED] - asked);
    // Only the head, as far as a neck goes: the holster stays behind the shoulder.
    rest(&p);
    for (int side = -1; side <= 1; side += 2) {
        int slot = p.g.slot == 1 ? 2 : 1;
        play_look(&p, 60 * (float)side, 10, 0.3f);
        draw(&p, slot);
        play_look(&p, 0, 0, 0.3f);
        play_wait(&p, 1.6f);
        CHECK(p.g.slot == slot, "looking %d: slot %d, not %d", side, p.g.slot, slot);
    }
    play_end(&p);
}

static void sitting(void) {
    g_case = "sitting";
    Play p;
    start(&p);
    p.stand = 1.05f;  // the neck of somebody in a chair
    play_wait(&p, 1);
    for (int i = 0; i < 4; i++) {
        int slot = (int[]){1, 0, 2, 0}[i];
        draw(&p, slot);
        play_wait(&p, 1.6f);
        CHECK(p.g.slot == slot, "slot %d, not %d", p.g.slot, slot);
    }
    draw(&p, 1);
    play_wait(&p, 1.6f);
    p.trigger[GUN] = 1, play_wait(&p, 0.2f), p.trigger[GUN] = 0;
    // The hands on the thighs, or on arm rests [ours: no recording of somebody sitting]
    static const float at[][3] = {{14, -48, 28}, {18, -45, 32}, {25, -32, 22}, {26, -36, 26}};
    int melees = p.g.melees, grenades = p.g.grenades, drawn = p.ev[D1C_EV_DRAWN];
    for (int i = 0; i < N(at); i++) {
        play_to(&p, GUN, at[i][0], at[i][1], at[i][2], 0, -10);
        play_to(&p, OTHER, -at[i][0], at[i][1], at[i][2], 0, -10);
        play_go(&p, 0.5f);
        play_wait(&p, 0.5f);
        play_click(&p, GUN, 0.2f);
        play_click(&p, OTHER, 0.2f);
        melees++, grenades++;
        CHECK(p.g.melees == melees && p.g.grenades == grenades && p.ev[D1C_EV_DRAWN] == drawn, "hands at rest at %g %g %g", at[i][0], at[i][1], at[i][2]);
    }
    play_end(&p);
}

static void menus(void) {
    g_case = "menus";
    Play p;
    start(&p);
    // A menu over a squeeze behind the shoulder: the menu's. Still closed afterwards, it is no new one.
    play_to(&p, GUN, OVER_SHOULDER(1));
    play_go(&p, 0.4f);
    p.in.mode = D1C_PAUSED;
    play_wait(&p, 0.3f);
    CHECK(!p.out.take_grip[0] && !p.out.take_grip[1] && !p.out.press && !p.out.ask && !p.out.hold_reload, "we hold on to the menu's buttons");
    p.squeeze[GUN] = 1;
    play_wait(&p, 0.3f);
    p.in.mode = D1C_PLAY;
    play_wait(&p, 0.5f);
    CHECK(!p.ev[D1C_EV_ASKED] && p.g.slot == 0, "the menu's squeeze took a weapon");
    p.squeeze[GUN] = 0;
    rest(&p);
    // One that was ours stays ours, or the menu would be pressed by it.
    play_to(&p, OTHER, 7, -23, 60, 0, 0);
    play_go(&p, 0.4f);
    play_squeeze(&p, OTHER, 1);
    CHECK(p.out.two, "two hands");
    p.in.mode = D1C_PAUSED;
    play_wait(&p, 1);
    CHECK(p.out.take_grip[play_hand(&p, OTHER)], "the grip on the gun pressed something in the menu");
    p.in.mode = D1C_PLAY;
    play_wait(&p, 0.5f);
    CHECK(p.out.two && !p.g.grenades, "after the menu");
    play_squeeze(&p, OTHER, 0);
    rest(&p);
    // A magazine in the hand waits for the end of the menu
    play_empty(&p);
    grab(&p);
    p.in.mode = D1C_PAUSED, play_wait(&p, 5), p.in.mode = D1C_PLAY;
    play_wait(&p, 0.1f);
    CHECK(p.out.mag.stage == D1C_MAG_HAND, "stage %d", p.out.mag.stage);
    to_gun(&p);
    play_wait(&p, 3);
    CHECK(p.g.gun[0].mag == 18, "%d rounds", p.g.gun[0].mag);
    // A cutscene: gone, and nothing is held back in it; the closed hand throws no grenade when the game goes on.
    play_empty(&p);
    grab(&p);
    int before = p.g.grenades;
    p.in.mode = D1C_AWAY, play_wait(&p, 1);
    CHECK(p.out.mag.stage == D1C_MAG_NONE && !p.out.hold_reload && !p.out.take_trigger[0] && !p.out.take_trigger[1], "still on in a cutscene");
    play_wait(&p, 5);
    p.in.mode = D1C_PLAY, play_wait(&p, 0.5f);
    CHECK(p.g.grenades == before && p.out.mag.stage == D1C_MAG_NONE, "%d grenades", p.g.grenades - before);
    play_squeeze(&p, OTHER, 0);
    // The frames stop for two seconds with a hand on its way to the holster
    rest(&p);
    play_to(&p, GUN, 16, 0, 20, 0, 40);
    play_go(&p, 0.2f);
    p.in.time += 2;
    p.at[GUN] = (PlayAt){OVER_SHOULDER(1)};
    p.squeeze[GUN] = 1;
    play_wait(&p, 0.5f);
    CHECK(!p.ev[D1C_EV_ASKED], "a squeeze nobody saw close");
    // ... or with the open hand there already
    p.squeeze[GUN] = 0;
    play_wait(&p, 0.5f);
    p.in.time += 2;
    p.squeeze[GUN] = 1;
    play_wait(&p, 0.5f);
    CHECK(!p.ev[D1C_EV_ASKED], "a squeeze nobody saw close, behind the shoulder");
    play_end(&p);

    // The game can't be read, or a super's weapon is in the hands: no holsters, every squeeze the game's.
    start(&p);
    p.g.known = 0;
    play_wait(&p, 0.2f);
    draw(&p, 1);
    CHECK(!p.ev[D1C_EV_ASKED] && p.g.melees == 1, "swaps in the dark");
    p.g.known = 1;
    p.g.gun[3] = (PlayGun){3, 3, 0, 3, 0, 0};
    p.g.slot = 3;
    play_wait(&p, 0.2f);
    draw(&p, 1);
    CHECK(!p.ev[D1C_EV_ASKED] && p.g.melees == 2 && p.out.kind == D1C_SUPER_GUN, "took the Golden Gun away");
    play_end(&p);

    // Off is off.
    start(&p);
    p.c.on = 0;
    play_wait(&p, 0.2f);
    draw(&p, 1);
    CHECK(!p.ev[D1C_EV_ASKED] && p.g.melees == 1 && !p.out.hold_reload, "off");
    play_end(&p);
}

static void haste(void) {
    g_case = "haste";
    Play p;
    // Right after a shot, and swinging past: the game's.
    start(&p);
    play_to(&p, GUN, OVER_SHOULDER(1));
    p.trigger[GUN] = 1;
    play_go(&p, 0.3f);
    play_click(&p, GUN, 0.1f);
    CHECK(!p.ev[D1C_EV_ASKED] && p.g.melees == 1, "a gun that fires was put away");
    p.trigger[GUN] = 0;
    rest(&p);
    play_to(&p, GUN, 16, 60, -60, 0, 0);
    p.squeeze[GUN] = 0;
    memcpy(p.from, p.at, sizeof p.from);
    for (int i = 1, n = (int)(0.15f * p.hz); i <= n; i++) {
        float t = (float)i / (float)n;
        p.at[GUN] = (PlayAt){16, mix(-27, 60, t), mix(34, -60, t), 0, 0};
        p.squeeze[GUN] = t > 0.55f;
        play_step(&p);
    }
    CHECK(!p.ev[D1C_EV_ASKED], "a hand that swings past took a weapon");
    p.squeeze[GUN] = 0;
    rest(&p);
    // Closed on the way there: the game's, until it opens, wherever it goes.
    play_squeeze(&p, GUN, 1);
    int melees = p.g.melees;
    play_to(&p, GUN, OVER_SHOULDER(1));
    play_go(&p, 0.4f);
    play_wait(&p, 0.5f);
    CHECK(!p.ev[D1C_EV_ASKED] && p.g.melees == melees, "carried in");
    p.squeeze[GUN] = 0;
    play_wait(&p, 0.1f);
    play_click(&p, GUN, 0.1f);
    CHECK(p.ev[D1C_EV_ASKED] == 1, "opened and closed there");
    play_end(&p);
}

// The gun is steadier than the hand while that is still, and never far behind it when it turns; more so in both hands.
static void steady(void) {
    g_case = "steady";
    Play p;
    start(&p);
    p.c.sway = 0;
    play_wait(&p, 0.5f);
    float still[2], late[2];
    for (int two = 0; two < 2; two++) {
        if (two) {
            play_to(&p, OTHER, 14, -25, 64, 0, 0);
            play_go(&p, 0.4f);
            play_squeeze(&p, OTHER, 1);
            play_wait(&p, 0.5f);
            CHECK(p.out.two, "two hands");
        }
        Q4 middle = {p.out.at.q[0], p.out.at.q[1], p.out.at.q[2], p.out.at.q[3]};
        still[two] = late[two] = 0;
        for (int i = 0; i < 300; i++) {  // a tremor as measured in runs 69 and 70: 0.03 to 0.06 degrees over 8 Hz
            float d = 0.06f * sinf(2 * PI * 10 * (float)i / p.hz);
            p.at[GUN].yaw = d;
            p.at[OTHER].x = 14 + 30 * sinf(d * DEG);
            play_step(&p);
            Q4 q = {p.out.at.q[0], p.out.at.q[1], p.out.at.q[2], p.out.at.q[3]};
            if (i > 60) still[two] = fmaxf(still[two], qangle(q, middle));
        }
        for (int i = 0; i < (int)p.hz; i++) {  // then round by 100 degrees a second
            float d = 100 * (float)i / p.hz;
            p.at[GUN].yaw = d;
            p.at[OTHER].x = 14 + 30 * sinf(d * DEG), p.at[OTHER].z = 34 + 30 * cosf(d * DEG);
            play_step(&p);
            Q4 q = {p.out.at.q[0], p.out.at.q[1], p.out.at.q[2], p.out.at.q[3]};
            late[two] = fmaxf(late[two], qangle(q, p.s->raw_q));
        }
        play_squeeze(&p, OTHER, 0);
        rest(&p);
    }
    float leash = p.c.one_leash * (1 + 2 * p.c.kind[D1C_SCOUT].heft);
    CHECK(still[0] < 0.055f && still[1] < 0.03f, "a tremor of 0.06 degrees leaves %g in one hand, %g in both", still[0], still[1]);
    CHECK(late[0] <= leash + 0.05f && late[1] <= p.c.two_leash + 0.1f, "behind by %g in one hand, %g in both", late[0], late[1]);
    // A leash that is all there is: a filter that hardly follows by itself is held by it.
    p.c.one_rest = 0.1f, p.c.one_rate = 0;
    float most = 0;
    for (int i = 0; i < (int)p.hz; i++) {
        p.at[GUN].yaw = 100 * (float)i / p.hz;
        play_step(&p);
        Q4 q = {p.out.at.q[0], p.out.at.q[1], p.out.at.q[2], p.out.at.q[3]};
        most = fmaxf(most, qangle(q, p.s->raw_q));
    }
    CHECK(most <= leash + 0.05f, "behind by %g", most);
    play_end(&p);
}

static void words(void) {
    g_case = "words";
    D1CarryConfig c;
    char said[64];
    d1_carry_defaults(&c);
    CHECK(d1_carry_words(&c, "hip_size 14\n# a remark\n reach = 20 ; two off;rocket.kick_one 2.5 # more\r\n", said, sizeof said) == 0, "%s", said);
    CHECK(c.hip_size == 14 && c.reach == 20 && c.two == 0 && c.kind[D1C_ROCKET].kick_one == 2.5f, "not set");
    CHECK(d1_carry_words(&c, "grab 3;reach 9999;reach x;rocket.nothing 1;gun.fore0 1;reach", said, sizeof said) == 6 && !strcmp(said, "grab 3") && c.reach == 20, "%s", said);
    for (int i = 0; i < N(k_word); i++) CHECK(k_word[i].def >= k_word[i].lo && k_word[i].def <= k_word[i].hi, "%s", k_word[i].name);
    for (int k = 0; k < D1C_KINDS; k++)
        for (int i = 0; i < N(k_kind_word); i++) {
            float v = *(const float*)((const char*)&k_kind[k] + k_kind_word[i].at);
            CHECK(v >= k_kind_word[i].lo && v <= k_kind_word[i].hi, "%s.%s", k_kind_name[k], k_kind_word[i].name);
        }
    for (int e = 0; e < D1C_EVENTS; e++) CHECK(k_event[e].name, "event %d has no name", e);
    for (float a = 0.001f; a < 179; a *= 1.7f) {
        float is = qangle(Q_ONE, qturn(v3(0, 1, 0), a * DEG));
        CHECK(fabsf(is - a) < 0.001f + a * 1e-4f, "%g degrees are %g", a, is);
    }
    D1CarryGame g = {.slot = 1, .size = 6, .per_load = 1};
    CHECK(d1_carry_guess(&g) == D1C_SHOTGUN, "%d", d1_carry_guess(&g));
}

// Hands that do anything at all: a squeeze is the game's or ours and never both, and no number breaks.
static u32 g_seed = 1;
static float rnd(float lo, float hi) { g_seed = g_seed * 1103515245u + 12345u; return lo + (hi - lo) * (float)((g_seed >> 8) & 0xFFFF) / 65535.0f; }
static void anything(void) {
    g_case = "anything";
    int drawn = 0, loaded = 0, two = 0, handed = 0;
    for (int run = 0; run < 60; run++) {
        g_seed = 1000u + (u32)run;
        Play p;
        g_how = (How){run & 1, (run >> 1) & 1, (run >> 2) & 1, (float[]){72, 90, 120}[run % 3], run & 8 ? 30.0f : 60.0f};
        start(&p);
        static const float spot[][3] = {{14, -27, 34}, {-14, -30, 28}, {24, -36, 3}, {-24, -42, 8}, {15, 14, -4}, {-15, 14, -4}, {6, -25, 62}, {25, -54, 4}, {-25, -54, 4}, {3, 5, 32}, {14, -40, 26}};
        for (int i = 0; i < 300; i++) {
            for (int r = 0; r < 2; r++) {
                const float* a = spot[(int)rnd(0, N(spot) - 0.01f)];
                play_to(&p, r, a[0] + rnd(-6, 6), a[1] + rnd(-6, 6), a[2] + rnd(-6, 6), rnd(-20, 20), rnd(-40, 40));
                p.unseen[r] = rnd(0, 1) < 0.1f;
                p.gone[r] = rnd(0, 1) < 0.05f;
                p.asleep[r] = rnd(0, 1) < 0.03f;
                p.trigger[r] = rnd(0, 1) < 0.3f;
            }
            p.in.mode = rnd(0, 1) < 0.03f ? (rnd(0, 1) < 0.5f ? D1C_PAUSED : D1C_AWAY) : D1C_PLAY;
            p.look_pitch = rnd(0, 1) < 0.4f ? -45 : 0;
            int n = (int)(rnd(0.05f, 0.5f) * p.hz);
            memcpy(p.from, p.at, sizeof p.from);
            for (int k = 1; k <= n; k++) {
                float t = smooth((float)k / (float)n);
                for (int r = 0; r < 2; r++) {
                    p.at[r] = (PlayAt){mix(p.from[r].x, p.to[r].x, t), mix(p.from[r].y, p.to[r].y, t), mix(p.from[r].z, p.to[r].z, t), p.to[r].yaw, p.to[r].pitch};
                    if (rnd(0, 1) < 0.02f) p.squeeze[r] = 1 - p.squeeze[r];
                }
                play_step(&p);
                const D1CarryOut* o = &p.out;
                for (int h = 0; h < 2; h++) {
                    CHECK(!(o->take_grip[h] && o->give_grip[h]), "both taken and given");
                    for (int c = 0; c < 3; c++) CHECK(isfinite(o->hand[h].pos[c]) && fabsf(o->hand[h].pos[c]) < 5, "a hand at %g", o->hand[h].pos[c]);
                    CHECK(o->buzz[h].strength >= 0 && o->buzz[h].strength <= 1, "a buzz of %g", o->buzz[h].strength);
                }
                float q = 0;
                for (int c = 0; c < 4; c++) q += o->at.q[c] * o->at.q[c] ;
                CHECK(fabsf(q - 1) < 1e-3f, "the gun's turn is %g long", q);
                CHECK(o->count < 8, "events are lost");
                if (p.in.mode != D1C_PLAY) CHECK(!o->press && !o->ask && !o->hold_reload, "acts outside play");
                if (o->two) CHECK(p.s->hand[1 - o->gun].owner == FORE || p.s->hand[1 - o->gun].owner == PASS, "two hands without a second one");
            }
        }
        for (int s = 0; s < 3; s++) CHECK(p.g.gun[s].mag >= 0 && p.g.gun[s].mag <= p.g.gun[s].size, "%d rounds", p.g.gun[s].mag);
        drawn += p.ev[D1C_EV_DRAWN], loaded += p.ev[D1C_EV_LOADED], two += p.ev[D1C_EV_TWO], handed += p.ev[D1C_EV_HANDED];
        play_end(&p);
    }
    CHECK(drawn > 50 && loaded > 20 && two > 50 && handed > 0, "too little happened to mean anything: %d drawn, %d loaded, %d two hands, %d handed over", drawn, loaded, two, handed);
}

int main(void) {
    static const How how[] = {{0, 1, 1, 90, 60}, {1, 1, 1, 90, 60}, {0, 0, 1, 90, 60}, {0, 0, 0, 90, 60}, {0, 1, 1, 72, 30}, {1, 0, 1, 120, 30}, {0, 0, 0, 120, 60}};
    words();
    for (int i = 0; i < N(how); i++) {
        g_how = how[i];
        holsters();
        two_hands();
        at_the_eye();
        reloads();
        lost_hands();
        one_place();
        turning();
        sitting();
        menus();
        haste();
        steady();
    }
    g_how = how[0];
    relaxed_arms();
    g_how = how[1];
    relaxed_arms();
    anything();
    printf("carry_test: %d checks pass\n", g_checks);
    return 0;
}

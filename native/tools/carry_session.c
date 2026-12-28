// SPDX-License-Identifier: GPL-2.0-or-later
// Hands played through src/d1carry.c against a stand-in for the game, printed as a readable log. No headset, no game.
//   build/carry_session                     a made-up player: draws, holds, aims, fires empty, reloads three ways, swaps, hands over
//   build/carry_session --left              the same, left-handed
//   build/carry_session hands.csv [words] [slot] [empty]
//                                           recorded hands instead (a recording is somebody's own movements: keep it out of the
//                                           repository); words: "slam 100; reach 20", as d1_carry_words reads them; the weapon in the hands
//                                           at the start, 0 to 2, and whether it is empty
//   build/carry_session --words             every word with its range and default
// A recording: a line a headset frame, numbers with commas between them, a line that begins with a letter or # is skipped:
//   seconds, the head x y z qx qy qz qw, then the left and the right hand: placed, seen, on, squeeze, trigger, grip x y z qx qy qz qw,
//   aim x y z qx qy qz qw                    (metres, OpenXR's axes; 46 numbers)
#include "carry_play.h"

static void part_is(Play* p, const char* what) {
    printf("\n--- %s\n", what);
    p->why = NULL;
}
static void made_up(int left) {
    Play p;
    play_new(&p, left);
    p.loud = 1;
    printf("A %s player, 1.75 m, standing. The weapons: a scout rifle, a shotgun, a rocket launcher.\n", left ? "left-handed" : "right-handed");
    play_wait(&p, 0.5f);

    part_is(&p, "the other hand to the fore-end, the gun up to the eye, five shots");
    play_to(&p, OTHER, 6, -25, 62, 0, 0);
    play_go(&p, 0.4f);
    play_squeeze(&p, OTHER, 1);
    play_to(&p, GUN, 3, 2, 32, 0, 0);
    play_to(&p, OTHER, 3, 4, 62, 0, 0);
    play_go(&p, 0.5f);
    play_wait(&p, 0.3f);
    p.trigger[0] = 1, play_wait(&p, 0.7f), p.trigger[0] = 0;
    play_to(&p, GUN, AIMING);
    play_to(&p, OTHER, 6, -25, 62, 0, 0);
    play_go(&p, 0.4f);
    play_squeeze(&p, OTHER, 0);

    part_is(&p, "over the gun hand's shoulder for the special");
    play_to(&p, GUN, OVER_SHOULDER(1));
    play_to(&p, OTHER, OTHER_READY);
    play_go(&p, 0.45f);
    play_click(&p, GUN, 0.2f);
    play_to(&p, GUN, AIMING);
    play_go(&p, 0.4f);
    play_wait(&p, 0.5f);

    part_is(&p, "the shotgun until it is empty, and the trigger again");
    play_empty(&p);
    play_wait(&p, 0.6f);
    p.trigger[0] = 1, play_wait(&p, 0.1f), p.trigger[0] = 0;
    play_wait(&p, 0.3f);

    part_is(&p, "the other hand to its hip, looking down, and to the gun");
    play_look(&p, -15, -45, 0.25f);
    play_to(&p, OTHER, MAG_AT_HIP);
    play_go(&p, 0.45f);
    play_squeeze(&p, OTHER, 1);
    play_look(&p, 0, 0, 0.2f);
    play_to(&p, OTHER, AT_WELL);
    play_go(&p, 0.7f);
    play_squeeze(&p, OTHER, 0);
    play_to(&p, OTHER, OTHER_READY);
    play_go(&p, 0.4f);
    play_wait(&p, 3.6f);

    part_is(&p, "to the gun hand's hip for the primary");
    play_to(&p, GUN, 24, -36, 3, 0, -50);
    play_go(&p, 0.45f);
    play_click(&p, GUN, 0.2f);
    play_to(&p, GUN, AIMING);
    play_go(&p, 0.4f);
    play_wait(&p, 0.5f);

    part_is(&p, "some rounds are gone: a new magazine, slammed in");
    p.trigger[0] = 1, play_wait(&p, 0.5f), p.trigger[0] = 0;
    play_wait(&p, 0.4f);
    play_look(&p, -15, -45, 0.25f);
    play_to(&p, OTHER, MAG_AT_HIP);
    play_go(&p, 0.4f);
    play_squeeze(&p, OTHER, 1);
    play_look(&p, 0, 0, 0.2f);
    play_to(&p, OTHER, 14, -62, 22, 0, 0);
    play_go(&p, 0.35f);
    play_to(&p, OTHER, 14, -36, 27, 0, 0);
    play_go_as(&p, 0.13f, 0);
    play_squeeze(&p, OTHER, 0);
    play_to(&p, OTHER, OTHER_READY);
    play_go(&p, 0.4f);
    play_wait(&p, 2.0f);

    part_is(&p, "empty, and the gun itself down onto the magazine at the other hip");
    play_empty(&p);
    play_wait(&p, 0.4f);
    play_to(&p, GUN, -16, -38, 14, -10, -25);
    play_to(&p, OTHER, HANGING(-1));
    play_go(&p, 0.45f);
    play_wait(&p, 0.35f);
    play_to(&p, GUN, AIMING);
    play_to(&p, OTHER, OTHER_READY);
    play_go(&p, 0.4f);
    play_wait(&p, 2.5f);

    part_is(&p, "the other hand over its own shoulder for the heavy weapon; it has the gun then");
    play_to(&p, OTHER, OVER_SHOULDER(-1));
    play_go(&p, 0.45f);
    play_click(&p, OTHER, 0.2f);
    play_to(&p, OTHER, -12, -20, 34, 0, 0);
    play_go(&p, 0.4f);
    play_wait(&p, 0.4f);
    p.trigger[1] = 1, play_wait(&p, 0.1f), p.trigger[1] = 0;
    play_wait(&p, 0.2f);

    part_is(&p, "... and hands it over: the first hand takes it by its grip, the one that has it squeezes and lets go");
    play_to(&p, GUN, -8, -22, 34, 0, 0);
    play_go(&p, 0.4f);
    play_squeeze(&p, GUN, 1);
    play_wait(&p, 0.2f);
    play_click(&p, OTHER, 0.15f);
    play_squeeze(&p, GUN, 0);
    play_to(&p, GUN, AIMING);
    play_to(&p, OTHER, OTHER_READY);
    play_go(&p, 0.4f);
    play_wait(&p, 0.3f);

    part_is(&p, "arms hanging, and both grips: that is the game's");
    play_to(&p, GUN, HANGING(1));
    play_to(&p, OTHER, HANGING(-1));
    play_go(&p, 0.6f);
    play_wait(&p, 1.5f);
    play_click(&p, OTHER, 0.12f);
    play_click(&p, GUN, 0.12f);
    printf("\n%d shots, %d reloads asked for by the hands, %d the game made by itself, %d weapons picked, %d grenades, %d melees\n", p.g.shots, p.g.reloads,
           p.g.own_reloads, p.g.picks, p.g.grenades, p.g.melees);
    play_end(&p);
}

static int numbers(char* line, float* v, int most) {
    int n = 0;
    for (char* t = strtok(line, ",; \t\r\n"); t && n < most; t = strtok(NULL, ",; \t\r\n")) v[n++] = strtof(t, NULL);
    return n;
}
static int recorded(const char* path, const char* words, int slot, int empty) {
    FILE* f = fopen(path, "r");
    if (!f) { fprintf(stderr, "%s cannot be read\n", path); return 1; }
    Play p;
    play_new(&p, 0);
    p.loud = 1;
    char line[2048], said[96];
    if (words && d1_carry_words(&p.c, words, said, sizeof said)) { fprintf(stderr, "not understood: %s\n", said); return 1; }
    long rows = 0;
    double armed[2] = {0, 0}, all = 0, before = -1;
    p.g.slot = slot;
    if (empty) p.g.gun[slot].mag = 0;
    while (fgets(line, sizeof line, f)) {
        float v[46];
        if (line[0] == '#' || (line[0] >= 'A' && line[0] <= 'z')) continue;
        double t = strtod(line, NULL);
        if (numbers(line, v, 46) != 46) continue;
        rows++;
        p.in.time = t;
        for (int e = 0; e < 2; e++) {
            memcpy(p.in.eye[e].pos, v + 1, 12);
            memcpy(p.in.eye[e].q, v + 4, 16);
        }
        for (int h = 0; h < 2; h++) {
            const float* k = v + 8 + 19 * h;
            D1CarryHand* o = &p.in.hand[h];
            o->placed = k[0] > 0, o->seen = k[1] > 0, o->on = k[2] > 0, o->squeeze = k[3], o->trigger = k[4];
            memcpy(o->grip.pos, k + 5, 12), memcpy(o->grip.q, k + 8, 16), memcpy(o->aim.pos, k + 12, 12), memcpy(o->aim.q, k + 15, 16);
        }
        float dt = before < 0 ? 0 : (float)(t - before), l1, r1, l2, r2;
        before = t;
        play_tell(&p, &p.in.game);
        d1_carry_step(p.s, &p.c, &p.in, &p.out);
        play_events(&p);
        d1_carry_pad(&p.in, &p.out, &l1, &r1, &l2, &r2);
        if (dt > 0 && dt < 0.1f) play_game(&p, dt, l1, r1, l2, r2), all += dt;
        for (int h = 0; h < 2 && dt < 0.1f; h++)
            if (p.out.take_grip[h]) armed[h] += dt;
    }
    fclose(f);
    printf("\n%ld frames, %.1f s: a squeeze would have been ours for %.2f s of the left hand and %.2f s of the right; %d grenades, %d melees, %d weapons picked, %d reloads\n",
           rows, all, armed[0], armed[1], p.g.grenades, p.g.melees, p.g.picks, p.g.reloads);
    play_end(&p);
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "--words")) {
#define X(name, def, lo, hi, what) printf("%-15s %7g  %6g to %-6g %s\n", #name, (double)(def), (double)(lo), (double)(hi), what);
        D1_CARRY_WORDS(X)
#undef X
        printf("\nof each kind of weapon, as in rocket.kick_one:\n");
#define X(name, lo, hi, what) printf("%-15s          %6g to %-6g %s\n", #name, (double)(lo), (double)(hi), what);
        D1_CARRY_KIND_WORDS(X)
#undef X
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "--left"))
        return recorded(argv[1], argc > 2 ? argv[2] : NULL, argc > 3 ? atoi(argv[3]) % 3 : 0, argc > 4 && !strcmp(argv[4], "empty"));
    made_up(argc > 1);
    return 0;
}

// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: what the hands do with the weapons in a headset: one hand or two, the holsters, the sights at the eye, the first stage of
// reloading by hand. d1carry.c is the logic alone: no OpenXR, no Vulkan, nothing of the game. d1carry_game.c reads the game's weapons
// and passes on what is asked of it. tools/carry_test.c and tools/carry_session.c play both without a headset or the game.
//
// Once a headset frame, by whoever reads the controllers, between reading them and making the game's pad of them:
//     d1_carry_game(&in.game);                              // the weapon in the hands, as the game has it
//     d1_carry_step(carry, &config, &in, &out);
//     d1_carry_game_ask(&out);                              // what the game is asked for, and what it is not to do by itself
//     d1_carry_pad(&in, &out, &l1, &r1, &l2, &r2);          // squeezes and triggers for the game's pad, in place of the controllers' own
//     ... and the pad's buttons |= out.press
//
// The game decides which weapon is in the hands; nothing here remembers it. A holster only asks for a swap, and the weapon is in the
// hand when the game says so. Whoever swaps or reloads with a button is right, too.
//
// Places are OpenXR's: x right, y up, -z ahead, metres. Zones and distances in the words are the player's own centimetres.
#pragma once
#include "d1vr.h"

enum { D1C_LEFT, D1C_RIGHT };
enum { D1C_PRIMARY, D1C_SPECIAL, D1C_HEAVY, D1C_SUPER };  // the game's own numbers; a super's weapon (Golden Gun) has a place of its own
enum D1CarryMode {
    D1C_AWAY,    // no Guardian with a gun: a cutscene, a loading, the character screen, a vehicle, death. Everything is forgotten after a while
    D1C_PAUSED,  // a menu or the panel has the controls: nothing moves, nothing is lost
    D1C_PLAY
};

// How a weapon is fed. The first stage does the same for all of them: something from the hip to the gun.
enum D1CarryFeed { D1C_FEED_NONE, D1C_FEED_MAGAZINE, D1C_FEED_CYLINDER, D1C_FEED_SHELLS, D1C_FEED_BELT, D1C_FEED_LAUNCHER, D1C_FEED_CELL };
enum D1CarryKind {
    D1C_UNKNOWN, D1C_AUTO, D1C_SCOUT, D1C_PULSE, D1C_HAND_CANNON, D1C_SIDEARM, D1C_SHOTGUN, D1C_SNIPER, D1C_FUSION, D1C_MACHINE_GUN,
    D1C_ROCKET, D1C_SWORD, D1C_SUPER_GUN, D1C_KINDS
};

// ---- What goes in ----

typedef struct {
    D1VrPose grip, aim;      // the palm (-z out of the fist, on the thumb's side); where it points (-z along the ray, y up)
    int placed;              // both poses are good
    int seen;                // a camera of the headset sees the controller; 0: the place is a guess
    int on;                  // the controller answers; 0: its squeeze and trigger say nothing
    float squeeze, trigger;  // 0 to 1, as they are
    int thumb;               // on its rest. Not used yet: a thumb rests there most of the time (Coral Eyes, run 65)
    u32 buttons;             // kept with a recording; not used yet
} D1CarryHand;

typedef struct {
    int known;               // read this time. 0: no holsters and no reloads, or the hands could say something the game does not
    int slot, next;          // in the hands; asked for and on its way (or the same). -1: none
    u8 has[4];               // there is a weapon in that slot
    u32 weapon;              // the gun's own handle: another one is another gun
    int kind;                // D1CarryKind; D1C_UNKNOWN: d1_carry_guess
    int mag, size, reserve;  // rounds; size 0: it takes none
    float per_load;          // rounds one load brings: size or more: all at once; 1: shell by shell
    int phase;               // the game's reload: 0 none, 1 begins, 2 loads (again for every shell), 3 ends
    float phase_s, load_s;   // s the running phase takes; s a load of this gun takes, with rounds in it or without as it is now. 0: not known
    int holds;               // the game's own reload of an empty gun can be held back
    int direct;              // asks reach the game (D1C_ASK_*); 0: with the pad's buttons
} D1CarryGame;

typedef struct {
    double time;             // s, of these poses
    int mode;                // D1CarryMode
    D1VrPose eye[2];         // left, right (D1VrHead)
    D1CarryHand hand[2];     // left, right
    int gun;                 // the player's gun hand: D1C_RIGHT, or D1C_LEFT for a left-handed one: everything is mirrored
    D1CarryGame game;
} D1CarryIn;

// ---- What comes out ----

enum {  // for d1_carry_game_ask
    D1C_ASK_RELOAD = 1,      // as long as it is set
    D1C_ASK_SWAP = 2,        // once: triangle's tap: primary to special, anything else to primary
    D1C_ASK_HEAVY = 4        // once: triangle held: to heavy, and from it to primary
};
enum { D1C_PAD_L2 = 0x100, D1C_PAD_TRIANGLE = 0x1000, D1C_PAD_SQUARE = 0x8000 };  // out.press, as scePadRead has them

// Things that happen, for sounds and the picture. `hand` is where it is heard and felt.
enum D1CarryEvent {
    D1C_EV_NONE,
    D1C_EV_REACH,       // a hand came to a holster with something for it: the grip is the holster's now
    D1C_EV_ASKED,       // squeezed there: the swap is asked for
    D1C_EV_DRAWN,       // the weapon is in the hand: the game says so
    D1C_EV_REFUSED,     // the game did not swap
    D1C_EV_TWO, D1C_EV_ONE,          // the other hand holds the gun; has let go
    D1C_EV_HANDED,      // the gun is in the other hand
    D1C_EV_SIGHTS_UP, D1C_EV_SIGHTS_DOWN,
    D1C_EV_EMPTY,       // the last round is gone: the magazine drops
    D1C_EV_OUT,         // a part-used one drops for the new one
    D1C_EV_DRY,         // the trigger on an empty gun
    D1C_EV_HIP,         // a hand came to the magazine at the hip, and one is wanted
    D1C_EV_TAKEN,       // a magazine is in the hand, or on its way from the hip to the gun held there
    D1C_EV_NOTHING_LEFT,
    D1C_EV_MAGNET_ON, D1C_EV_MAGNET_OFF,
    D1C_EV_SEATED, D1C_EV_SLAMMED,   // in; slammed in: a perfect reload
    D1C_EV_DROPPED,     // let go away from the gun; nothing is lost
    D1C_EV_LOADING,     // the game's own reload has begun
    D1C_EV_LOADED,      // it brought the rounds
    D1C_EV_NOT_LOADED,  // the game did not reload though it was asked: it may again do so by itself
    D1C_EVENTS
};
typedef struct {
    int event, hand;
    int slot;                // the weapon it is about; -1: none
    float strength;          // 0 to 1: how fast a magazine went in
} D1CarrySaid;

enum { D1C_MAG_NONE, D1C_MAG_HAND, D1C_MAG_MAGNET, D1C_MAG_SEATING };

typedef struct {
    // For the game's pad (d1_carry_pad does it)
    u8 take_grip[2];         // this hand's squeeze is ours: not grenade or melee
    u8 take_trigger[2];      // this hand's trigger does nothing: the gun is empty
    u8 give_grip[2];         // a squeeze that turned out not to be ours: the game gets it now
    u32 press;               // buttons to add: D1C_PAD_*
    u32 ask;                 // D1C_ASK_*
    int hold_reload;         // the game is not to reload the empty gun by itself
    u32 weapon;              // ... this one (D1CarryGame.weapon)

    // The gun
    int gun;                 // the hand that has it: its trigger fires
    int two;                 // the other hand holds it, too
    D1VrPose at;             // the gun: its grip, -z along the barrel, y its upper side. For the picture and for the aim
    float hold;              // 0 one hand, 1 two: eased
    float kick;              // how much of the weapon's kick to show, 1: the game's
    int kind;                // D1CarryKind, guessed if the game's is not known
    int sights, eye;         // aiming down the sights, with this eye
    float sight;             // 0 to 1: eased
    // The hands, where they are to be drawn: at the fore-end, along with a magazine the magnet has, or as they are
    D1VrPose hand[2];

    // The magazine on its way
    struct { int stage, hand, own; D1VrPose at; } mag;  // at: its mouth, -z the way it goes in; own: brought to the hip with the gun itself
    // Hints
    struct { D1VrPose at; float show, glow; } rack;               // the magazine at the hip, `at` as above
    struct { D1VrPose at; int has; float glow; } holster[3];      // by slot: what hangs there, and how near a hand that may take it is
    float well;                                                   // 0 to 1: how near the magazine in the hand is to the gun

    struct { float strength, seconds, hz; } buzz[2];              // begins now; strength 0: nothing new
    D1CarrySaid said[8];
    int count;
    // For the log
    const char* why;         // why a squeeze near one of our places was left to the game this time, or NULL
    int why_hand;
    float body[2][3];        // each hand from the neck: to the gun hand's side, up, ahead, cm
    float eyes_down;         // 0 ahead, 1 on the hips
} D1CarryOut;

// ---- The words ----
// Every number that can be changed, with its range. The first column is the word: "grab 14" (d1_carry_words).
// [CE]: measured in a headset for the user's own mod, RubiconVR (docs/HOLSTERS.md and RELOAD.md there say in which run).
// [CE*]: from there, too, but a guess. [ours]: a guess of ours, to be tuned.
#define D1_CARRY_WORDS(X)                                                                                                          \
    X(on, 1, 0, 1, "the hands take, hold and load the weapons")                                                                    \
    X(holsters, 1, 0, 1, "weapons at the hip and behind the shoulders")                                                            \
    X(two, 1, 0, 1, "the other hand at the fore-end holds the gun")                                                                \
    X(handover, 1, 0, 1, "... at its grip takes it over")                                                                          \
    X(draw_other, 1, 0, 1, "the other hand takes the weapon behind its own shoulder, and then has the gun")                       \
    X(sights, 1, 0, 1, "the sights at an eye press L2")                                                                            \
    X(reload, 1, 0, 1, "magazines from the hip")                                                                                   \
    X(hold_auto, 1, 0, 1, "the game does not reload an empty gun by itself")                                                       \
    X(top_up, 1, 0, 2, "a gun with rounds left takes a new magazine: 1: with the eyes on the hip; 2: as an empty one; 0: no")       \
    X(quick, 1, 0, 1, "the empty gun down onto the hip's magazine loads it, too")                                                  \
    X(quick_grip, 0, 0, 1, "... only with its hand's grip squeezed [CE]")                                                          \
    X(height, 175, 100, 230, "cm, the player's: how far the hips are under the eyes")                                              \
    X(shoulder_out, 17, 0, 60, "the holsters behind the shoulders, cm from the neck: sideways [CE]")                               \
    X(shoulder_up, 14, -60, 60, "... above it [CE]")                                                                               \
    X(shoulder_back, 4, -20, 60, "... behind it [CE]")                                                                             \
    X(shoulder_size, 24, 5, 60, "a hand this near is there [CE]")                                                                  \
    X(shoulder_front, 10, -50, 50, "... and no further ahead of the neck than this [CE]")                                          \
    X(shoulder_keep, 4, 0, 50, "past both by this it has left [CE]")                                                               \
    X(across, 10, 0, 50, "this far past the body's middle a hand is behind the other shoulder [CE*]")                              \
    X(lost, 3, 0, 60, "s a hand the headset lost behind a shoulder still counts as there [CE*]")                                   \
    X(hip_out, 24, 0, 60, "the primary at the gun hand's hip, cm: sideways from the neck [CE]: a magazine's there")                \
    X(hip_lift, 15, -20, 60, "... above the hip joint [ours]: higher than an arm that hangs, 6 to -11 there")                      \
    X(hip_ahead, 2, -40, 60, "... ahead of the neck [ours]")                                                                       \
    X(hip_size, 12, 4, 60, "a hand that came there and is this near takes it [CE]: the magazines' size")                           \
    X(hip_floor, 7, -40, 60, "lower than this above the joint the eyes have to be on it [ours]: arms hang there")                  \
    X(mag_out, 22, 0, 60, "the magazine at the other hip, its mouth, cm: sideways [CE]")                                           \
    X(mag_lift, 18, -20, 60, "... above the joint [CE]")                                                                           \
    X(mag_ahead, 30, -40, 80, "... ahead of it [CE]")                                                                              \
    X(mag_size, 12, 4, 60, "a hand this near takes it; the eyes down and the hand moving, 9 more [CE]")                            \
    X(early, 0.35, 0, 1, "s a grip may have closed before it got there, the eyes on the magazine [CE*]")                           \
    X(tap, 0.3, 0, 1, "s: a squeeze at the magazine shorter than this, the hand still and the eyes ahead, was not for it [CE]")    \
    X(guard, 0.3, 0, 3, "s after a shot in which no weapon is taken [CE]")                                                         \
    X(slow, 450, 20, 2000, "cm/s: a faster hand swings past [CE]")                                                                 \
    X(grip_on, 0.6, 0.05, 1, "a squeeze from here on (as d1vrpad.h's)")                                                            \
    X(grip_off, 0.4, 0, 1, "... until under this")                                                                                 \
    X(fore_size, 12, 2, 40, "cm around the fore-end where a squeeze holds it [ours]")                                              \
    X(fore_lose, 30, 5, 100, "cm the hand may be off the gun before it has lost it [ours]")                                        \
    X(settle, 0.16, 0, 2, "s for the gun to come into both hands, or a magazine onto the well's line [CE]")                        \
    X(pass_size, 9, 2, 30, "cm around the gun's grip where the other hand takes it over [ours]")                                   \
    X(pass_time, 0.15, 0, 2, "s it has to hold it first [ours]")                                                                   \
    X(one_rest, 10, 0.1, 100, "Hz: how steady a gun in one hand is while still (One-Euro filter) [CE]")                            \
    X(one_rate, 2, 0, 100, "... Hz more for each degree a second [CE]")                                                            \
    X(one_leash, 2, 0.02, 20, "... and never further behind the hand than this, degrees [ours]")                                   \
    X(two_rest, 1, 0.1, 100, "the same in both hands [CE*]")                                                                       \
    X(two_rate, 1.5, 0, 100, "[CE*]")                                                                                              \
    X(two_leash, 0.4, 0.02, 20, "[CE*]")                                                                                           \
    X(sway, 1, 0, 5, "times each kind's own, for a gun in one hand [ours]")                                                        \
    X(kick, 1, 0, 5, "times each kind's own [ours]")                                                                               \
    X(sight_in, 4.5, 0.5, 30, "cm between an eye and the line over the sights: up [ours]")                                         \
    X(sight_out, 8, 0.5, 40, "... down again [ours]")                                                                              \
    X(sight_turn_in, 20, 1, 90, "degrees between the barrel and the way the head faces: up [ours]")                                \
    X(sight_turn_out, 35, 1, 120, "... down again [ours]")                                                                         \
    X(sight_far, 55, 10, 120, "cm the sights may be ahead of the eye [ours]")                                                      \
    X(sight_time_in, 0.08, 0, 2, "s before it counts [ours]")                                                                      \
    X(sight_time_out, 0.15, 0, 2, "... and before it is over [ours]")                                                              \
    X(reach, 35, 2, 100, "cm from the well's line: the magnet has the magazine [CE]")                                              \
    X(span, 15, 0, 100, "cm: how long that line is [CE*]")                                                                         \
    X(leave, 8, 0, 100, "cm past the reach it lets go [CE]")                                                                       \
    X(pull_in, 30, 0, 500, "cm/s the magnet draws, four times that at the well [CE]")                                              \
    X(back, 0.2, 0, 3, "s until the hand is the player's again [CE]")                                                              \
    X(mag_hold, 10, -20, 40, "cm of the magazine out of the fist [CE*]")                                                           \
    X(slam, 120, 0, 1000, "cm/s toward the well: slammed in; 0: never [CE]")                                                       \
    X(slam_wait, 0.25, 0, 2, "s the magnet waits for a hand still on its way [CE*]")                                               \
    X(quick_reach, 25, 5, 80, "cm from the gun's well to the hip's magazine [CE]")                                                 \
    X(quick_push, 5, 1, 30, "cm further down send it in [CE*]")                                                                    \
    X(quick_bare, 10, 1, 60, "cm the gun came down, without the grip [CE]")                                                        \
    X(quick_wait, 0.3, 0, 3, "s until it goes in without a push [CE*]")                                                            \
    X(patience, 0, 0, 60, "s an empty gun waits for its magazine before the game may load it by itself; 0: for ever")              \
    X(swap_wait, 2, 0.2, 10, "s until a swap the game did not make is given up [ours]")                                            \
    X(ask_again, 0.25, 0.05, 2, "s before the next ask [ours]")                                                                    \
    X(tap_press, 0.1, 0.02, 1, "s a button is pressed (d1vrpad.h's D1VP_PULSE_MS)")                                                \
    X(heavy_press, 1.2, 0.1, 5, "s triangle is held at most: until the game has the heavy weapon [ours]")                          \
    X(reload_press, 0.5, 0.02, 2, "s a reload is asked for at a time: what the lab's bots found it takes")                         \
    X(reload_tries, 3, 1, 20, "")                                                                                                  \
    X(haptics, 1, 0, 2, "how strong what the hands feel is")

// What each kind of weapon is like in the hands. Words with the kind's name: "rocket.kick_one 2". All of them [ours].
#define D1_CARRY_KIND_WORDS(X)                                                                                                     \
    X(fore0, 0, 80, "cm ahead of its grip where the fore-end begins")                                                              \
    X(fore1, 0, 120, "... and ends")                                                                                               \
    X(fore_up, -30, 30, "cm it is above the grip")                                                                                 \
    X(well_ahead, -40, 80, "cm ahead of the grip where a magazine goes in")                                                        \
    X(well_up, -30, 30, "... above it")                                                                                            \
    X(sight_up, -10, 40, "cm the sights are above the grip")                                                                       \
    X(sight_ahead, -40, 60, "... ahead of it")                                                                                     \
    X(sway_one, 0, 10, "degrees it wanders in one hand")                                                                           \
    X(kick_one, 0, 5, "how much of the game's kick, in one hand")                                                                  \
    X(kick_two, 0, 5, "... in both")                                                                                               \
    X(heft, 0, 1, "how slowly it follows one hand")
typedef struct {
#define X(name, lo, hi, what) float name;
    D1_CARRY_KIND_WORDS(X)
#undef X
    int feed;  // D1CarryFeed
} D1CarryFeel;

typedef struct {
#define X(name, def, lo, hi, what) float name;
    D1_CARRY_WORDS(X)
#undef X
    D1CarryFeel kind[D1C_KINDS];
} D1CarryConfig;

void d1_carry_defaults(D1CarryConfig* c);
// Lines (or parts between ;) of a word and a number, # begins a remark. Returns how many were not understood; said: the first of them.
int d1_carry_words(D1CarryConfig* c, const char* text, char* said, size_t n);

// ---- The logic ----
typedef struct D1Carry D1Carry;
D1Carry* d1_carry_new(void);      // NULL: no memory
void d1_carry_free(D1Carry* s);
void d1_carry_step(D1Carry* s, const D1CarryConfig* c, const D1CarryIn* in, D1CarryOut* out);
// The squeezes and triggers for the game's pad: l1 and l2 of the hand beside the gun, r1 and r2 of the gun's. With the sights up l2 is 1.
void d1_carry_pad(const D1CarryIn* in, const D1CarryOut* out, float* l1, float* r1, float* l2, float* r2);
int d1_carry_guess(const D1CarryGame* g);  // the kind from slot, magazine and how it loads: right often enough for how it feels, no more
const char* d1_carry_event_name(int event);
const char* d1_carry_kind_name(int kind);
const char* d1_carry_later(int feed);      // the motion this way of loading is to get in the second stage

// ---- The game (d1carry_game.c), build 56578 ----
void d1_carry_game_install(void);              // before the game's code is sealed: beside d1_ammo_install (loader.c)
int d1_carry_game(D1CarryGame* out);           // any thread. 0: no gun to be read, and out->known is 0
void d1_carry_game_ask(const D1CarryOut* out); // any thread, each time; what is older than 400 ms counts as nothing. NULL: nothing is asked

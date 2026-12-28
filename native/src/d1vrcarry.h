// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the weapon logic (d1carry.c) between the headset's controllers (d1xrinput.c), the game (d1carry_game.c) and the headset's
// picture (d1xr.c), for D1_VR=2 and 3. Everything here is the headset's thread's.
#pragma once
#include "d1vr.h"

void d1_vr_carry_start(int left);  // once, before the first frame: reads the settings. left: the gun is in the left hand

// One headset frame, between reading the controllers and making the game's pad of them.
//   head   the eyes at the moment of hands[0]; NULL: not known now
//   hands  as the runtime has them, for now and for a headset frame later. Back come the hand that has the gun, where the gun
//          points (steadied, through both hands) and how much of a kick is to be seen
//   on     that hand's controller answers
//   l1..   squeezes and triggers for the pad, in place of the controllers' own: l1 and l2 of the hand beside the gun, r1 and r2 of the gun's
typedef struct {
    u32 press;                                          // buttons to add to the pad: D1VP_*
    struct { float strength, seconds, hz; } buzz[2];    // left, right: a short one begins now; strength 0: nothing new
} D1VrCarried;
void d1_vr_carry_frame(const D1VrHead* head, D1VrHands hands[2], const u8 on[2], float* l1, float* r1, float* l2, float* r2, D1VrCarried* out);
void d1_vr_carry_rest(void);       // the controllers are off, or the headset's own menu has them: nothing is asked of the game
void d1_vr_carry_recentred(void);  // the room was moved: the player's body is found anew
// Any thread's: the grips are the weapon's alone now, and the pad has its second layout (d1vrpad.h): D1_VR_LAYOUT=hands, the default, while a
// Guardian with a gun is seen from their own eyes and that gun can be read from the game. on_foot: as it was there last, also in a menu.
int d1_vr_carry_layout(int on_foot);
int d1_vr_carry_aim(s64 time, D1VrPose* aim);  // where the gun points at that moment (hands[0].time's clock). 0: not known here

// What the hands have to do with, as plain marks: no picture of the game's is used.
enum { D1VC_MAGAZINE, D1VC_MAGAZINE_NEAR, D1VC_PLACE, D1VC_PLACE_NEAR, D1VC_LOOKS };  // near: the magazine is at the gun, a hand at the place
enum { D1VC_MARKS = 5 };           // at most: the magazine, or its place at the hip, and three holsters
typedef struct { D1VrPose at; float w, h; int look; } D1VrCarryMark;  // a flat piece, seen from its +z side; metres
int d1_vr_carry_marks(const D1VrHead* head, D1VrCarryMark out[D1VC_MARKS]);

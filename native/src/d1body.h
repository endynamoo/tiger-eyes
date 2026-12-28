// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the player's own Guardian under the headset (D1_VR_BODY, d1body.c). The pose itself is in d1bodyik.c.
#pragma once
#include "d1.h"
#include "d1bodyik.h"

void d1_body_install(void);  // before the game runs, once stereo is hooked in
int d1_body_on(void);        // wanted, and hooked in

// d1interp.c, on the game's threads. cam: where the packet's view is drawn from, in the world.
void d1_body_view(u64 packet, u32 tag, const float cam[3]);  // a view was built. tag 0: no stereo frame
// A model's bones are about to be made into what the graphics card gets: acc, its record there (rdi at 0x897FD9 and 0x898016), rec, the
// pose's (rdx). Is it the player's own body, in a stereo frame?
int d1_body_mine(u64 packet, u64 acc, u64 rec);
// Its pose in the world, which the legs in the player's view, the shadow and everybody else see. first: the root of the pose the first-person
// model has, from the camera, world axes, as it will be drawn, and first_nodes its bones. NULL: it has none.
void d1_body_third(u64 packet, u64 acc, u64 rec, const BodyXf* first, const BodyXf* first_nodes);
// And that other one, its root as it will be drawn: what the player sees of chest and arms.
void d1_body_first(u64 packet, u64 rec);
// The same for whatever else the first-person model has, the gun above all: its place in the world, which is what throws the shadow, becomes
// the one it has before the player's eyes; and there it gives way when it would pass right before them.
void d1_body_gun_third(u64 packet, u64 acc, u64 rec, const BodyXf* first, const BodyXf* first_nodes);
void d1_body_gun_first(u64 packet, u64 rec);

// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: aiming with the gun in the hand, for D1_VR=2 (d1vrgun.c). The maths of head and hand is in d1vr.c.
#pragma once
#include "d1.h"
void d1_vr_gun_install(void);  // before the game runs, once stereo is hooked in
int d1_vr_kick_keep(u64 look);  // d1mouse.c's, at the end of the look update, with player 0's look record. 1: kicks are the gun's now, not the look's

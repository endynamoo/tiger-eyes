// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the player's Sparrow at once, for the mods (d1sparrow.c).
#pragma once
#include "d1.h"

// Any thread
int d1_sparrow_call(void);         // 1: asked for; d1_sparrow_answer says what came of it
int d1_sparrow_answer(void);
// The Guardian's own tick (d1ammo.c)
int d1_sparrow_wanted(void);
void d1_sparrow_tick(u32 entity);

// What came of the last call
enum {
    D1_SPARROW_NOTHING, D1_SPARROW_COMING, D1_SPARROW_HERE,
    D1_SPARROW_NONE,     // none is equipped
    D1_SPARROW_WAIT,     // the game's own wait since the last one isn't over
    D1_SPARROW_RIDING,   // the Guardian sits in something already
    D1_SPARROW_PLACE,    // none may be called here
    D1_SPARROW_ROOM,     // it doesn't fit in here
    D1_SPARROW_NOT_NOW,  // anything else: loading, dead, in the middle of something
};

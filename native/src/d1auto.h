// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: a run that plays itself from a script (D1_AUTO=<file>), or takes its steps while it runs (D1_AUTO_LIVE=<folder>), for tests
// nobody has to sit through. See d1auto.c.
#pragma once
#include <stddef.h>

#include "d1.h"

void d1_auto_start(void);                              // before the game runs; ends the program if the script can't be read
int d1_auto_on(void);
void d1_auto_log(int source, const char* text, size_t n);  // what is logged, in any pieces: 0 our own lines, 1 the game's
void d1_auto_pad(PadState* p);                         // adds the script's buttons and sticks

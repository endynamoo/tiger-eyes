// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: which parts of the game's interface hang before the player in stereo, and which stay in the eyes' pictures.
//
// The interface is a tree of widgets, drawn into a list of commands that is a tree as well. Many widgets have a piece of that list to
// themselves, and the list keeps an index of them, so each command's widget is known. Build 56578:
//   widget    +0x00 its class's table, +0x1E flags (1: visible, 0x10: may have a piece of its own), +0x48 the ring of its children,
//             which are linked at their +0x38
//   screen    a widget linked at its +0x510, +0xA8 flags (4: takes input); the interface (0x2757090) has two rings of them,
//             at +0xD0 and +0x108 (0x980F30 draws them)
//   list      [0] where its commands are, [3] the index, [5] its length: a widget and how far into the commands its piece is (0x98EAC0)
//   command   its first word: the kind, and above that its size with everything inside it
//
// What goes where, by the kind of widget and not by its place, so that a part nobody has seen yet stays where it was before:
//   the screen with the way points (c_cui_thud_indicator_panel) is what is seen in play. In it the outermost
//   arrangement containers are the instruments and the messages, laid out in the screen's safe area: those hang before the player.
//   One as large as the screen isn't that: it is there to cover the picture.
//   Way points, names and the direction of damage belong to the world: they stay.
//   What stands at a point, a container of 2 by 2: the crosshair, known by its line art, and the notes around it (hits, reload).
//   Any other screen that takes input is a window that waits for a button: it hangs before the player as a whole.
#pragma once
#include <math.h>
#include <string.h>
#include "d1.h"

enum { HUD_PANEL = 1, HUD_CROSS = 2, HUD_NOTES = 4 };
enum { HUD_PARTS = 24, HUD_NOTHING = 0xA };  // HUD_NOTHING: the kind of command that does nothing (0x1076887)
typedef struct { u32 from, to; u8 what; } HudPart;  // bytes into the commands
typedef struct {
    u64 list, base, sum;  // sum: of the widgets in the list's index
    u32 n;
    HudPart p[HUD_PARTS];
    u64 widget[HUD_PARTS];
} HudParts;

enum {  // the classes' tables, from the start of the executable
    HV_CONTAINER = 0x1951770, HV_ARRANGEMENT = 0x1952200, HV_LINE_ART = 0x1968430, HV_WAY_POINTS = 0x1965C20,
};

static inline u64 hud_u64(u64 at) { u64 v; memcpy(&v, (const void*)at, 8); return v; }
static inline u32 hud_u32(u64 at) { u32 v; memcpy(&v, (const void*)at, 4); return v; }

typedef struct {
    HudParts* out;
    u64 eb;                              // where the executable is
    const u64* index;
    u32 count, seen;
    float w, h;                          // the interface's screen
    float (*number)(u64 widget, int i);  // 1 x, 2 y, 3 width, 4 height
    int (*valid)(u64 at, u64 n);         // can be read
    int bad;                             // something there wasn't what it is taken for
    float cross_y;                       // the crosshair's, once found
    int play;                            // the way points are in this screen
} HudWalk;

static inline int hud_piece(const HudWalk* k, u64 widget, u32* from, u32* to) {
    for (u32 i = 0; i < k->count; i++)
        if (k->index[2 * i] == widget) {
            *from = (u32)k->index[2 * i + 1];
            *to = *from + (hud_u32(k->out->base + *from) >> 8);
            return *to > *from;
        }
    return 0;
}
static inline void hud_take(HudWalk* k, u64 widget, u8 what) {
    HudParts* o = k->out;
    u32 from, to;
    if (o->n < HUD_PARTS && hud_piece(k, widget, &from, &to)) {
        o->widget[o->n] = widget;
        o->p[o->n++] = (HudPart){from, to, what};
    }
}
// Before anything is read of a widget: is it one? (Its class's table is in the executable.)
static inline int hud_is(HudWalk* k, u64 widget, int depth) {
    if (!k->bad && (depth > 60 || ++k->seen > 20000 || widget & 7 || !k->valid(widget, 0xC0) || hud_u64(widget) - k->eb >= 0x4000000)) k->bad = 1;
    return !k->bad;
}
// Is a widget of this class in there, seen or not?
static inline int hud_has(HudWalk* k, u64 widget, u32 table, int depth) {
    if (!hud_is(k, widget, depth)) return 0;
    if (hud_u64(widget) == k->eb + table) return 1;
    u64 head = widget + 0x48;
    for (u64 at = hud_u64(head); at != head; at = hud_u64(at)) {
        if (hud_has(k, at - 0x38, table, depth + 1)) return 1;
        if (k->bad) return 0;  // before going on from there
    }
    return 0;
}
static inline void hud_walk(HudWalk* k, u64 widget, int depth) {
    if (!hud_is(k, widget, depth)) return;
    int flags = (int)(hud_u32(widget + 0x1C) >> 16), seen = flags & 1;
    u64 table = hud_u64(widget) - k->eb;
    if (table == HV_CONTAINER && k->number(widget, 3) == 2 && k->number(widget, 4) == 2 && fabsf(k->number(widget, 1) - k->w / 2) < 2) {
        float y = k->number(widget, 2);
        if (hud_has(k, widget, HV_LINE_ART, 0)) {
            k->cross_y = y;  // (also while there is no crosshair, as in a sprint)
            if (seen) hud_take(k, widget, HUD_CROSS);
        } else if (seen && k->cross_y > 0 && fabsf(y - k->cross_y) < 2) hud_take(k, widget, HUD_NOTES);
        return;
    }
    if (!seen) return;
    if (table == HV_ARRANGEMENT && flags & 0x10) {
        int all = fabsf(k->number(widget, 1)) < 1 && fabsf(k->number(widget, 2)) < 1 && k->number(widget, 3) > k->w - 2 && k->number(widget, 4) > k->h - 2;
        if (!all) hud_take(k, widget, HUD_PANEL);
        return;
    }
    u64 head = widget + 0x48;
    for (u64 at = hud_u64(head); at != head; at = hud_u64(at)) {
        hud_walk(k, at - 0x38, depth + 1);
        if (k->bad) return;
    }
}

// 0: this is no list, or nothing is in it
static inline u64 hud_sum(u64 list, int (*valid)(u64, u64)) {
    if (list & 7 || !valid(list, 0x30)) return 0;
    const u64* index = (const u64*)hud_u64(list + 0x18);
    u64 n = hud_u64(list + 0x28), sum = n;
    if (!n || n > 20000 || !valid((u64)index, n * 16) || !valid(hud_u64(list), 0x20)) return 0;
    for (u64 i = 0; i < n; i++) sum = (sum ^ index[2 * i]) * 0x9E3779B97F4A7C15ull;
    return sum;
}
// The parts of the list that was just made. manager: the interface; w, h: its screen; eb: where the executable is.
// 0: something in there isn't what it is taken for. Then there are no parts.
static inline int hud_sort(HudParts* out, u64 list, u64 manager, u64 eb, float w, float h, float (*number)(u64, int), int (*valid)(u64, u64)) {
    *out = (HudParts){.list = list, .sum = hud_sum(list, valid)};
    if (!out->sum) return 1;  // (nothing on the screen)
    out->base = hud_u64(list);
    HudWalk k = {.out = out, .eb = eb, .index = (const u64*)hud_u64(list + 0x18), .count = (u32)hud_u64(list + 0x28), .w = w, .h = h, .number = number, .valid = valid};
    for (int window = 0; window < 2; window++) {
        u64 head = manager + (window ? 0x108 : 0xD0);
        for (u64 at = hud_u64(head); at != head; at = hud_u64(at)) {
            u64 screen = at - 0x510;
            if (!hud_is(&k, screen, 0) || !valid(at, 16)) { out->n = 0; return 0; }
            if (!(hud_u32(screen + 0x1C) >> 16 & 1)) continue;
            k.cross_y = 0;
            if (hud_has(&k, screen, HV_WAY_POINTS, 0)) hud_walk(&k, screen, 0);
            else if (hud_u32(screen + 0xA8) & 4) hud_take(&k, screen, HUD_PANEL);
            if (k.bad) { out->n = 0; return 0; }
        }
    }
    return 1;
}
// The next list, of the same widgets: only their pieces may have moved. 0: other widgets are in it, so sort anew
static inline int hud_again(HudParts* out, u64 list, const HudParts* last, int (*valid)(u64, u64)) {
    if (!last->sum || hud_sum(list, valid) != last->sum) return 0;
    HudParts n = *last;
    HudWalk k = {.out = &n, .index = (const u64*)hud_u64(list + 0x18), .count = (u32)hud_u64(list + 0x28)};
    n.list = list;
    n.base = hud_u64(list);
    for (u32 i = 0; i < n.n; i++)
        if (!hud_piece(&k, n.widget[i], &n.p[i].from, &n.p[i].to)) return 0;
    *out = n;
    return 1;
}

// Leave this command out, with all that is in it? A drawing either has only the parts in `what` (and the way to them: what
// is around a part places it), or all but those.
static inline int hud_skips(const HudParts* h, u8 what, int only, u32 at, u32 size) {
    for (u32 i = 0; i < h->n; i++) {
        const HudPart* p = &h->p[i];
        if (!(p->what & what)) continue;
        if (at >= p->from && at < p->to) return !only;
        if (only && at < p->from && at + size > p->from) return 0;
    }
    return only;
}

// The layer's picture lies on nothing, so it has to know how much of what is behind it still shows: 1 - alpha. The game mostly
// draws the interface over a picture that nobody sees through, and doesn't care what becomes of its alpha. b: CB_BLEND0_CONTROL
static inline u32 hud_blend(u32 b) {
    if (!(b >> 30 & 1)) return b;  // it replaces what was there, alpha included
    u32 keeps = b >> 8 & 31, src, dst;  // (0: zero, 1: one, 5: one minus the source's alpha)
    if (keeps == 5 || keeps == 3) src = 1, dst = 5;  // over it
    else if (keeps == 0) src = 1, dst = 0;           // instead of it
    else src = 0, dst = 1;                           // light added to it
    return (b & 0xC000FFFFu) | 1u << 29 | src << 16 | dst << 24;
}

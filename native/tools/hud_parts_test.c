// SPDX-License-Identifier: GPL-2.0-or-later
// Which parts of the interface hang before the player in stereo, and which stay in the eyes' pictures (src/d1hudparts.h): on a made-up
// interface with the widgets the game's has in play, and a list of commands made from it as the game makes one.
#include "../src/d1hudparts.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static u8 g_mem[1 << 20];
static u32 g_top;
static u64 g_eb;  // the executable: only the classes' tables count, and those only by their address
static u8* take(u32 n) { g_top = (g_top + 15) & ~15u; u8* p = g_mem + g_top; g_top += n; assert(g_top < sizeof g_mem); return p; }

typedef struct W { u64 at; struct W *kid[12]; int kids, piece; float n[5]; u32 from, to; const char* name; } W;
static W g_w[128];
static int g_nw;
static void ring(u64 head) { memcpy((void*)head, (u64[2]){head, head}, 16); }
static void link_to(u64 head, u64 node) {  // at its end
    u64 last = hud_u64(head + 8);
    memcpy((void*)node, (u64[2]){head, last}, 16);
    memcpy((void*)last, &node, 8);
    memcpy((void*)(head + 8), &node, 8);
}
static W* widget(W* in, u32 table, int flags, float x, float y, float w, float h, const char* name) {
    W* k = &g_w[g_nw++];
    *k = (W){.at = (u64)take(0x600), .piece = flags >> 4 & 1, .n = {0, x, y, w, h}, .name = name};
    u64 t = g_eb + table;
    memcpy((void*)k->at, &t, 8);
    u16 f = (u16)flags;
    memcpy((void*)(k->at + 0x1E), &f, 2);
    ring(k->at + 0x48);
    if (in) { link_to(in->at + 0x48, k->at + 0x38); in->kid[in->kids++] = k; }
    return k;
}
static float number(u64 at, int i) {
    for (int k = 0; k < g_nw; k++) if (g_w[k].at == at) return g_w[k].n[i];
    assert(!"a widget");
    return 0;
}
static u64 g_from, g_to, g_no;  // what can be read: all of the test's memory, but for one place
static int valid(u64 at, u64 n) { return at >= g_from && at + n <= g_to && !(g_no >= at && g_no < at + n); }
enum { SEEN = 1, OWN = 0x10, SCREEN = 0x1951B30, PLAIN = HV_CONTAINER, TEXT = 0x1950BE0 };
static struct { W *play, *hud, *prompt, *cover, *points, *cross, *art, *notes, *hurt, *middle, *line, *window; } S;
static u64 g_manager;
static void screen_in(W* s, int window, u32 flags) {
    memcpy((void*)(s->at + 0xA8), &flags, 4);
    link_to(g_manager + (window ? 0x108 : 0xD0), s->at + 0x510);
}
static void interface(void) {
    g_top = 0; g_nw = 0;
    g_manager = (u64)take(0x200);
    ring(g_manager + 0xD0);
    ring(g_manager + 0x108);
    W* s = S.play = widget(NULL, SCREEN, SEEN | OWN, 0, 0, 0, 0, "play");
    screen_in(s, 0, 0x406);
    W* all = widget(s, PLAIN, SEEN | OWN, 0, 0, 2688, 1512, "all");
    W* hurt = widget(all, PLAIN, SEEN | OWN, 0, 0, 2688, 1512, "hurt's");
    S.hurt = widget(hurt, 0x19651D0, SEEN | OWN, 0, 0, 176, 176, "hurt");
    W* marks = widget(all, PLAIN, SEEN | OWN, 0, 0, 2688, 1512, "points'");
    S.points = widget(marks, HV_WAY_POINTS, SEEN, 0, 0, 2688, 1512, "points");
    widget(S.points, HV_ARRANGEMENT, SEEN, 5, 5, 100, 20, "a name");  // no piece of its own: nothing to tell apart
    S.hud = widget(all, HV_ARRANGEMENT, SEEN | OWN, 68, 38, 2552, 1436, "hud");
    W* radar = widget(S.hud, HV_ARRANGEMENT, SEEN | OWN, 63, 42, 235, 235, "radar");  // inside the first one: goes with it
    widget(radar, TEXT, SEEN, 0, 0, 10, 10, "text");
    S.prompt = widget(all, HV_ARRANGEMENT, SEEN | OWN, 1344, 869.4f, 0, 210, "prompt");
    widget(all, HV_ARRANGEMENT, OWN, 0, 0, 20, 20, "hidden");
    W* aim = widget(s, PLAIN, SEEN | OWN, 0, 0, 240, 160, "aim");
    S.cross = widget(aim, PLAIN, SEEN | OWN, 1344, 869.4f, 2, 2, "cross");
    S.art = widget(widget(S.cross, 0x19696D0, SEEN | OWN, 0, 0, 21, 21, "view"), HV_LINE_ART, SEEN | OWN, 0, 0, 134, 134, "art");
    S.notes = widget(aim, PLAIN, SEEN | OWN, 1344, 869.4f, 2, 2, "notes");
    widget(S.notes, HV_ARRANGEMENT, SEEN | OWN, -210, 0, 210, 210, "note");
    S.cover = widget(s, HV_ARRANGEMENT, SEEN | OWN, 0, 0, 2688, 1512, "cover");
    S.middle = widget(s, PLAIN, SEEN | OWN, 1344, 756, 2, 2, "middle");
    widget(S.middle, HV_ARRANGEMENT, SEEN | OWN, 0, 0, 160, 160, "in it");
    S.line = widget(s, HV_ARRANGEMENT, SEEN | OWN, 68, 38, 2552, 1436, "line");
}
// Commands as the game writes them: a word with the kind and the size of all of it, the way to the next beside it at +8 and to
// the first inside at +0x10 (1: none), each counted from where it is written
static u32 g_words;
static u8* g_cmd;
static u32 command(int kind) {
    u32 at = g_words;
    memcpy(g_cmd + at, (u32[2]){(u32)kind, 0}, 8);
    memcpy(g_cmd + at + 8, (u64[2]){1, 1}, 16);
    g_words += 0x20;
    return at;
}
static void point(u32 from, u32 to) { s64 by = (s64)to - (s64)from; memcpy(g_cmd + from, &by, 8); }
static u64 g_index[256];
static int g_nindex;
static u32 write_widget(W* w, u32 in, u32 last) {
    u32 at = in, prev = last;
    if (w->piece) {
        at = command(0xC);
        point(last ? last + 8 : in + 0x10, at);
        w->from = at;
        g_index[2 * g_nindex] = w->at;
        g_index[2 * g_nindex++ + 1] = at;
        prev = 0;
        last = at;
    }
    if (!w->kids) {  // something to see
        u32 leaf = command(0x11);
        point(prev ? prev + 8 : at + 0x10, leaf);
        prev = leaf;
    }
    for (int i = 0; i < w->kids; i++)
        if (hud_u32(w->kid[i]->at + 0x1C) >> 16 & 1) prev = write_widget(w->kid[i], at, prev);
    if (!w->piece) return prev;
    u32 size = (g_words - at) << 8 | 0xC;
    memcpy(g_cmd + at, &size, 4);
    w->to = g_words;
    return last;
}
static u64 g_list[2][8];
static u64 list_of(int k, W** screens, int n) {
    static _Alignas(16) u8 room[2][0x4000];
    static u64 index[2][256];
    g_cmd = room[k];
    g_words = 0;
    g_nindex = 0;
    u32 root = command(0), last = 0;
    for (int i = 0; i < n; i++) last = write_widget(screens[i], root, last);
    u32 size = g_words << 8;
    memcpy(g_cmd + root, &size, 4);
    memcpy(index[k], g_index, sizeof g_index);
    u64 l[8] = {(u64)g_cmd, 0, 0, (u64)index[k], 256, (u64)g_nindex};
    memcpy(g_list[k], l, sizeof l);
    return (u64)g_list[k];
}
static int what_of(const HudParts* h, const W* w) {
    for (u32 i = 0; i < h->n; i++) if (h->widget[i] == w->at) { assert(h->p[i].from == w->from && h->p[i].to == w->to); return h->p[i].what; }
    return 0;
}

static void test_sort(void) {
    interface();
    u64 l = list_of(0, &S.play, 1);
    HudParts h;
    hud_sort(&h, l, g_manager, g_eb, 2688, 1512, number, valid);
    assert(h.n == 5 && h.list == l && h.base == (u64)g_cmd);
    assert(what_of(&h, S.hud) == HUD_PANEL && what_of(&h, S.prompt) == HUD_PANEL && what_of(&h, S.line) == HUD_PANEL);
    assert(what_of(&h, S.cross) == HUD_CROSS && what_of(&h, S.notes) == HUD_NOTES);
    assert(!what_of(&h, S.cover) && !what_of(&h, S.hurt) && !what_of(&h, S.middle) && !what_of(&h, S.play));
    // the next list has the same widgets elsewhere: found again without sorting. With one more: sorted anew
    HudParts next;
    W* other = widget(NULL, SCREEN, SEEN | OWN, 0, 0, 0, 0, "window");
    widget(other, TEXT, SEEN, 0, 0, 10, 10, "dismiss");
    W* both[2] = {S.play, other};
    u32 was = S.hud->from;
    S.hurt->piece = 1;
    widget(S.hurt, TEXT, SEEN, 0, 0, 5, 5, "an arrow");
    widget(S.hurt, TEXT, SEEN, 0, 0, 5, 5, "another");
    u64 m = list_of(1, &S.play, 1);
    assert(S.hud->from != was && hud_again(&next, m, &h, valid) && next.list == m && what_of(&next, S.hud) == HUD_PANEL && next.n == 5);
    assert(!hud_again(&next, list_of(0, both, 2), &h, valid));
    // a window that waits for a button is all of it before the player; one that only shows something stays
    for (int input = 0; input < 2; input++) {
        interface();
        other = widget(NULL, SCREEN, SEEN | OWN, 0, 0, 0, 0, "window");
        widget(other, HV_ARRANGEMENT, SEEN | OWN, 10, 10, 10, 10, "dismiss");
        screen_in(other, 1, input ? 4 : 0);
        both[0] = S.play; both[1] = other;
        l = list_of(0, both, 2);
        hud_sort(&h, l, g_manager, g_eb, 2688, 1512, number, valid);
        assert(h.n == 5u + (u32)input && what_of(&h, other) == (input ? HUD_PANEL : 0) && what_of(&h, S.hud) == HUD_PANEL);
    }
    // sprinting there is no crosshair, and the notes stay notes
    interface();
    u16 hidden = OWN;
    memcpy((void*)(S.cross->at + 0x1E), &hidden, 2);
    l = list_of(0, &S.play, 1);
    hud_sort(&h, l, g_manager, g_eb, 2688, 1512, number, valid);
    assert(h.n == 4 && what_of(&h, S.notes) == HUD_NOTES);
    // nothing on the screen, and lists that make no sense
    u16 gone = 0;
    memcpy((void*)(S.play->at + 0x1E), &gone, 2);
    hud_sort(&h, l, g_manager, g_eb, 2688, 1512, number, valid);
    assert(!h.n);
    u64 empty[8] = {0};
    hud_sort(&h, (u64)empty, g_manager, g_eb, 2688, 1512, number, valid);
    assert(!h.n && !hud_again(&next, (u64)empty, &h, valid));
}

// Anything that isn't what it is taken for: no parts at all, and nothing is read beyond it
static void test_odd(void) {
    HudParts h;
    for (int k = 0; k < 7; k++) {
        interface();
        u64 l = list_of(0, &S.play, 1), junk = 0x4170D6014170D601ull, two[2] = {junk, junk}, sound = g_eb + PLAIN;
        g_no = 0;
        if (k == 1) memcpy((void*)S.notes->at, &junk, 8);                          // a widget of no class
        if (k == 2) g_no = S.hud->at + 0x50;                                       // one that isn't there any more
        if (k == 3) memcpy((void*)(S.hurt->at + 0x48), two, 16);                   // children that lead nowhere
        if (k == 4) { u64 self = S.cross->at + 0x38; memcpy((void*)self, &self, 8); }  // a ring that never closes
        if (k == 5) { u64 n = 1ull << 40; memcpy((void*)(l + 0x28), &n, 8); }      // an index longer than there is memory
        if (k == 6) memcpy((void*)(l + 0x18), &junk, 8);                           // or somewhere else
        int ok = hud_sort(&h, l, g_manager, g_eb, 2688, 1512, number, valid);
        assert(k ? !h.n && ok == (k > 4) : ok && h.n == 5);  // (without an index there is nothing to sort)
        memcpy((void*)S.hud->at, &sound, 8);
    }
    g_no = 0;
    // deep as it may be, it is gone through
    interface();
    W* w = S.hud;
    for (int i = 0; i < 40; i++) w = widget(w, PLAIN, SEEN, 0, 0, 5, 5, "deeper");
    assert(hud_sort(&h, list_of(0, &S.play, 1), g_manager, g_eb, 2688, 1512, number, valid) && h.n == 5);
}

// What each of the two drawings shows, going from command to command as the game does (0x8B7DB0)
static int g_shown[0x4000 / 0x20];
static void go(const HudParts* h, u32 at, u8 what, int only) {
    for (;;) {
        u32 word = hud_u32(h->base + at);
        if (!hud_skips(h, what, only, at, word >> 8)) {
            if ((word & 0xFF) > 0xD) g_shown[at / 0x20]++;
            else if (hud_u64(h->base + at + 0x10) != 1) go(h, at + 0x10 + (u32)hud_u64(h->base + at + 0x10), what, only);
        }
        u64 next = hud_u64(h->base + at + 8);
        if (next == 1) return;
        at += 8 + (u32)next;
    }
}
static int shows(const W* w) { int n = 0; for (u32 a = w->from; a < w->to; a += 0x20) n += g_shown[a / 0x20]; return n; }
static void test_passes(void) {
    interface();
    u64 l = list_of(0, &S.play, 1);
    HudParts h;
    hud_sort(&h, l, g_manager, g_eb, 2688, 1512, number, valid);
    static const struct { u8 up, out; } way[] = {{HUD_PANEL, 0}, {HUD_PANEL | HUD_NOTES, HUD_CROSS}, {0, 0}, {0, HUD_CROSS}};
    for (int k = 0; k < 4; k++) {
        memset(g_shown, 0, sizeof g_shown);
        if (way[k].up) go(&h, 0, way[k].up, 1);
        int panel = shows(S.hud) && shows(S.prompt) && shows(S.line);
        assert(panel == (way[k].up != 0) && !shows(S.cross) && !shows(S.hurt) && !shows(S.cover) && !shows(S.middle));
        assert(!shows(S.notes) == !(way[k].up & HUD_NOTES));
        go(&h, 0, (u8)(way[k].up | way[k].out), 0);
        // everything there is, once: in one of them. But for the crosshair with the gun in the hand
        for (u32 a = 0; a < g_words; a += 0x20) {
            int leaf = (hud_u32(h.base + a) & 0xFF) > 0xD, cross = a >= S.cross->from && a < S.cross->to;
            assert(g_shown[a / 0x20] == (leaf && !(cross && way[k].out)));
        }
    }
}

// Drawn on nothing and laid over a picture, it is what it would be drawn on that picture
static float factor(u32 f, float c, float a, float dc, float da) {
    switch (f) { case 0: return 0; case 1: return 1; case 2: return c; case 3: return 1 - c; case 4: return a; case 5: return 1 - a; case 8: return dc; case 7: return 1 - da; }
    assert(!"a factor");
    return 0;
}
static void blend(u32 b, float c, float a, float* dc, float* da) {
    float oc = *dc, oa = *da;
    if (!(b >> 30 & 1)) { *dc = c; *da = a; return; }
    u32 as = b >> 29 & 1 ? b >> 16 & 31 : b & 31, ad = b >> 29 & 1 ? b >> 24 & 31 : b >> 8 & 31;
    *dc = fminf(1, c * factor(b & 31, c, a, oc, oa) + oc * factor(b >> 8 & 31, c, a, oc, oa));
    *da = fminf(1, a * factor(as, a, a, oa, oa) + oa * factor(ad, a, a, oa, oa));
}
static float rnd(void) { return (float)rand() / (float)RAND_MAX; }
static void test_see_through(void) {
    static const u32 kinds[] = {1u << 30 | 5 << 8 | 4, 1u << 30 | 5 << 8 | 1, 1u << 30 | 1 << 8 | 4, 1u << 30 | 1 << 8 | 1, 1u << 30 | 0 << 8 | 1,
                                1u << 30 | 1u << 29 | 5 << 8 | 4 | 0u << 16 | 1u << 24};  // over, over (its colours carry it already), light, light, instead, and with an alpha of its own that is no use
    int checked = 0;
    for (int n = 0; n < 20000; n++) {
        float behind = rnd(), on = behind, alpha_on = 1, c = 0, a = 0, most = 0;
        for (int i = rand() % 6; i >= 0; i--) {
            u32 b = kinds[rand() % 6];
            float sa = rand() % 4 ? rnd() : 1, sc = rnd() * 0.3f;
            if ((b & 31) == 1 && (b >> 8 & 31) == 5) sc *= sa;
            if ((b >> 8 & 31) == 0) sa = 1;
            blend(b, sc, sa, &on, &alpha_on);
            most = fmaxf(most, on);
            u32 fixed = hud_blend(b);
            assert((fixed & 0xFFFF) == (b & 0xFFFF) && fixed >> 30 == b >> 30);  // the colours are blended as the game says
            blend(fixed, sc, sa, &c, &a);
        }
        if (most > 0.999f) continue;  // (as bright as it goes at some point: that is lost either way)
        assert(fabsf(c + (1 - a) * behind - on) < 1e-5f);
        checked++;
    }
    assert(checked > 5000);
    assert(hud_blend(0x01010101) == 0x01010101);
}

int main(void) {
    g_eb = 0x400000;
    g_from = 0x10000; g_to = 1ull << 47;
    test_sort();
    test_odd();
    test_passes();
    test_see_through();
    puts("hud_parts_test: ok");
    return 0;
}

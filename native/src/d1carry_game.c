// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the weapon in the hands as the game has it, for d1carry.c, and what the hands ask of the game. Build 56578.
//
// Read in the executable ("static"), and where the project's bots had already found it in a running game (lab/crucible-bots: firetest.py,
// actions.py, brain.py) that is said. All of the readings below were then seen to hold in a running game (27 Dec 2026: a hand cannon, a
// sniper rifle and a rocket launcher, none of them reloading). Each is still checked against another way to the same thing, and where they
// disagree nothing is reported at all (`known` 0), which turns holsters and reloads off.
//
//   the player here  [0x273EB80] + 4 * controller + 8: the body's handle                                   static: 0x923110
//                    not by the player rows ([0x273EA80] + 8): their controller word was -1 for the player at the screen, too
//   body             object table 0x26897F0; +0x83C the handle of the gun in the hands                      lab: held_weapon
//                    +0x68 the body's record; there +0xBC0, +0xBC8: its weapon holder                       static: 0xBD51E0
//   holder           +0x1E4 the slot in the hands (0 primary, 1 special, 2 heavy, 3 a super's, -1 none)     static: 0x663940
//                    +0x1F4 + 12 * slot: that weapon's entity, or -1                                        static: 0x6638C0
//   slot asked for   [0x26C6EE0] + 0x80 * controller + 0x88                                                 static: 0x7440C0 and 0x7440E0
//   gun              its entity's row (table 0x2692220) +0xA8: a small object that only holds it            static: 0x6ED9F0
//                    there +0x60: the gun's own handle and nothing else, no offset; the body's +0x83C       static: 0xBCF4A0, 0x6FC7B8
//                    +0x2C: its entity                                                                     lab: held_entity
//                    +0x778, +0x780: its rounds; +0x9D8, +0x9E0: its barrel                                 static: 0x6FC780, 0x6F9000
//   rounds           +0x240 reserve, +0x244 in the magazine, +0x11C its size, +0x1AC brought by one load    static: 0x7082F0, 0x708430, 0x707AB0
//                    the lab's +0x2490 and +0x2494 of the object are the same two words, seen counting       lab: RESERVE, MAGAZINE
//   barrel           +0xD08, +0xD10: its reload                                                             static: 0x6FE4E5
//   reload           +0x1A8 what runs: 0 nothing, 1 begins, 2 loads, 3 ends; +0x1AC s it takes              static: 0x708EF0
//                    +0x14C s a load takes with rounds left, +0x17C without                                 static: 0x7090E3
//                    +0x1D0, +0x1D8: its rounds                                                             static: 0x709A60
//
// THE GAME RELOADS AN EMPTY GUN BY ITSELF in 0x709450, which every barrel asks once a tick: too few rounds for a shot, some in reserve, and
// the gun in the hands: it tells the body to reload, at once with the trigger up, after a time of the gun's own with it held. It does not
// when its fourth argument says "not now" and the trigger is held; the hook below puts it on that way. The button's reload is another
// road and stays open: bit 16 of the control's bits (0x748E70), +0x78 of the action.
//
// TRIANGLE ends in 0x743DF0(control, how): 0 the next weapon there is, 1 primary to special and anything else to primary, 2 heavy, or
// from it to primary; from the slot asked for last if there is one. The same bits word asks for it: 18, 19, 20. Which of the first two a
// tap is stands in the game's content, not in the executable. Asked for here: 1 and 2.
#include "d1carry.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef CARRY_EB
#define CARRY_EB 0x400000ull
#endif
#define EB CARRY_EB
#ifndef TELL_MS
#define TELL_MS 3000   // unreadable this long: the log says why
#endif
#define TELL_LINES 40  // ... and no more of these lines than that in one run
#define ASK_MS 400  // what the hands said counts for this long: if their thread stops, the game is as it was (RubiconVR's kMaxAgeMs)

static int g_hold_in, g_ask_in;            // the hooks are in
static atomic_uint g_gun, g_swap, g_heavy;
static atomic_ullong g_hold_until, g_reload_until, g_pick_until;
static atomic_int g_reload_new;

static u64 carry_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64)ts.tv_sec * 1000 + (u64)ts.tv_nsec / 1000000 + 1;
}
static int rd(u64 a, void* out, u32 n) {
    if (!d1_mem_valid(a, n)) return 0;
    memcpy(out, (const void*)a, n);
    return 1;
}
#define RD(a, v) rd((a), &(v), sizeof(v))

// An entry of the object table; check: the handle has to be its own.
static int object(u32 handle, int check, u64* out) {
    u64 entries, link;
    u32 stride, own;
    s32 mask;
    if (handle == 0xFFFFFFFF || !RD(EB + 0x26897F0 + 8, entries) || !RD(EB + 0x26897F0 + 0x10, stride) || stride != 32 || !RD(EB + 0x26897F0 + 0x28, mask)) return 0;
    u64 e = entries + (u64)(handle & 0x1FFF) * stride;
    if (!RD(e + 8, link)) return 0;
    *out = e - ((u64)(s64)mask & link);
    return *out && (!check || (RD(*out + 0x24, own) && own == handle));
}
// A part of something: {u32 handle, pad, u64 offset} at `ref`, through the table of tables (d1ammo.c's resolve).
static int part(u64 ref, u64* out) {
    u64 tables, base, data, link, offset;
    u32 handle, stride;
    s32 mask;
    if (!RD(ref, handle) || handle == 0xFFFFFFFF || !RD(ref + 8, offset) || !RD(EB + 0x1A238A0, tables) || !RD(tables, base)) return 0;
    s32 high = (s32)handle >> 13;
    u64 entry = base + ((u64)((((u32)high >> 18) | 0x3FF) & (u32)high) << 6);
    if (!RD(entry + 0x10, data) || !RD(entry + 0x30, stride) || !RD(entry + 0x34, mask)) return 0;
    u64 at = data + (u64)(handle & 0x1FFF) * stride;
    if (!RD(at + 8, link)) return 0;
    *out = at - ((u64)(s64)mask & link) + offset;
    return 1;
}
static int sane(float v, float lo, float hi) { return isfinite(v) && v >= lo && v <= hi; }

// NULL: read. Else why not; much of that is no mistake, only nothing to read now.
static const char* look(D1CarryGame* o) {
    u64 here, body, record, holder, box, gun, rounds, wanted, rows, barrel, reload, same;
    u32 unit, entity[4], stride, handle, in_hands, own;
    s32 slot, next = -1, count, mag2, reserve2;
    if (!RD(EB + 0x273EB80, here) || !here || !RD(here + 8, unit) || unit == 0xFFFFFFFF) return "no Guardian of ours in the world";
    if (!object(unit, 1, &body)) return "our Guardian's handle is stale";
    if (!RD(body + 0x68, handle) || !object(handle, 0, &record) || !part(record + 0xBC0, &holder) || !RD(holder + 0x1E4, slot)) return "our Guardian has nothing that holds weapons";
    if (slot < -1 || slot > 3) return "the slot in the hands is no slot";
    for (int i = 0; i < 4; i++) {
        if (!RD(holder + 0x1F4 + 12 * (u64)i, entity[i])) return "our Guardian's weapons are not there";
        o->has[i] = entity[i] != 0xFFFFFFFF;
    }
    if (RD(EB + 0x26C6EE0, wanted) && wanted) RD(wanted + 0x88, next);
    o->slot = slot;
    o->next = next >= 0 && next <= 3 ? next : slot;
    if (slot < 0 || !o->has[slot]) return "no weapon in the hands";
    o->weapon = entity[slot];
    if (!RD(EB + 0x2692220 + 8, rows) || !RD(EB + 0x2692220 + 0x10, stride) || !RD(rows + (u64)(entity[slot] & 0x1FFF) * stride + 0xA8, handle) || !object(handle, 1, &box)) return "the weapon in the hands has no object";
    if (!RD(box + 0x60, handle) || !object(handle, 1, &gun)) return "the gun is not in its box";
    if (!RD(gun + 0x2C, own) || own != entity[slot]) return "the gun's object is another entity's";
    if (!RD(body + 0x83C, in_hands) || in_hands != handle) return "the hands are between two weapons";
    if (!RD(gun + 0x778, handle)) return "the gun can't be read";
    if (handle == 0xFFFFFFFF) return NULL;  // it takes no rounds: size 0
    float size, load;
    if (!part(gun + 0x778, &rounds) || !RD(rounds + 0x240, o->reserve) || !RD(rounds + 0x244, o->mag) || !RD(rounds + 0x11C, size) || !RD(rounds + 0x1AC, load)) return "the gun's rounds are not there";
    if (!sane(size, 0, 10000) || o->mag < 0 || o->mag > 100000 || o->reserve < 0 || o->reserve > 1000000) return "the gun's rounds are no such numbers";
    if (!RD(gun + 0x2490, reserve2) || !RD(gun + 0x2494, mag2) || mag2 != o->mag || reserve2 != o->reserve) {
        // One of them may have changed between the two looks.
        s32 again;
        if (RD(gun + 0x2494, mag2) && RD(rounds + 0x244, again) && mag2 == again) return "the rounds change this very moment";
        return "the gun's rounds are not where the lab's bots saw them";
    }
    o->size = (int)size;
    o->per_load = sane(load, 0, 10000) ? load : 0;
    // How it reloads. Without this the hands still take magazines, but nothing says when the game is done.
    if (!RD(gun + 0x9B8, count) || count < 1 || !part(gun + 0x9D8, &barrel) || !part(barrel + 0xD08, &reload) || !part(reload + 0x1D0, &same) || same != rounds) return NULL;
    s32 phase;
    float takes, full, empty;
    if (!RD(reload + 0x1A8, phase) || phase < 0 || phase > 3 || !RD(reload + 0x1AC, takes) || !RD(reload + 0x14C, full) || !RD(reload + 0x17C, empty)) return NULL;
    o->phase = phase;
    o->phase_s = phase && sane(takes, 0, 60) ? takes : 0;
    float s = o->mag > 0 ? full : empty;
    o->load_s = sane(s, 0, 60) ? s : 0;
    o->holds = g_hold_in;
    return NULL;
}
// One line with the reason when nothing can be read for a while, and one when it can again. Not each time: the reasons that are none
// (no Guardian, no weapon in the hands) come and go all day.
static void say_reading(const char* wrong, const D1CarryGame* g) {
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    static u64 since;
    static const char* told = "";  // the reason said last; NULL: that it is read
    static int lines;
    u64 now = carry_ms();
    pthread_mutex_lock(&m);
    if (!wrong) {
        since = 0;
        if (told && lines < TELL_LINES) {
            d1_log("[carry] the weapon is read: slot %d, %d of %d rounds, %d in reserve, a load brings %g and takes %.2f s; an empty gun %s", g->slot, g->mag, g->size,
                   g->reserve, g->per_load, g->load_s, g->holds ? "can wait" : "reloads by itself");
            lines++;
        }
        told = NULL;
    } else if (!since) {
        since = now;
    } else if (now - since >= TELL_MS && (!told || strcmp(told, wrong)) && lines < TELL_LINES) {
        d1_log("[carry] the weapon has not been read for %d s: %s. No holsters and no reloads by hand", (int)((now - since) / 1000), wrong);
        told = wrong;
        lines++;
    }
    pthread_mutex_unlock(&m);
}
int d1_carry_game(D1CarryGame* out) {
    *out = (D1CarryGame){.slot = -1, .next = -1};
    const char* wrong = look(out);
    say_reading(wrong, out);
    if (wrong) {
        *out = (D1CarryGame){.slot = -1, .next = -1};
        return 0;
    }
    out->direct = g_ask_in;
    return out->known = 1;
}

void d1_carry_game_ask(const D1CarryOut* o) {
    u64 now = carry_ms();
    if (!o) {
        atomic_store(&g_hold_until, 0);
        atomic_store(&g_reload_until, 0);
        return;
    }
    atomic_store(&g_gun, o->weapon);
    atomic_store(&g_hold_until, o->hold_reload ? now + ASK_MS : 0);
    if (o->ask & D1C_ASK_RELOAD) {
        if (atomic_exchange(&g_reload_until, now + ASK_MS) < now) atomic_store(&g_reload_new, 1);
    } else {
        atomic_store(&g_reload_until, 0);
    }
    if (o->ask & (D1C_ASK_SWAP | D1C_ASK_HEAVY)) {
        atomic_store(&g_pick_until, now + ASK_MS);
        atomic_store(o->ask & D1C_ASK_HEAVY ? &g_heavy : &g_swap, 1);
    }
}

// The game's thread, at 0x709698: an empty gun (its reload: r13) is about to reload by itself. [rbp-0xB8]: "not now"; r14b: the trigger is
// up, or something else that doesn't wait. With 1 and 0 the game's own code goes the way on which it doesn't.
static void on_empty(u64* regs, float* xmm) {
    (void)xmm;
    if (atomic_load(&g_hold_until) < carry_ms()) return;
    u64 c = regs[3];
    s64 up;
    for (int i = 0; i < 8; i++) {  // to the whole of which it is a part, as 0x709AA6 does
        memcpy(&up, (void*)(c + 0x18), 8);
        if (!up) break;
        c += 0x18 + (u64)up;
    }
    u32 entity;
    memcpy(&entity, (void*)(c + 0x2C), 4);
    if (entity != atomic_load(&g_gun)) return;  // a bot's, or one of ours that is put away
    u8 not_now = 1;
    memcpy((void*)(regs[11] - 0xB8), &not_now, 1);
    regs[2] &= ~0xFFull;
}
// The game's thread, at 0x748E70, once a control update: (control (rdi), what the buttons did as bits (esi), the action).
static void on_buttons(u64* regs, float* xmm) {
    (void)xmm;
    s32 controller;
    memcpy(&controller, (void*)(regs[9] + 0x90), 4);
    if (controller != 1) return;  // counted from 1
    u64 now = carry_ms();
    u32 bits = 0;
    if (atomic_load(&g_reload_until) >= now) bits |= atomic_exchange(&g_reload_new, 0) ? 0x10000 : 0x20000;  // pressed, then held
    u32 swap = atomic_exchange(&g_swap, 0), heavy = atomic_exchange(&g_heavy, 0);
    if (atomic_load(&g_pick_until) >= now) bits |= (swap ? 0x80000 : 0) | (heavy ? 0x100000 : 0);
    regs[10] |= bits;
}

void d1_carry_game_install(void) {
    const char* off = getenv("D1_VR_CARRY");
    if (!d1_vr_wanted() || (off && !strcmp(off, "0"))) return;
    // An instruction only 56578 has there names the build first (d1ammo.c).
    static const u8 display[7] = {0x41, 0xC7, 0x85, 0xF8, 0x28, 0, 0};
    if (!d1_module_by_addr(EB + 0x7E40CF) || memcmp((void*)(EB + 0x7E40CF), display, 7)) {
        d1_log("[carry] not build 56578: no holsters and no reloads by hand");
        return;
    }
    // mov eax, [rbp-0xB8]; and behind it cmp al, 1; jne; test r14b, r14b; je, on which the callback counts
    static const u8 empty[14] = {0x8B, 0x85, 0x48, 0xFF, 0xFF, 0xFF, 0x3C, 0x01, 0x75, 0x09, 0x45, 0x84, 0xF6, 0x0F};
    g_hold_in = !memcmp((void*)(EB + 0x709698), empty, sizeof empty) && d1_detour(0x709698, empty, 6, on_empty);
    // push rbp; mov rbp, rsp; push r15; and behind it push r14; push rbx; push rax; mov r15, rdx; mov ebx, esi
    static const u8 buttons[15] = {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57, 0x41, 0x56, 0x53, 0x50, 0x49, 0x89, 0xD7, 0x89, 0xF3};
    g_ask_in = !memcmp((void*)(EB + 0x748E70), buttons, sizeof buttons) && d1_detour(0x748E70, buttons, 6, on_buttons);
    d1_log("[carry] weapons in the hands: %s, %s", g_hold_in ? "an empty gun waits for its magazine" : "the game reloads an empty gun by itself (unexpected code)",
           g_ask_in ? "swaps and reloads are asked for directly" : "swaps and reloads go through the pad's buttons (unexpected code)");
}

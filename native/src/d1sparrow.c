// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the player's Sparrow at once, without the Ghost, for the mods (d1mods.c, ../../mods/instant-sparrow). Build 56578.
//
// THE GAME'S WAY. The Sparrow is the sixth of the Guardian's abilities (content 0x80B1A01F and 0x80B1A08E). Its tick (0x617090) says in one
// byte (+0xC30) whether it can be called, and if not, why. It only looks further while Nav Mode is open (7) and the Ghost is out in the hand
// (6). Then the button starts it (0x5AD5C0), and once that has been held for a second, 0x617090 lets it go (0x5AA430): the ability's own
// 0x616BB0 makes the vehicle (0x7420F0), which asks its first seat to take the Guardian on (0x6C1C50).
//
// HERE. The same three steps in one tick, with the game's own functions. For the look the ability is told that Nav Mode is open and the
// Ghost is out; everything else it decides as always: the option suppress_vehicle_summoning, areas without vehicles, the places in a
// world that forbid them, moving ground, the room, and the wait since the last one. What the ability uses up, it uses up here too.
//
// Not the game's rule but ours: only where the interface is that of missions, patrols, strikes and raids. So never in the Crucible, whose
// modes don't set that option, and never in a social space or in orbit.
//
// Nothing of the game's code is changed, and nothing at all happens until a mod asks. It runs in the Guardian's own tick (0x6B3AA0, d1ammo.c):
// there the game itself puts a Guardian into a vehicle (0x6B5040), and in ticks of that kind it makes objects (0x3CE000, 0x469F00).
#include <stdatomic.h>
#include <string.h>
#include <time.h>

#include "d1content.h"
#include "d1sparrow.h"

enum {
    DECIDED_HERE = 0x267FE58,                                 // a bit for each entity: this PC decides what it does
    STAGE_PVE = 7,                                            // the interface's stage with ui_pve (0xAC4A9B); 8 is ui_pvp, 9 ui_social
    PLAYER_RECORD = 0x2708, PLAYER_ABILITIES = 0x2828,        // the Guardian's own record, and what holds its abilities
    HELD = 0x450, HELD_SIZE = 0x30, HELD_CONTENT = 0x18, HELD_AT = 0x20, SLOTS = 6, HELD_BACK = 0x590,
    ABILITY_ENTITY = 0x2C, ABILITY_CHARGE = 0x1FC, ABILITY_SLOT = 0x244, ABILITY_STEP = 0x5E1, ABILITY_RECORD = 0xBF8, ABILITY_CAN = 0xC30, ABILITY_SIZE = 0xC60,
    RECORD_ENTITY = 0x2C, RECORD_SPARROW = 0x1218, RECORD_FLAGS = 0x141B, GHOST_OUT = 4,
    CONTROLS = 0x100, NAV_MODE = 0x3A,                        // the player's controls for a tick (0xE0 bytes)
    LATE_MS = 1500, COMES_MS = 1000,
};

typedef struct {
    u32 (PS4_SYSV_ABI *stage)(void);
    void (PS4_SYSV_ABI *no_controls)(void* controls);
    void (PS4_SYSV_ABI *look)(void* ability, const void* controls, const void* before, u8* held);
    u8 (PS4_SYSV_ABI *start)(void* ability);
    u8 (PS4_SYSV_ABI *side)(const void* ability);
    u8 (PS4_SYSV_ABI *go)(void* ability, u32 side);
} Game;

// The functions in Game's order, then the places this relies on without calling them. sum: FNV-1a over the 48 bytes there
// (tools/sparrow_test.c holds them against the executable).
#define SUM_BYTES 48
static const struct { u32 va, sum; } k_code[] = {
    {0x788DD0, 0xDBFCF8A0}, {0x73D590, 0x3B512964}, {0x617090, 0xC2E55719}, {0x5AD5C0, 0xE90A420B}, {0x5AC7B0, 0x91E52731}, {0x5AA430, 0xD0E36DB0},
    {0x3F3271, 0x80B2506A},  // from the player to the ability in a slot
    {0x5A82E0, 0x307D74A5},
    {0x616AA0, 0x324E04C0},  // the ability takes the record
    {0x37BDB0, 0x9A4C1CDA},  // the Ghost comes out: the record's flag
    {0x5ABDF0, 0x2077BF78},  // whether an ability can start
    {0x5AA520, 0xC3D44FD1},
    {0x5AE210, 0xA3B669FA},
    {0x616BB0, 0x453EA7EE},  // the vehicle
    {0x7420F0, 0x01935653},
    {0x6C1C50, 0xEEF5C81F},
};
enum { RELIED_ON = 10 };
_Static_assert(sizeof(Game) / sizeof(void*) == sizeof k_code / sizeof *k_code - RELIED_ON, "one address for each function");

static u64 g_image = D1_EBOOT;  // the tests have their own
static Game g_game;
static int g_bound;             // 1: g_game can be used, -1: this isn't the code it is made for (the Guardian's tick)

enum { IDLE, CALLED, MADE };    // nothing asked; the tick has to call it; it has, and the Sparrow has to appear
static atomic_int g_step, g_answer;
static atomic_ullong g_asked_ms;
static u64 g_before;            // the Sparrow there was before (the Guardian's tick): its handle, below that how often the handle was given out

static u64 clock_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000 + (u64)t.tv_nsec / 1000000;
}

static int late(void) { return clock_ms() - atomic_load_explicit(&g_asked_ms, memory_order_relaxed) > LATE_MS; }

int d1_sparrow_wanted(void) { return atomic_load_explicit(&g_step, memory_order_acquire) != IDLE; }

int d1_sparrow_call(void) {
    if (d1_sparrow_wanted() && !late()) return 0;  // the last one is still being called
    atomic_store_explicit(&g_asked_ms, clock_ms(), memory_order_relaxed);
    atomic_store_explicit(&g_answer, D1_SPARROW_COMING, memory_order_relaxed);
    atomic_store_explicit(&g_step, CALLED, memory_order_release);
    return 1;
}

static void done(int answer) {
    atomic_store_explicit(&g_answer, answer, memory_order_relaxed);
    atomic_store_explicit(&g_step, IDLE, memory_order_release);
}

int d1_sparrow_answer(void) {
    if (d1_sparrow_wanted() && late()) {
        done(D1_SPARROW_NOT_NOW);
        d1_log("[sparrow] not called: the Guardian had no tick for %d ms (loading, dead, or D1_AMMO_SYNTHESIS=0)", LATE_MS);
    }
    return atomic_load_explicit(&g_answer, memory_order_relaxed);
}

// The first address whose code isn't the expected one, or 0
static u32 other_code(void) {
    for (size_t i = 0; i < sizeof k_code / sizeof *k_code; i++) {
        const u8* code = (const u8*)(uintptr_t)(g_image + k_code[i].va);
        u32 sum = 0x811C9DC5;
        if (!d1_mem_valid((u64)(uintptr_t)code, SUM_BYTES)) return k_code[i].va;
        for (int b = 0; b < SUM_BYTES; b++) sum = (sum ^ code[b]) * 0x01000193;
        if (sum != k_code[i].sum) return k_code[i].va;
    }
    return 0;
}

static void take_code(void) {
    u32 other = other_code();
    g_bound = other ? -1 : 1;
    if (other) {
        d1_log("[sparrow] unexpected code at eboot+0x%x: the Sparrow is only called with the Ghost", other);
        return;
    }
    void* at[sizeof(Game) / sizeof(void*)];
    for (size_t i = 0; i < sizeof at / sizeof *at; i++) at[i] = (void*)(uintptr_t)(g_image + k_code[i].va);
    memcpy(&g_game, at, sizeof at);
}

#define READ(at, v) d1_read((at), &(v), sizeof(v))

typedef struct { u64 record, ability, all; u32 slot; } Sparrow;

// The Guardian's record, and among the six abilities the one that has it: only the Sparrow's does
static int find(u32 entity, Sparrow* s) {
    u64 player, unit, base, at;
    u32 record, all, handle, of, slot, its;
    if (!d1_local_unit(&player, &unit) || !READ(player + PLAYER_RECORD, record) || !d1_content(g_image, record, &s->record) ||
        !d1_mem_valid(s->record, RECORD_FLAGS + 1) || !READ(s->record + RECORD_ENTITY, of) || of != entity ||
        !READ(player + PLAYER_ABILITIES, all) || !d1_object(all, &s->all))
        return 0;
    for (s->slot = 0; s->slot < SLOTS; s->slot++) {
        u64 held = s->all + HELD + s->slot * HELD_SIZE;
        if (READ(held + HELD_CONTENT, handle) && READ(held + HELD_AT, at) && d1_content(g_image, handle, &base) && d1_mem_valid(s->ability = base + at, ABILITY_SIZE) &&
            READ(s->ability + ABILITY_ENTITY, of) && of == entity && READ(s->ability + ABILITY_SLOT, slot) && slot == s->slot &&
            READ(s->ability + ABILITY_RECORD, its) && its == record)
            return 1;
    }
    return 0;
}

static int decided_here(u32 entity) {
    u32 bits;
    return READ(g_image + DECIDED_HERE + (entity >> 5 & 0xFF) * 4, bits) && bits >> (entity & 31) & 1;
}

// What the game says to calling it here and now: 0 it can come, else why not
static int look(const Sparrow* s) {
    _Alignas(16) u8 controls[CONTROLS] = {0};
    u8 held = 0, *flags = (u8*)(uintptr_t)(s->record + RECORD_FLAGS), ghost = *flags & GHOST_OUT;
    D1_GAMEV(g_game.no_controls, controls);
    controls[NAV_MODE] = 1;
    *flags |= GHOST_OUT;
    D1_GAMEV(g_game.look, (void*)(uintptr_t)s->ability, controls, controls, &held);
    *flags = (u8)((*flags & ~GHOST_OUT) | ghost);
    return *(const u8*)(uintptr_t)(s->ability + ABILITY_CAN);
}

static void refuse(int answer, const char* why) {
    done(answer);
    d1_log("[sparrow] not called: %s", why);
}

static void call(u32 entity) {
    static const struct { int answer; const char* why; } k_no[] = {
        [1] = {D1_SPARROW_NOT_NOW, "the Guardian has no body to make room for it"},
        [2] = {D1_SPARROW_WAIT, "the game's wait since the last one isn't over"},
        [3] = {D1_SPARROW_RIDING, "the Guardian rides already"},
        [4] = {D1_SPARROW_PLACE, "the game allows none in this place"},
        [5] = {D1_SPARROW_ROOM, "there is no room for it"},
        [6] = {D1_SPARROW_NOT_NOW, "the game waits for the Ghost"},
        [7] = {D1_SPARROW_NOT_NOW, "the game waits for Nav Mode"},
        [8] = {D1_SPARROW_NONE, "none is equipped"},
    };
    Sparrow s;
    u32 stage = D1_GAME(u32, g_game.stage);
    if (stage != STAGE_PVE) {
        done(D1_SPARROW_PLACE);
        d1_log("[sparrow] not called: not in a mission, a patrol, a strike or a raid (stage %u)", stage);
        return;
    }
    if (!decided_here(entity)) {
        refuse(D1_SPARROW_NOT_NOW, "this PC doesn't decide what the Guardian does");
        return;
    }
    if (!find(entity, &s)) {
        refuse(D1_SPARROW_NOT_NOW, "the Guardian's Sparrow ability wasn't found");
        return;
    }
    void* ability = (void*)(uintptr_t)s.ability;
    if (*(const u8*)(uintptr_t)(s.ability + ABILITY_STEP)) {
        refuse(D1_SPARROW_NOT_NOW, "it is being called with the Ghost");
        return;
    }
    int no = look(&s);
    if (no) {
        int known = no < (int)(sizeof k_no / sizeof *k_no);
        refuse(known ? k_no[no].answer : D1_SPARROW_NOT_NOW, known ? k_no[no].why : "a reason this doesn't know");
        return;
    }
    READ(s.record + RECORD_SPARROW, g_before);
    if (!D1_GAME(u8, g_game.start, ability)) {
        float charge = 0;
        s8 back = 0;
        READ(s.ability + ABILITY_CHARGE, charge);
        READ(s.all + HELD_BACK + s.slot, back);
        done(D1_SPARROW_NOT_NOW);
        d1_log("[sparrow] not called: the ability can't start now (charge %g, held back %d times)", charge, back);
        return;
    }
    D1_GAME(u8, g_game.go, ability, D1_GAME(u8, g_game.side, ability));
    atomic_store_explicit(&g_step, MADE, memory_order_release);
    d1_log("[sparrow] called");
}

// The Sparrow is the record's new vehicle, in this tick or soon after
static void appears(u32 entity) {
    Sparrow s;
    u64 now;
    u64 ms = clock_ms() - atomic_load_explicit(&g_asked_ms, memory_order_relaxed);
    if (find(entity, &s) && READ(s.record + RECORD_SPARROW, now) && now >> 32 != 0xFFFFFFFF && now != g_before) {
        done(D1_SPARROW_HERE);
        d1_log("[sparrow] here, %llu ms after the key", (unsigned long long)ms);
    } else if (ms > COMES_MS) {
        done(D1_SPARROW_NOT_NOW);
        d1_log("[sparrow] the game made none after all");
    }
}

void d1_sparrow_tick(u32 entity) {
    if (!g_bound) take_code();
    if (g_bound < 0) done(D1_SPARROW_NOT_NOW);
    if (atomic_load_explicit(&g_step, memory_order_acquire) == CALLED) {
        if (late()) refuse(D1_SPARROW_NOT_NOW, "asked for too long ago");
        else call(entity);
    }
    if (atomic_load_explicit(&g_step, memory_order_acquire) == MADE) appears(entity);
}

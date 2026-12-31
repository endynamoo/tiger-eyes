// SPDX-License-Identifier: GPL-2.0-or-later
// The player's Sparrow at once (d1sparrow.c, and the Guardian's tick of d1ammo.c that carries it), on a small stand-in for the game: a
// Guardian, his record and his six abilities laid out as 56578 has them, and what the game's functions do to them. With D1_EBOOT, every
// code check against the executable. No game, no window. Run from native/.
#include <assert.h>
#ifdef NDEBUG
#error assertions required
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static long clock_now = 100000;
static int test_time(struct timespec* t) { t->tv_sec = clock_now / 1000; t->tv_nsec = clock_now % 1000 * 1000000; return 0; }
#include "../src/d1sparrow.h"
#undef clock_gettime
#define clock_gettime(id, t) test_time(t)
#include "../src/d1sparrow.c"
#undef READ
#include "../src/d1ammo.c"

#define CODE 0x1019000
static u8 image[0x2680000], pages[0x4000 * 0x40];
static u8 player[0x2AF0], unit[0x100], abilities_of[0x700], ability[6][0x1000], record[0x1500], entries[7][0x40];
static int within(u64 at, u64 n, const void* p, size_t size) { return at >= (u64)(uintptr_t)p && at + n <= (u64)(uintptr_t)p + size; }
static int checked;
int d1_mem_valid(u64 at, u64 n) {
    checked++;
    return within(at, n, image, sizeof image) || within(at, n, pages, sizeof pages) || within(at, n, player, sizeof player) || within(at, n, unit, sizeof unit) ||
           within(at, n, abilities_of, sizeof abilities_of) || within(at, n, ability, sizeof ability) || within(at, n, record, sizeof record) || within(at, n, entries, sizeof entries);
}
static char said[1024];
static int lines;
void d1_log(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(said, sizeof said, fmt, ap);
    va_end(ap);
    lines++;
}
static int detours;
int d1_detour(u64 va, const u8* span, u32 len, void (*cb)(u64* regs, float* xmm)) { detours++; return 1; }
Module* d1_module_by_addr(u64 addr) { return NULL; }
static u64 at(const void* p) { return (u64)(uintptr_t)p; }
static void put4(void* p, u32 v) { memcpy(p, &v, 4); }
static void put8(void* p, u64 v) { memcpy(p, &v, 8); }
static u32 get4(const void* p) { u32 v; memcpy(&v, p, 4); return v; }

// ---- the stand-in ----
enum { ENTITY = 0x4C21, ABILITIES = 0x4321, SPARROW_SLOT = 5, RECORD = 0x80A6A007 };
static const u64 k_none = ~0ull, k_old = 0x0000033300000001, k_new = 0x0000033300000002;  // the same handle, given out again
static int alive, can, stage, starts, sides, goes, looks, refuses, makes, comes_after;

int d1_local_unit(u64* p, u64* u) { *p = at(player); *u = at(unit); return alive; }
int d1_local_entity(u32* entity) { *entity = ENTITY; return alive; }
int d1_object(u32 handle, u64* o) { *o = at(abilities_of); return handle == ABILITIES; }

static u32 PS4_SYSV_ABI g_stage(void) { return (u32)stage; }
static void PS4_SYSV_ABI g_no_controls(void* c) { memset(c, 0, 0xE0); memset((u8*)c + 0x7C, 0xFF, 12); }
static void PS4_SYSV_ABI g_look(void* a, const void* controls, const void* before, u8* held) {  // 0x617090
    const u8 *now = controls, *was = before;
    looks++;
    assert(a == ability[SPARROW_SLOT] && *held == 0 && get4(now + 0x7C) == 0xFFFFFFFF);
    for (int i = 0; i < 6; i++) assert(!now[0x34 + i]);  // no button
    ability[SPARROW_SLOT][0xC30] = !now[0x3A] || !was[0x3A] ? 7 : !(record[0x141B] & 4) ? 6 : (u8)can;
}
static u8 PS4_SYSV_ABI g_start(void* a) {  // 0x5AD5C0
    starts++;
    assert(a == ability[SPARROW_SLOT] && !ability[SPARROW_SLOT][0xC30] && !sides && !goes);
    if (refuses) return 0;
    ability[SPARROW_SLOT][0x5E1] = 1;
    return 1;
}
static u8 PS4_SYSV_ABI g_side(const void* a) { sides++; assert(a == ability[SPARROW_SLOT] && starts == 1 && !goes); return 0; }
static void there(void) { put8(record + 0x1218, makes ? k_new : k_none); }
static u8 PS4_SYSV_ABI g_go(void* a, u32 side) {  // 0x5AA430, which makes the vehicle
    goes++;
    assert(a == ability[SPARROW_SLOT] && !side && sides == 1);
    ability[SPARROW_SLOT][0x5E1] = 2;
    if (!comes_after) there();
    return 1;
}

static u32 player_tick[0x40];  // its component: the entity at +0x2C
static u64 regs[16];
static void tick(void) {
    if (comes_after && goes && !--comes_after) there();
    clock_now += 16;
    on_player_tick(regs, NULL);
}
static void content_at(int i, u32 handle, const void* thing) {
    u8 *p = pages + (handle >> 13 & (handle >> 31 ? 0x3FFF : 0x3FF)) * 0x40, *e = entries[i] + 16;
    put8(p + 0x10, at(e) - (u64)(handle & 0x1FFF) * 24);
    put4(p + 0x30, 24);
    put4(p + 0x34, 0xFFFFFFFF);
    put8(e + 8, at(e) - at(thing));  // the entry says how far away it lies
}
static void begin(void) {
    clock_now += 20000;
    d1_sparrow_answer();  // whatever was left is too late now
    memset(player, 0, sizeof player);
    memset(record, 0, sizeof record);
    memset(ability, 0, sizeof ability);
    memset(abilities_of, 0, sizeof abilities_of);
    put8(image + 0x1A238A0, at(image + 0x100));
    put8(image + 0x100, at(pages));
    put4(image + 0x267FE58 + (ENTITY >> 5 & 0xFF) * 4, 1u << (ENTITY & 31));
    put4(player + 0x2708, RECORD);
    put4(player + 0x2828, ABILITIES);
    content_at(6, RECORD, record);
    put4(record + 0x2C, ENTITY);
    put8(record + 0x1218, k_none);
    for (int i = 0; i < 6; i++) {
        u32 handle = 0x80A6C000u + (u32)i * 0x2000 + 3;
        content_at(i, handle, ability[i] - 0x40);
        put4(abilities_of + 0x450 + i * 0x30 + 0x18, handle);
        put8(abilities_of + 0x450 + i * 0x30 + 0x20, 0x40);
        put4(ability[i] + 0x2C, ENTITY);
        put4(ability[i] + 0x244, (u32)i);
    }
    put4(ability[SPARROW_SLOT] + 0xBF8, RECORD);
    alive = makes = 1;
    stage = 7;
    can = refuses = comes_after = 0;
    player_tick[0x2C / 4] = ENTITY;
    regs[9] = at(player_tick);
    starts = sides = goes = looks = lines = checked = 0;
    said[0] = 0;
}

// The mod off: the tick costs one look at a flag. It reads nothing of the game and writes nothing
static void nobody_asks(void) {
    static u8 before[sizeof image];
    begin();
    u8 r[sizeof record], a[sizeof ability], p[sizeof player];
    memcpy(before, image, sizeof image);
    memcpy(r, record, sizeof r);
    memcpy(a, ability, sizeof a);
    memcpy(p, player, sizeof p);
    regs[9] = 0;  // looked at, it would crash
    for (int i = 0; i < 1000; i++) tick();
    assert(!checked && !looks && !starts && !lines && !detours && d1_sparrow_answer() == D1_SPARROW_NOTHING);
    assert(!memcmp(before, image, sizeof image) && !memcmp(r, record, sizeof r) && !memcmp(a, ability, sizeof a) && !memcmp(p, player, sizeof p));
}

static void here_at_once(void) {
    for (int ghost = 0; ghost < 2; ghost++) {
        begin();
        put8(record + 0x1218, k_old);
        record[0x141B] = ghost ? 0x25 : 0x21;
        assert(d1_sparrow_call() == 1 && d1_sparrow_answer() == D1_SPARROW_COMING);
        assert(!d1_sparrow_call());  // one at a time
        tick();
        assert(looks == 1 && starts == 1 && sides == 1 && goes == 1);
        assert(d1_sparrow_answer() == D1_SPARROW_HERE && lines == 2 && strstr(said, "here, 16 ms"));
        assert(record[0x141B] == (ghost ? 0x25 : 0x21));  // the Ghost is as it was
        for (int i = 0; i < 100; i++) tick();
        assert(goes == 1 && lines == 2);  // one call, one Sparrow
        ability[SPARROW_SLOT][0x5E1] = 0;
        starts = sides = goes = 0;
        put8(record + 0x1218, k_old);
        assert(d1_sparrow_call() == 1);
        tick();
        assert(goes == 1);
    }
}

static void the_games_rules(void) {
    static const int answers[] = {0, D1_SPARROW_NOT_NOW, D1_SPARROW_WAIT, D1_SPARROW_RIDING, D1_SPARROW_PLACE, D1_SPARROW_ROOM, D1_SPARROW_NOT_NOW, D1_SPARROW_NOT_NOW, D1_SPARROW_NONE, D1_SPARROW_NOT_NOW};
    for (can = 1; can < 10; can++) {
        int no = can;
        begin();
        can = no;
        d1_sparrow_call();
        tick();
        assert(looks == 1 && !starts && !goes && d1_sparrow_answer() == answers[no] && lines == 1 && strstr(said, "not called: "));
        tick();
        assert(looks == 1 && lines == 1);  // not tried again by itself
        assert(!(record[0x141B] & 4));
    }
    begin();
    refuses = 1;
    float charge = 0.5f;
    memcpy(ability[SPARROW_SLOT] + 0x1FC, &charge, 4);
    abilities_of[0x590 + SPARROW_SLOT] = 2;
    d1_sparrow_call();
    tick();
    assert(starts == 1 && !goes && d1_sparrow_answer() == D1_SPARROW_NOT_NOW && strstr(said, "charge 0.5, held back 2 times"));
}

// The Crucible's interface is stage 8, the Tower's 9, orbit's 5: the game isn't even asked
static void only_in_missions_and_patrols(void) {
    for (int i = 0; i < 12; i++) {
        begin();
        stage = i;
        d1_sparrow_call();
        tick();
        assert(goes == (i == 7) && looks == (i == 7) && d1_sparrow_answer() == (i == 7 ? D1_SPARROW_HERE : D1_SPARROW_PLACE));
    }
}

static void nothing_it_is_not_sure_of(void) {
    u8* s = ability[SPARROW_SLOT];
    u8* held = abilities_of + 0x450 + SPARROW_SLOT * 0x30;
    const struct { const char* what; u8* where; u32 value; } broken[] = {
        {"another's ability", s + 0x2C, ENTITY + 1},  {"another slot", s + 0x244, 4},           {"another record", s + 0xBF8, RECORD + 1},
        {"no ability", held + 0x18, 0xFFFFFFFF},      {"ability 0", held + 0x18, 0},            {"far away", held + 0x24, 0x7FFF},
        {"no abilities", player + 0x2828, 0xFFFFFFFF}, {"no record", player + 0x2708, 0xFFFFFFFF}, {"another's record", record + 0x2C, ENTITY + 1},
        {"decided elsewhere", image + 0x267FE58 + (ENTITY >> 5 & 0xFF) * 4, 0}, {"with the Ghost already", s + 0x5E1, 1},
    };
    for (size_t i = 0; i < sizeof broken / sizeof *broken; i++) {
        begin();
        put4(broken[i].where, broken[i].value);
        d1_sparrow_call();
        tick();
        if (looks || starts || goes || lines != 1 || d1_sparrow_answer() != D1_SPARROW_NOT_NOW) { fprintf(stderr, "%s: it went ahead\n", broken[i].what); abort(); }
    }
    begin();
    player_tick[0x2C / 4] = ENTITY + 1;  // somebody else's tick
    d1_sparrow_call();
    tick();
    assert(!looks && d1_sparrow_answer() == D1_SPARROW_COMING);
    player_tick[0x2C / 4] = ENTITY;
    tick();
    assert(goes == 1 && d1_sparrow_answer() == D1_SPARROW_HERE);
}

static void later_or_never(void) {
    begin();
    comes_after = 3;
    d1_sparrow_call();
    tick();
    assert(goes == 1 && d1_sparrow_answer() == D1_SPARROW_COMING);
    for (int i = 0; i < 4; i++) tick();
    assert(goes == 1 && d1_sparrow_answer() == D1_SPARROW_HERE);
    for (int i = 0; i < 3; i++) {  // none before and none after; the old one gone and no new one; the old one still there
        begin();
        if (i) put8(record + 0x1218, k_old);
        makes = 0;
        comes_after = i == 2 ? 1000 : 0;
        d1_sparrow_call();
        for (int j = 0; j < 80; j++) tick();
        assert(goes == 1 && d1_sparrow_answer() == D1_SPARROW_NOT_NOW && strstr(said, "made none"));
    }
    // no Guardian: said once, and the key pressed then is forgotten
    begin();
    alive = 0;
    d1_sparrow_call();
    for (int i = 0; i < 100; i++) tick();
    assert(d1_sparrow_answer() == D1_SPARROW_NOT_NOW && d1_sparrow_answer() == D1_SPARROW_NOT_NOW && lines == 1 && strstr(said, "no tick"));
    alive = 1;
    tick();
    assert(!looks);
    begin();
    alive = 0;
    d1_sparrow_call();
    for (int i = 0; i < 100; i++) tick();
    alive = 1;
    tick();  // nobody asked for the answer meanwhile
    assert(!looks && lines == 1 && strstr(said, "too long ago"));
}

static void other_build(void) {
    begin();
    g_bound = 0;
    d1_sparrow_call();
    tick();
    assert(g_bound == -1 && lines == 1 && strstr(said, "unexpected code") && !looks && !goes && d1_sparrow_answer() == D1_SPARROW_NOT_NOW);
    d1_sparrow_call();
    tick();
    assert(lines == 1 && !goes);  // said once
}

static void eboot_sites(const char* path) {
    FILE* f = fopen(path, "rb");
    assert(f);
    assert(!fseek(f, 0x4000, SEEK_SET) && fread(image, 1, CODE, f) == CODE);
    fclose(f);
    assert(!other_code());
    for (size_t i = 0; i < sizeof k_code / sizeof *k_code; i++)
        for (int b = 0; b < SUM_BYTES; b++) {
            image[k_code[i].va + b] ^= 1;
            assert(other_code() == k_code[i].va);
            image[k_code[i].va + b] ^= 1;
        }
    g_bound = 0;
    take_code();
    assert(g_bound == 1 && at((void*)(uintptr_t)g_game.look) == g_image + 0x617090 && at((void*)(uintptr_t)g_game.start) == g_image + 0x5AD5C0 &&
           at((void*)(uintptr_t)g_game.go) == g_image + 0x5AA430);
}

int main(void) {
    g_image = at(image);
    g_game = (Game){g_stage, g_no_controls, g_look, g_start, g_side, g_go};
    g_bound = 1;
    nobody_asks();
    here_at_once();
    the_games_rules();
    only_in_missions_and_patrols();
    nothing_it_is_not_sure_of();
    later_or_never();
    other_build();
    const char* eboot = getenv("D1_EBOOT");
    if (eboot && *eboot) eboot_sites(eboot);
    else puts("sparrow_test: D1_EBOOT not set, addresses not checked against the executable");
    puts("sparrow_test: PASS");
    return 0;
}

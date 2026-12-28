// SPDX-License-Identifier: GPL-2.0-or-later
// src/d1carry_game.c without the game: a made-up memory laid out as build 56578 has it, the two hooks called as the game would, and
// everything that may not fit. With D1_EBOOT=<your own copy's decrypted eboot.bin> the places and offsets are also looked up in the
// executable's own code; without it that part is skipped.
#include <stdint.h>
static uint8_t* g_eb;
#define TELL_MS 60
#define CARRY_EB ((uint64_t)(uintptr_t)g_eb)
#include "../src/d1carry_game.c"
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

enum { EB_SIZE = 0x2A00000, HEAP = 0x40000 };
static u8 g_heap[HEAP] __attribute__((aligned(16)));
static u32 g_used;
static char g_said[4096];
static int g_wanted = 1, g_module = 1;
typedef void (*Hook)(u64*, float*);
static struct { u64 va; Hook cb; } g_hook[4];
static int g_hooks;

void d1_log(const char* fmt, ...) {
    size_t n = strlen(g_said);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_said + n, sizeof g_said - n, fmt, ap);
    va_end(ap);
}
int d1_mem_valid(u64 a, u64 n) {
    u64 e = (u64)(uintptr_t)g_eb, h = (u64)(uintptr_t)g_heap;
    return (a >= e && a + n <= e + EB_SIZE) || (a >= h && a + n <= h + HEAP);
}
int d1_vr_wanted(void) { return g_wanted; }
Module* d1_module_by_addr(u64 a) { (void)a; return g_module ? (Module*)g_eb : NULL; }
int d1_detour(u64 va, const u8* span, u32 len, void (*cb)(u64*, float*)) {
    assert(len >= 5 && !memcmp(g_eb + va, span, len));
    g_hook[g_hooks].va = va;
    g_hook[g_hooks++].cb = cb;
    return 1;
}
static u64 at_(const void* p) { return (u64)(uintptr_t)p; }
static u8* make(u32 n) {
    u8* p = g_heap + g_used;
    g_used += (n + 15u) & ~15u;
    assert(g_used <= HEAP);
    return p;
}
static void w32(u8* p, u32 at, u32 v) { memcpy(p + at, &v, 4); }
static void w64(u8* p, u32 at, u64 v) { memcpy(p + at, &v, 8); }
static void wf(u8* p, u32 at, float v) { memcpy(p + at, &v, 4); }

static u8 *g_tables, *g_objects, *g_parts, *g_rows, *g_here, *g_box[4], *g_asked, *g_body, *g_record, *g_holder, *g_arm[4], *g_rounds[4], *g_barrel[4], *g_reload[4];
// The object table: the entry's link leads to the object, whose own handle is at +0x24.
static void put_object(u32 handle, u8* o) {
    u8* e = g_objects + (handle & 0x1FFF) * 32;
    w64(e, 8, at_(e) - at_(o));
    w32(o, 0x24, handle);
}
// The table of tables: page 1 has rows of 32 bytes whose links lead to what they stand for.
static u32 put_part(u32 index, u8* o) {
    u8* row = g_parts + index * 32;
    w64(row, 8, at_(row) - at_(o));
    return 1u << 13 | index;
}
static void ref(u8* from, u32 at, u32 handle, u64 offset) { w32(from, at, handle); w64(from, at + 8, offset); }

enum { UNIT = 0x00406001, RECORD = 0x00406002, GUN = 0x00406010, BOX = 0x00406020, ENTITY = 0x00300010 };
static void build(void) {
    g_eb = calloc(1, EB_SIZE);
    assert(g_eb);
    g_objects = make(64 * 32), g_parts = make(64 * 32), g_rows = make(64 * 0xC0);
    w64(g_eb, 0x26897F0 + 8, at_(g_objects)), w32(g_eb, 0x26897F0 + 0x10, 32), w32(g_eb, 0x26897F0 + 0x28, 0xFFFFFFFF);
    g_tables = make(16);
    u8* pages = make(4 * 64);
    w64(g_eb, 0x1A238A0, at_(g_tables)), w64(g_tables, 0, at_(pages));
    w64(pages, 64 + 0x10, at_(g_parts)), w32(pages, 64 + 0x30, 32), w32(pages, 64 + 0x34, 0xFFFFFFFF);
    g_here = make(0x80);
    w64(g_eb, 0x273EB80, at_(g_here)), w32(g_here, 8, UNIT);
    g_body = make(0x900), g_record = make(0xC00), g_holder = make(0x300);
    put_object(UNIT, g_body), put_object(RECORD, g_record);
    w32(g_body, 0x68, RECORD);
    ref(g_record, 0xBC0, put_part(1, g_holder - 0x40), 0x40);  // a part begins somewhere inside
    g_asked = make(0x100);
    w64(g_eb, 0x26C6EE0, at_(g_asked)), w32(g_asked, 0x88, 0xFFFFFFFF);
    w64(g_eb, 0x2692220 + 8, at_(g_rows)), w32(g_eb, 0x2692220 + 0x10, 0xC0);
    static const struct { int mag, size, reserve; float load, full, empty; } gun[4] = {{12, 18, 90, 18, 1.8f, 2.2f}, {2, 5, 9, 1, 0.6f, 0.5f}, {0, 2, 3, 2, 2.9f, 2.9f}, {0, 0, 0, 0, 0, 0}};
    for (u32 i = 0; i < 3; i++) {
        u8* o = g_arm[i] = make(0x2500);
        put_object(GUN + i, o);
        w32(o, 0x2C, ENTITY + i);
        // The entity's row leads to a box of 0x80 bytes with the gun's handle in it; what lies behind that word is no offset.
        g_box[i] = make(0x80);
        put_object(BOX + i, g_box[i]);
        w32(g_box[i], 0x2C, ENTITY + i), w32(g_box[i], 0x60, GUN + i), w64(g_box[i], 0x68, 0xFFFFFFFF);
        w32(g_rows, (ENTITY + i - 0x00300000) * 0xC0 + 0xA8, BOX + i);
        g_barrel[i] = make(0xE00), g_reload[i] = make(0x200);
        g_rounds[i] = o + 0x2250;  // where the lab's words and the code's meet
        wf(o, 0x60, 1.0f), wf(o, 0x64, 0.5f);  // in the gun itself there are numbers at that place
        ref(o, 0x778, put_part(5 + i * 4, o), 0x2250);
        w32(o, 0x9B8, 1), ref(o, 0x9D8, put_part(6 + i * 4, g_barrel[i]), 0);
        ref(g_barrel[i], 0xD08, put_part(7 + i * 4, g_reload[i]), 0);
        ref(g_reload[i], 0x1D0, 1u << 13 | (5 + i * 4), 0x2250);
        w32(g_rounds[i], 0x244, (u32)gun[i].mag), w32(g_rounds[i], 0x240, (u32)gun[i].reserve), wf(g_rounds[i], 0x11C, (float)gun[i].size), wf(g_rounds[i], 0x1AC, gun[i].load);
        wf(g_reload[i], 0x14C, gun[i].full), wf(g_reload[i], 0x17C, gun[i].empty);
        w32(g_holder, 0x1F4 + 12 * i, ENTITY + i);
        // it is a part of the whole gun, whose entity is at +0x2C: one step up, relative
        w64(g_reload[i], 0x18, at_(o) - at_(g_reload[i]) - 0x18);
    }
    w32(g_holder, 0x1F4 + 36, 0xFFFFFFFF);
    w32(g_holder, 0x1E4, 0), w32(g_body, 0x83C, GUN);
}
static D1CarryGame g;
static void hold(u32 slot) { w32(g_holder, 0x1E4, slot), w32(g_body, 0x83C, GUN + slot); }
static void pause_ms(int ms) { nanosleep(&(struct timespec){ms / 1000, (long)(ms % 1000) * 1000000}, NULL); }
static void nothing(const char* what) {
    int r = d1_carry_game(&g);
    if (r || g.known || g.slot != -1 || g.size || g.has[0]) { fprintf(stderr, "carry_game_test: read although %s\n", what); exit(1); }
}

static void reading(void) {
    assert(d1_carry_game(&g) && g.known);
    assert(g.slot == 0 && g.next == 0 && g.weapon == ENTITY && g.has[0] && g.has[1] && g.has[2] && !g.has[3]);
    assert(g.mag == 12 && g.size == 18 && g.reserve == 90 && g.per_load == 18 && g.phase == 0 && g.phase_s == 0 && g.load_s == 1.8f);
    hold(1);
    w32(g_asked, 0x88, 2);
    w32(g_reload[1], 0x1A8, 2), wf(g_reload[1], 0x1AC, 0.55f);
    assert(d1_carry_game(&g) && g.slot == 1 && g.next == 2 && g.mag == 2 && g.per_load == 1 && g.phase == 2 && g.phase_s == 0.55f);
    w32(g_reload[1], 0x1A8, 0), w32(g_asked, 0x88, 0xFFFFFFFF);
    hold(2);
    assert(d1_carry_game(&g) && g.mag == 0 && g.load_s == 2.9f && g.next == 2);

    // Between two weapons, with none, without a body, with a stale handle: nothing.
    w32(g_body, 0x83C, GUN + 1), nothing("another gun is still in the hands"), hold(0);
    w32(g_holder, 0x1E4, 0xFFFFFFFF), nothing("no weapon is in the hands"), hold(0);
    w32(g_here, 8, 0xFFFFFFFF), nothing("there is no body");
    w32(g_here, 8, UNIT + 0x2000), nothing("the body's handle is stale"), w32(g_here, 8, UNIT);
    w32(g_box[0], 0x60, 0xFFFFFFFF), nothing("the box is empty"), w32(g_box[0], 0x60, GUN);
    w64(g_eb, 0x1A238A0, 0x1234), nothing("the tables are not there"), w64(g_eb, 0x1A238A0, at_(g_tables));
    assert(d1_carry_game(&g));
    // Said so far: that it is read. What can't be read for a moment only is nobody's business.
    assert(strstr(g_said, "the weapon is read: slot 0, 12 of 18 rounds, 90 in reserve") && !strstr(g_said, "not been read"));
    // For longer: the reason, once, also where nothing is wrong; another reason again; and that it is read again.
    g_said[0] = 0;
    w32(g_here, 8, 0xFFFFFFFF), nothing("there is no body"), pause_ms(TELL_MS + 20);
    for (int i = 0; i < 3; i++) nothing("there is no body");
    assert(strstr(g_said, "no Guardian of ours in the world") && !strstr(strstr(g_said, "[carry]") + 1, "[carry]"));
    w32(g_here, 8, UNIT), w32(g_arm[0], 0x2C, ENTITY + 7);
    nothing("the gun is another entity's");
    assert(strstr(g_said, "another entity's"));
    w32(g_arm[0], 0x2C, ENTITY);
    g_said[0] = 0;
    assert(d1_carry_game(&g) && d1_carry_game(&g));
    assert(strstr(g_said, "the weapon is read") && !strstr(strstr(g_said, "[carry]") + 1, "[carry]"));
    w32(g_rounds[0], 0x244, 0x7F000000), nothing("the rounds are no such number"), w32(g_rounds[0], 0x244, 12);
    ref(g_arm[0], 0x778, 1u << 13 | 5, 0x2240), nothing("the rounds are elsewhere"), ref(g_arm[0], 0x778, 1u << 13 | 5, 0x2250);
    // A sword takes no rounds; a gun whose reload can't be read can't be held back either.
    w32(g_arm[0], 0x778, 0xFFFFFFFF);
    assert(d1_carry_game(&g) && g.size == 0 && !g.holds);
    w32(g_arm[0], 0x778, 1u << 13 | 5);
    w32(g_reload[0], 0x1D0, 1u << 13 | 9);
    assert(d1_carry_game(&g) && g.size == 18 && !g.holds && g.load_s == 0);
    w32(g_reload[0], 0x1D0, 1u << 13 | 5);
}

static const u8 k_display[7] = {0x41, 0xC7, 0x85, 0xF8, 0x28, 0, 0};
static const u8 k_empty[14] = {0x8B, 0x85, 0x48, 0xFF, 0xFF, 0xFF, 0x3C, 0x01, 0x75, 0x09, 0x45, 0x84, 0xF6, 0x0F};
static const u8 k_buttons[15] = {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57, 0x41, 0x56, 0x53, 0x50, 0x49, 0x89, 0xD7, 0x89, 0xF3};
static u32 press(u32 bits, u32 controller) {
    u8 control[0x100] = {0};
    u64 regs[16] = {0};
    w32(control, 0x90, controller);
    regs[9] = at_(control), regs[10] = bits;
    g_hook[1].cb(regs, NULL);
    return (u32)regs[10];
}
static int waits(int gun) {  // the empty gun asks to reload, its trigger up: 1: it does not
    u8 frame[0x100];
    memset(frame, 0, sizeof frame);
    u64 regs[16] = {0};
    regs[3] = at_(g_reload[gun]), regs[11] = at_(frame) + 0xF0, regs[2] = 0xAB01;
    g_hook[0].cb(regs, NULL);
    int not_now = frame[0xF0 - 0xB8];
    assert(regs[2] == (not_now ? 0xAB00 : 0xAB01));
    for (int i = 0; i < 0x100; i++) assert(!frame[i] || i == 0xF0 - 0xB8);
    return not_now;
}
static void hooks(void) {
    g_said[0] = 0;
    // Another build, no VR: nothing is touched.
    d1_carry_game_install();
    assert(!g_hooks && strstr(g_said, "not build 56578"));
    memcpy(g_eb + 0x7E40CF, k_display, 7);
    g_wanted = 0, d1_carry_game_install(), g_wanted = 1;
    assert(!g_hooks);
    d1_carry_game_install();  // the build, but not the code at the two places
    assert(!g_hooks && !g_hold_in && !g_ask_in && strstr(g_said, "unexpected code"));
    memcpy(g_eb + 0x709698, k_empty, 14), memcpy(g_eb + 0x748E70, k_buttons, 15);
    d1_carry_game_install();
    assert(g_hooks == 2 && g_hook[0].va == 0x709698 && g_hook[1].va == 0x748E70);
    assert(d1_carry_game(&g) && g.holds && g.direct);

    D1CarryOut o = {0};
    assert(!waits(0) && press(0x10, 1) == 0x10);
    o.hold_reload = 1, o.weapon = ENTITY;
    d1_carry_game_ask(&o);
    assert(waits(0) && !waits(1));  // ours, and nobody else's
    o.hold_reload = 0;
    d1_carry_game_ask(&o);
    assert(!waits(0));
    // A reload: pressed, then held, as long as it is asked for; what else is pressed goes through.
    o.ask = D1C_ASK_RELOAD;
    d1_carry_game_ask(&o);
    assert(press(0x10, 2) == 0x10);
    assert(press(0x10, 1) == 0x10010 && press(0, 1) == 0x20000);
    d1_carry_game_ask(&o);
    assert(press(0, 1) == 0x20000);
    o.ask = 0;
    d1_carry_game_ask(&o);
    assert(press(0, 1) == 0);
    // Swaps: once each
    o.ask = D1C_ASK_SWAP, d1_carry_game_ask(&o), o.ask = 0, d1_carry_game_ask(&o);
    assert(press(0, 1) == 0x80000 && press(0, 1) == 0);
    o.ask = D1C_ASK_HEAVY, d1_carry_game_ask(&o);
    assert(press(0, 1) == 0x100000 && press(0, 1) == 0);
    // The hands' thread stops: soon the game is as it was, and an old ask does nothing.
    o.hold_reload = 1, o.ask = D1C_ASK_RELOAD | D1C_ASK_SWAP;
    d1_carry_game_ask(&o);
    assert(waits(0));
    pause_ms(ASK_MS + 60);
    assert(!waits(0) && press(0, 1) == 0);
    d1_carry_game_ask(&o), d1_carry_game_ask(NULL);
    assert(!waits(0));
}

// ---- The executable itself ----
static u8* g_file;
static size_t g_file_size;
static const u8* code(u64 va, u32 n) {
    u64 table;
    u16 count;
    memcpy(&table, g_file + 0x20, 8), memcpy(&count, g_file + 0x38, 2);
    for (u32 i = 0; i < count; i++) {
        u32 type;
        u64 off, at, size;
        const u8* p = g_file + table + i * 56ull;
        memcpy(&type, p, 4), memcpy(&off, p + 8, 8), memcpy(&at, p + 16, 8), memcpy(&size, p + 32, 8);
        if (type == 1 && va >= at && va + n <= at + size && off + (va - at) + n <= g_file_size) return g_file + off + (va - at);
    }
    return NULL;
}
static int executable(void) {
    const char* path = getenv("D1_EBOOT");
    if (!path || !*path) { printf("carry_game_test: D1_EBOOT is not set: the places in the executable are not checked\n"); return 0; }
    FILE* f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "carry_game_test: D1_EBOOT cannot be read\n"); exit(1); }
    fseek(f, 0, SEEK_END), g_file_size = (size_t)ftell(f), rewind(f);
    g_file = malloc(g_file_size);
    assert(g_file && fread(g_file, 1, g_file_size, f) == g_file_size && !memcmp(g_file, "\x7f" "ELF", 4));
    fclose(f);
    static const struct { u64 va; const char* bytes; u32 n; const char* what; } k[] = {
#define AT(va, b, what) {va, b, sizeof b - 1, what}
        AT(0x7E40CF, "\x41\xC7\x85\xF8\x28\x00\x00", "the build"),
        AT(0x709698, "\x8B\x85\x48\xFF\xFF\xFF\x3C\x01\x75\x09\x45\x84\xF6\x0F\x84", "an empty gun reloads by itself"),
        AT(0x709484, "\x49\x89\xFD", "... its reload is in r13"),
        AT(0x709475, "\x89\x8D\x48\xFF\xFF\xFF", "... \"not now\" at [rbp-0xB8]"),
        AT(0x70961B, "\x44\x8B\xB5\x50\xFF\xFF\xFF", "... the trigger is up: r14"),
        AT(0x709ADE, "\x23\x59\x2C", "a reload's gun: +0x2C of the whole"),
        AT(0x748E70, "\x55\x48\x89\xE5\x41\x57\x41\x56\x53\x50\x49\x89\xD7\x89\xF3", "the control's bits"),
        AT(0x748EFD, "\xF7\xC3\x00\x00\x01\x00\x74\x05\x41\x80\x4F\x78\x03", "bit 16: reload pressed"),
        AT(0x748F0A, "\xF7\xC3\x00\x00\x02\x00\x74\x05\x41\x80\x4F\x78\x01", "bit 17: reload held"),
        AT(0x748F29, "\xF7\xC3\x00\x00\x08\x00\x74\x0D\x4C\x89\xF7\xBE\x01\x00\x00\x00", "bit 19: swap, the second way"),
        AT(0x748F3E, "\xF7\xC3\x00\x00\x10\x00\x74\x0D\x4C\x89\xF7\xBE\x02\x00\x00\x00", "bit 20: heavy"),
        AT(0x7440C0, "\x8B\x87\x90\x00\x00\x00\xFF\xC8\x48\x63\xC0\x48\xC1\xE0\x07", "the slot asked for: 0x80 a controller"),
        AT(0x7440D6, "\x8B\x84\x01\x88\x00\x00\x00\xC3", "... at +0x88"),
        AT(0x663940, "\x8B\x87\xE4\x01\x00\x00\xC3", "the slot in the hands"),
        AT(0x6638C0, "\x48\x63\xC6\x48\x8D\x04\x40\x8B\x84\x87\xF4\x01\x00\x00\xC3", "the weapon in a slot"),
        AT(0xBD523D, "\x45\x8B\x9A\xC0\x0B\x00\x00", "the body's weapon holder"),
        AT(0xBD52B0, "\x49\x03\xBA\xC8\x0B\x00\x00", "... and its offset"),
        AT(0x923124, "\x48\x8B\x09\x8B\x44\x81\x08\xC3", "the body of the player at a controller"),
        AT(0x6EDA0F, "\x8B\x84\x07\xA8\x00\x00\x00\xC3", "an entity's box"),
        AT(0xBCF4D4, "\x48\x83\xC1\x50\x48\x89\xC8\xC3", "... what is in it, at +0x50"),
        AT(0x6FC7B8, "\x8B\x49\x10\x83\xF9\xFF\x74\x68\x89\xCE\xC1\xFE\x0D", "... the gun's handle 0x10 further, used without an offset"),
        AT(0x6FC803, "\x48\x8B\x8E\x78\x07\x00\x00\x48\x8B\x96\x80\x07\x00\x00", "a gun's rounds"),
        AT(0x707470, "\x8B\x87\x40\x02\x00\x00\xC3", "in reserve"),
        AT(0x5B0440, "\x8B\x87\x44\x02\x00\x00\xC3", "in the magazine"),
        AT(0x707460, "\xC5\xFA\x2C\x87\x1C\x01\x00\x00\xC3", "a magazine's size"),
        AT(0x707BB9, "\xC4\xC1\x7A\x2A\xC7\xC5\xFA\x58\x83\xAC\x01\x00\x00", "rounds a load brings"),
        AT(0x6F9025, "\x41\x83\xBD\xB8\x09\x00\x00\x00", "how many barrels"),
        AT(0x6F902F, "\x49\x8D\x9D\xE0\x09\x00\x00", "the first barrel"),
        AT(0x6FE538, "\x41\x8B\x86\x08\x0D\x00\x00", "a barrel's reload"),
        AT(0x708F80, "\x45\x89\xB4\x24\xA8\x01\x00\x00", "what runs of it"),
        AT(0x709169, "\xC4\xC1\x7A\x11\x8C\x24\xAC\x01\x00\x00", "... for how long"),
        AT(0x7090E3, "\x49\x8D\x8C\x24\x7C\x01\x00\x00\x49\x8D\x94\x24\x4C\x01\x00\x00", "s a load takes, empty and not"),
#undef AT
    };
    int n = 0;
    for (u32 i = 0; i < sizeof k / sizeof *k; i++) {
        const u8* p = code(k[i].va, k[i].n);
        if (!p || memcmp(p, k[i].bytes, k[i].n)) {
            fprintf(stderr, "carry_game_test: 0x%llx (%s) is not what 56578 has there:", (unsigned long long)k[i].va, k[i].what);
            for (u32 b = 0; p && b < k[i].n; b++) fprintf(stderr, " %02X", p[b]);
            fputc('\n', stderr);
            exit(1);
        }
        n++;
    }
    printf("carry_game_test: %d places in the executable are as they were read\n", n);
    return n;
}

int main(void) {
    build();
    reading();
    hooks();
    executable();
    printf("carry_game_test: pass\n");
    return 0;
}

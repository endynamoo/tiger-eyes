// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The reading thread's shortcuts: a shader's code is looked at once per epoch (d1_signal_epoch) and again as soon as that moves,
// and descriptors read one after the other through a table's remembered place are the ones d1_desc_value reads.
// Made-up memory and invented instructions; no GPU.
#ifdef NDEBUG
#error This test requires assertions
#endif
#include <assert.h>
#include "../src/render.c"

static _Alignas(256) u32 code[64];
enum { MEM = 1 << 16 };
static _Alignas(16) u8 mem[MEM];  // what the game would see at MEM_AT
#define MEM_AT 0x10000000ull
static u64 epoch;
static int reads;
_Atomic u32 d1_ab_off;
u64 d1_signal_epoch(void) { return epoch; }
int d1_mem_valid(u64 a, u64 n) {
    u64 c = (uintptr_t)code;
    return (a >= MEM_AT && a + n <= MEM_AT + MEM) || (a >= c && a + n <= c + sizeof code);
}
void d1_draw_dma_read(u64 a, void* out, u64 n) { reads++; assert(a >= MEM_AT && a + n <= MEM_AT + MEM); memcpy(out, mem + (a - MEM_AT), n); }
void d1_log(const char* fmt, ...) { (void)fmt; }
int d1_draw_flatten(void) { return 0; }
int d1_draw_direct_vsharp(void) { return 0; }
int d1_vk_enabled(void) { return 1; }
int d1vk_min_lod(void) { return 1; }
int d1vk_vs_features(void) { return 0; }

static ShaderEnt* get(void) {
    const u32 user[16] = {0}, cntl[32] = {0};
    return translate_one((uintptr_t)code, 0, GCN_STAGE_PS, user, 0, 0, cntl, 4 | (6 << 4), 0, ~0ull);
}
static void code_epochs(void) {
    const u32 original[] = {(45u << 25) | 256, 0xf8000c1f, 0, 0xbf810000};
    memcpy(code, original, sizeof original);
    ShaderEnt* e = get();
    assert(e && e->status == ST_OK && get() == e && e->same_at == epoch + 1);
    epoch++;  // the same code still
    assert(get() == e && e->same_at == epoch + 1);
    epoch++;  // the game was told the memory is free, and another shader lies there
    code[1] = 0xf800000f;
    ShaderEnt* n = get();
    assert(n && n != e && e->dead && n->status == ST_OK);
    // D1_AB_OFF=code: looked at at every draw
    atomic_store(&d1_ab_off, D1_AB_CODE);
    code[1] = 0xf8000c1f;
    assert(get() != n && n->dead);
    atomic_store(&d1_ab_off, 0);
}

static u32 rnd(void) { static u32 x = 2463534242u; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static void descriptors(void) {
    for (u32 i = 0; i < MEM; i += 8) {  // pointers everywhere: most into this memory, some to nowhere
        u64 p = rnd() % 8 ? MEM_AT + (rnd() % MEM & ~7u) : 0x500000000ull + rnd();
        memcpy(mem + i, &p, 8);
    }
    int plain = 0, chased = 0, zero = 0;
    for (int round = 0; round < 20000; round++) {
        u32 user[16];
        for (int i = 0; i < 16; i += 2) {
            u64 p = MEM_AT + (rnd() % MEM & ~7u);
            user[i] = (u32)p; user[i + 1] = (u32)(p >> 32) | rnd() << 8;  // only the low byte belongs to the address
        }
        GcnRef r[STAGE_MAX_RES];
        for (int i = 0; i < STAGE_MAX_RES; i++) {
            if (i && rnd() % 4) { r[i] = r[i - 1]; if (r[i].nlevels) r[i].offs[r[i].nlevels - 1] += 32; continue; }  // the next in the same table
            r[i] = (GcnRef){.user = rnd() % 10 ? (int)(rnd() % 4) * 2 : -1, .nlevels = (int)(rnd() % 4), .k = {1, 2, 3, 4}};
            for (int l = 0; l < 3; l++) r[i].offs[l] = rnd() % 64 * 8;
        }
        DescChase c = {0};
        int dwords = rnd() & 1 ? 8 : 4;
        for (int i = 0; i < STAGE_MAX_RES; i++) {
            u32 a[8] = {0}, b[8];
            memset(b, 0xee, sizeof b);
            reads = 0;
            d1_desc_value(&(DescCtx){user}, &r[i], dwords, a);
            plain += reads;
            reads = 0;
            d1_desc_next(user, &r[i], dwords, b, &c);
            chased += reads;
            assert(!memcmp(a, b, sizeof a));
            zero += !(a[0] | a[1] | a[2] | a[3]);
        }
    }
    assert(chased < plain * 3 / 4 && zero > 1000);
    printf("descriptors: %d reads of memory instead of %d\n", chased, plain);
}

int main(void) {
    code_epochs();
    descriptors();
    puts("shader_epoch_test: ok");
    return 0;
}

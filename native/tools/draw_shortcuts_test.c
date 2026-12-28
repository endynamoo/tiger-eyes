// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The recording thread's shortcuts change nothing but the time: memory kept for the next texture (D1_TEX_KEEP_MB) is never
// given out twice, too early or for another size, and a draw that skips its texture lookups (same_again) gets what the
// lookups would have given. Made-up textures and a made-up Vulkan; no device.
#include "../src/draw.c"
#include <assert.h>

#define X(n) PFN_##n n;
FUNCS(X)
#undef X

void d1_log(const char* fmt, ...) { (void)fmt; }
int d1_render_height(void) { return 1080; }
int d1vk_depth_bounds(void) { return 0; }
int d1vk_bias_clamp(void) { return 0; }
void d1_geo_drop(u64 addr, u64 len) { (void)addr; (void)len; }
void d1_ftl_gpu_time(u64 tv, u64 ns) { (void)tv; (void)ns; }
void d1_ftl_qsubmit(u64 tl) { (void)tl; }
void d1_gpu_gone(const char* what, int r) { (void)what; (void)r; abort(); }
u64 d1_tsc_freq(void) { return 0; }
u64 d1_ws_now(void) { return 0; }
void d1_ws_add(const char* what, u64 ra, u64 t0) { (void)what; (void)ra; (void)t0; }
int d1vk_depth_copy(void) { return 0; }
u32 d1vk_geo_record(VkCommandBuffer cb, u64 tl) { (void)cb; (void)tl; return 0; }
void d1vk_geo_submit(u64 done, u64 tl) { (void)done; (void)tl; }
VkCommandBuffer d1vk_mirror_record(u32 slot) { (void)slot; return NULL; }
pthread_mutex_t* d1vk_lock(void) { static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; return &m; }
VkQueue d1vk_queue(void) { return NULL; }
void d1vk_sync_memory(void) {}
u32 d1vk_find_mem(u32 bits, VkMemoryPropertyFlags want) { (void)want; return bits & 1 ? 0 : 1; }
int d1_prompts_button(int b) { (void)b; return 0; }
void d1_prompts_button_draw(int b, u8* px, int n) { (void)b; (void)px; (void)n; }
int d1_mem_valid(u64 a, u64 n) { (void)a; (void)n; return 0; }  // so that a texture that must be read again shows

// ---- the made-up device: every image needs the size its handle says, and no memory may hold two images at once
enum { MEMS = 4096 };
static struct { u64 size; u32 type; int live; VkImage in; } g_m[MEMS];
static struct { u64 size; u32 bits; int mem; } g_i[MEMS * 4];
static int g_nm = 1, g_ni = 1, g_allocs, g_fail;
static VkImage new_image(u64 size, u32 bits) { assert(g_ni < MEMS * 4); g_i[g_ni].size = size; g_i[g_ni].bits = bits; return (VkImage)(uintptr_t)g_ni++; }
static void VKAPI_CALL requirements(VkDevice d, VkImage i, VkMemoryRequirements* r) {
    (void)d;
    *r = (VkMemoryRequirements){.size = g_i[(uintptr_t)i].size, .alignment = 1, .memoryTypeBits = g_i[(uintptr_t)i].bits};
}
static VkResult VKAPI_CALL allocate(VkDevice d, const VkMemoryAllocateInfo* i, const VkAllocationCallbacks* a, VkDeviceMemory* o) {
    (void)d; (void)a;
    *o = (VkDeviceMemory)(uintptr_t)0xdead;
    if (g_fail) { g_fail--; return VK_ERROR_OUT_OF_DEVICE_MEMORY; }
    assert(g_nm < MEMS);
    g_allocs++;
    g_m[g_nm].size = i->allocationSize; g_m[g_nm].type = i->memoryTypeIndex; g_m[g_nm].live = 1; g_m[g_nm].in = VK_NULL_HANDLE;
    *o = (VkDeviceMemory)(uintptr_t)g_nm++;
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL bind_memory(VkDevice d, VkImage i, VkDeviceMemory m, VkDeviceSize o) {
    (void)d; (void)o;
    uintptr_t k = (uintptr_t)m, n = (uintptr_t)i;
    assert(k < MEMS && g_m[k].live && !g_m[k].in && g_m[k].size == g_i[n].size && g_m[k].type == d1vk_find_mem(g_i[n].bits, 0));
    g_m[k].in = i; g_i[n].mem = (int)k;
    return VK_SUCCESS;
}
static void VKAPI_CALL destroy_image(VkDevice d, VkImage i, const VkAllocationCallbacks* a) {
    (void)d; (void)a;
    if (i) { g_m[g_i[(uintptr_t)i].mem].in = VK_NULL_HANDLE; g_i[(uintptr_t)i].mem = 0; }
}
static void VKAPI_CALL destroy_view(VkDevice d, VkImageView v, const VkAllocationCallbacks* a) { (void)d; (void)v; (void)a; }
static void VKAPI_CALL free_memory(VkDevice d, VkDeviceMemory m, const VkAllocationCallbacks* a) {
    (void)d; (void)a;
    if (!m) return;
    assert(g_m[(uintptr_t)m].live && !g_m[(uintptr_t)m].in);
    g_m[(uintptr_t)m].live = 0;
}

static u32 rnd(void) { static u32 x = 12345; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static int live_bytes(void) { u64 n = 0; for (int i = 1; i < g_nm; i++) if (g_m[i].live) n += g_m[i].size; return (int)(n >> 20); }

static void kept_memory(void) {
    D.now = 1000000000ull;
    D.mem_budget_ok = 1;
    D.vram_room = 4ull << 30;
    static const u64 sizes[4] = {1u << 20, 1u << 20, 3u << 20, 80u << 20};  // the last is too large to keep
    Garbage in_use[32] = {0};
    for (int i = 0; i < 1500; i++) {
        Garbage* g = &in_use[rnd() % 32];
        if (g->img) garbage_free(g);
        *g = (Garbage){new_image(sizes[rnd() % 4], rnd() & 1 ? 1 : 2), VK_NULL_HANDLE, VK_NULL_HANDLE};
        VkDeviceSize size = 0;
        assert(!image_memory_for(g->img, &g->mem, &size, 1) && g->mem && size == g_i[(uintptr_t)g->img].size);
        assert(g_kept_bytes <= 256ull << 20 && g_nkept <= KEPT_MAX);
        D.now += 1000000;
    }
    assert(g_kept_taken > 700 && g_allocs < 800);
    // memory with old contents only goes to an image that is written whole
    u64 taken = g_kept_taken;
    VkDeviceMemory m;
    VkImage im = new_image(1u << 20, 1);
    assert(g_nkept && !image_memory(im, &m, NULL) && g_kept_taken == taken);
    // out of memory: what is kept goes first, then the allocation is tried again
    g_fail = 1;
    im = new_image(12345, 1);
    assert(!image_memory_for(im, &m, NULL, 1) && !g_nkept && !g_kept_bytes);
    g_fail = 1;
    im = new_image(12346, 1);
    assert(image_memory_for(im, &m, NULL, 1) && !m);
    // the GPU's memory runs short, or it has not been needed for a while: nothing stays
    for (int i = 0; i < 32; i++) if (in_use[i].img) { garbage_free(&in_use[i]); in_use[i] = (Garbage){0}; }
    assert(g_nkept);
    D.vram_room = 100ull << 20;
    for (int i = 0; i < 20; i++) { D.now += 30000000; kept_expire(); }
    assert(!g_nkept);
    D.vram_room = 4ull << 30;
    Garbage one = {new_image(1u << 20, 1), VK_NULL_HANDLE, VK_NULL_HANDLE};
    assert(!image_memory_for(one.img, &one.mem, NULL, 1));
    garbage_free(&one);
    assert(g_nkept == 1);
    D.now += 30000000; kept_expire();
    assert(g_nkept == 1);
    D.now += KEPT_IDLE_NS; kept_expire();
    assert(!g_nkept);
    assert(live_bytes() < 8);  // only what the checks above still hold
}

// ---- same_again
enum { NTEX = 40, NMAT = 12 };
static u32 desc(u32 i, u32 w) { static const u32 k[8] = {0, 35u << 20, 63 | 63u << 14, 9u << 28 | 13u << 20 | 0xfac, 0, 0, 0, 0}; return w ? k[w] : 0x1000 + i * 0x100; }
static Tex* tex_at(u32 i) {
    u32 key[7];
    for (u32 w = 0; w < 6; w++) key[w] = desc(i, w);
    key[6] = 9;
    for (int k = g_tex_head[tex_key_hash(key)]; k >= 0; k = g_tex[k].next) if (!memcmp(g_tex[k].key, key, sizeof key)) return &g_tex[k];
    return NULL;
}
static void make_tex(u32 i) {
    Tex* x = &g_tex[g_ntex];
    memset(x, 0, sizeof *x);
    for (u32 w = 0; w < 6; w++) x->key[w] = desc(i, w);
    x->key[6] = 9;
    x->addr = (u64)desc(i, 0) << 8;
    x->size = 0x8000;
    x->live = 1;
    x->img = (VkImage)(uintptr_t)(5000 + i);
    x->view = (VkImageView)(uintptr_t)(7000 + i);
    x->checked = x->used = D.now;
    g_ta[g_ntex] = x->addr; g_te[g_ntex] = x->addr + x->size;
    u32 h = tex_key_hash(x->key);
    x->next = g_tex_head[h];
    g_tex_head[h] = g_ntex++;
}
static ShaderEnt g_vs, g_ps[NMAT];
static GcnResource g_res[NMAT][6];
static u32 g_data[NMAT][6 * 8];
static VkImageView plain_view(int mat, int i) { return texture_view(&g_ps[mat].images[i], &g_data[mat][i * 8]); }

static void same_bindings(void) {
    D.tex_on = 1;
    D.now = 2000000000ull;
    D.flushes = 7;
    D.last_set = (VkDescriptorSet)(uintptr_t)1;
    D.last_set_batch = 7;
    for (int i = 0; i < 6; i++) D.ph_view[i] = (VkImageView)(uintptr_t)1;
    tex_init();
    for (u32 i = 0; i < NTEX; i++) make_tex(i);
    for (int k = 0; k < NMAT; k++) {
        g_ps[k].images = g_res[k & ~1];  // two materials share a shader's list
        g_ps[k].nimages = 3 + (k / 2) % 3;
        for (int i = 0; i < 6; i++) {
            g_res[k][i] = (GcnResource){.type = 9, .binding = 16 + i};
            u32 t = rnd() % NTEX;
            for (u32 w = 0; w < 8; w++) g_data[k][i * 8 + w] = w < 6 ? desc(t, w) : 0;
        }
    }
    int hits = 0, last = -1, targets = 0;
    static u64 want_draw[NTEX];
    for (int step = 0; step < 200000; step++) {
        D.draws++;
        D.now += rnd() % 40000;
        switch (rnd() % 1500) {
        case 0: tex_note_write((u64)desc(rnd() % NTEX, 0) << 8, 4096); break;  // must be read again: not to be skipped over
        case 1: D.flushes++; D.last_set_batch = D.flushes; break;
        case 2: D.now += 300000000; break;
        case 3: if (targets < 6) {  // something is drawn where a texture was
                Target* t = &D.tg[D.ntg++];
                same_end();  // as get_target does
                *t = (Target){.addr = (u64)desc((u32)targets++, 0) << 8, .kw = 64, .kh = 64, .w = 64, .h = 64, .layers = 1, .view = (VkImageView)(uintptr_t)(9000 + targets)};
                g_tg_key[t - D.tg] = (u32)(t->addr >> 8);
                u32 b = tg_bloom_bit(t->addr); g_tg_bloom[b >> 6] |= 1ull << (b & 63);
            }
            break;
        }
        int mat = rnd() % 4 && last >= 0 ? last : (int)(rnd() % NMAT);
        last = mat;
        u32 words = (u32)g_ps[mat].nimages * 8;
        VkImageView got[6];
        if (same_again(&g_vs, &g_ps[mat], g_data[mat], words)) {
            hits++;
            // the same as looked up now: every texture is there, needs no other look and has no target in its place
            for (int i = 0; i < g_ps[mat].nimages; i++) {
                Tex* x = tex_at((g_data[mat][i * 8] - 0x1000) / 0x100);
                assert(x && !x->dirty && D.now - x->checked < TEX_CHECK_NS && x->use_batch == D.flushes + 1);
                assert(!find_target(x->addr));
                want_draw[x - g_tex] = D.draws;
            }
        } else {
            for (int i = 0; i < NTEX; i++) {  // a skipped lookup must have left its mark by the time anything else looks
                if (!i) same_begin();
                assert(g_tex[i].use_draw >= want_draw[i]);
            }
            int plain = 1;
            for (int i = 0; i < g_ps[mat].nimages; i++) {
                got[i] = plain_view(mat, i);
                plain = plain && same_image(&g_data[mat][i * 8]);
                Tex* x = tex_at((g_data[mat][i * 8] - 0x1000) / 0x100);
                if (g_same.got) assert(got[i] == x->view);
                else {  // the slow way (reading it again) is not made up here: it is good again afterwards
                    x->checked = D.now; x->dirty = 0; x->wr_tl = 0;
                }
            }
            if (plain) same_note(&g_vs, &g_ps[mat], g_data[mat], words);
        }
    }
    same_end();
    printf("same_again: %d of 200000 draws\n", hits);
    assert(hits > 50000);
    atomic_store(&d1_ab_off, D1_AB_SAME);
    same_begin();
    same_note(&g_vs, &g_ps[0], g_data[0], 24);
    assert(!same_again(&g_vs, &g_ps[0], g_data[0], 24));
    atomic_store(&d1_ab_off, 0);
}

int main(void) {
    vkGetImageMemoryRequirements = requirements; vkAllocateMemory = allocate; vkBindImageMemory = bind_memory;
    vkDestroyImage = destroy_image; vkDestroyImageView = destroy_view; vkFreeMemory = free_memory;
    kept_memory();
    same_bindings();
    puts("draw_shortcuts_test: ok");
    return 0;
}

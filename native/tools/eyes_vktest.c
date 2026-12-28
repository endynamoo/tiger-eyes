// SPDX-License-Identifier: GPL-2.0-or-later
// Both eyes from one drawn frame (D1_VR=3), on a real Vulkan device but without the game, a window or a headset: a made-up
// frame goes through the renderer as the game's do (render.c, both threads of draw.c), with hand-assembled shaders and a
// made-up headset (d1vr.c). Every pixel of both pictures is compared with a ray from that eye, worked out here from the
// headset's pose alone.
//   eyes_vktest          the check
//   eyes_vktest one      the same frame without VR: one picture, from the game's own camera, and nothing made twice
//   eyes_vktest bench    what recording a draw costs: one picture, both eyes at once, and the same commands a second time
// It says why and ends well where there is no device that can do it.
#define weak  // the functions draw.c can do without are defined here, in the same file, which a weak one cannot be on Windows
#include "../src/draw.c"
#undef weak
#undef NDEBUG
#include <assert.h>
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define X(n) PFN_##n n;
FUNCS(X)
#undef X

// ---- what the rest of d1native gives the renderer
enum { W = 320, H = 200, SHADOW = 256, PAGE = 0x4000 };
#define GUEST 0x200000000ull
#define GUEST_SIZE (4ull << 20)
const char* g_userdir = ".";
static int g_loud;
void d1_log(const char* fmt, ...) {
    if (!g_loud && !strstr(fmt, "fail")) return;
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
}
static struct {
    VkInstance inst; VkPhysicalDevice pd; VkDevice dev; VkQueue q;
    VkPhysicalDeviceMemoryProperties mp;
    pthread_mutex_t lock;
    VkBuffer guest; u8* guest_map; u64 guest_dev;
    VkBuffer table; u64* table_map; u64 table_dev;
    u64 zero_dev;
    int bounds;
} T = {.lock = PTHREAD_MUTEX_INITIALIZER};
VkDevice d1vk_device(void) { return T.dev; }
VkPhysicalDevice d1vk_physical(void) { return T.pd; }
VkQueue d1vk_queue(void) { return T.q; }
u32 d1vk_queue_family(void) { return 0; }
pthread_mutex_t* d1vk_lock(void) { return &T.lock; }
u32 d1vk_find_mem(u32 bits, VkMemoryPropertyFlags want) {
    for (u32 i = 0; i < T.mp.memoryTypeCount; i++)
        if ((bits >> i & 1) && (T.mp.memoryTypes[i].propertyFlags & want) == want) return i;
    return ~0u;
}
u32 d1vk_find_window(u32 bits) { (void)bits; return ~0u; }
u64 d1vk_mem_table(void) { return T.table_dev; }
u64 d1vk_zero_page(void) { return T.zero_dev; }
int d1vk_has_timeline(void) { return 1; }
int d1vk_depth_bounds(void) { return T.bounds; }
int d1vk_multiview(void) { return 1; }
int d1vk_extra_ok(void) { return 1; }
void d1vk_set_extra_map(u64 va, u64 len, u64 dev) {
    for (u64 p = va / PAGE; p < (va + len) / PAGE; p++) T.table_map[p] = dev - va;
}
int d1_mem_valid(u64 a, u64 n) { return a >= GUEST && a + n <= GUEST + GUEST_SIZE; }
int d1_render_width(void) { return W; }
int d1_render_height(void) { return H; }
int d1_vk_enabled(void) { return 1; }
#define NONE(type, name, ...) type name(__VA_ARGS__) { return (type)0; }
#define NOTHING(name, ...) void name(__VA_ARGS__) {}
#pragma GCC diagnostic ignored "-Wunused-parameter"
NONE(int, d1vk_cache_control, void) NONE(int, d1vk_depth_copy, void) NONE(int, d1vk_bias_clamp, void) NONE(int, d1vk_min_lod, void)
NONE(int, d1vk_dual_src_blend, void) NONE(int, d1vk_vs_features, void) NONE(int, d1vk_storage_write, void) NONE(int, d1vk_feedback_loop, void)
NONE(int, d1vk_mirrored, u64 a) NONE(u64, d1vk_mirror_size, void) NONE(int, d1vk_mirror_index, u64 a, u64 n, VkBuffer* b, u64* o)
NONE(VkCommandBuffer, d1vk_mirror_record, u32 slot) NONE(int, d1vk_geo_index_again, u64 a, u64 n, VkBuffer* b, u64* o)
NONE(u32, d1vk_geo_record, VkCommandBuffer cb, u64 tl) NONE(u64, d1_gpu_pages_gen, void) NONE(u64, d1_ftl_now, void)
NONE(int, d1_prompts_button, int i) NONE(int, d1_prompts_classify, const u8* p, int n) NONE(u64, d1_tsc_freq, void) NONE(u64, d1_ws_now, void)
NONE(int, d1_video_display_index, u64 a)
NOTHING(d1vk_geo_index, u64 a, u64 n, VkBuffer* b, u64* o) NOTHING(d1vk_geo_init, int t) NOTHING(d1vk_geo_stats, double s)
NOTHING(d1vk_geo_submit, u64 a, u64 b) NOTHING(d1vk_geo_use, u64 a, u64 n) NOTHING(d1vk_sync_memory, void) NOTHING(d1_geo_drop, u64 a, u64 n)
NOTHING(d1_prompts_button_draw, int i, u8* p, int n) NOTHING(d1_ftl_gpu_time, u64 a, u64 b) NOTHING(d1_ftl_qsubmit, u64 a)
NOTHING(d1_ws_add, const char* w, u64 a, u64 t) NOTHING(d1_gpu_frame_stats, void) NOTHING(d1_kernel_wait_stats, void) NOTHING(d1_vk_stats, void)
int d1_vk_guest_dev(u64 a, u64 n, u64* dev) { return -1; }
static int g_copies;  // the guest's memory can be written by the GPU (layers)
int d1_vk_guest_buffer(u64 a, u64 n, VkBuffer* b, u64* off) {
    if (!g_copies || a < GUEST || a + n > GUEST + GUEST_SIZE) return -1;
    *b = T.guest;
    *off = a - GUEST;
    return 0;
}
NONE(int, d1_capture_active, void)
void d1_gpu_gone(const char* what, int r) { printf("FAIL: %s: %d\n", what, r); exit(1); }
void d1_render_draw(const u32* ctx, const u32* sh, const u32* uc, const void* di);

// ---- a tiny GCN assembler (as in xlate_vktest.c)
static u32* g_pc;
#define I(x) (*g_pc++ = (u32)(x))
static void SMRD(int op, int sd, int sbase, int off) { I(0xC0000000u | op << 22 | sd << 15 | (sbase / 2) << 9 | 1 << 8 | off); }
static void SOPP(int op, int simm) { I(0xBF800000u | op << 16 | (simm & 0xffff)); }
static void VOP1(int op, int vd, int s0) { I(0x7E000000u | vd << 17 | op << 9 | s0); }
static void VOP2(int op, int vd, int s0, int v1) { I((u32)op << 25 | vd << 17 | v1 << 9 | s0); }
static void VOP3(int op, int vd, int s0, int s1, int s2) { I(0xD0000000u | op << 17 | vd); I(s0 | s1 << 9 | s2 << 18); }
static void VINTRP(int op, int vd, int attr, int chan, int vs) { I(0xC8000000u | vd << 18 | op << 16 | attr << 10 | chan << 8 | vs); }
static void MIMG(int op, int dmask, int vd, int va, int srsrc, int ssamp) { I(0xF0000000u | op << 18 | dmask << 8); I(va | vd << 8 | (srsrc / 4) << 16 | (u32)(ssamp / 4) << 21); }
static void EXP(int tgt, int done, int v0, int v1, int v2, int v3) { I(0xF8000000u | 1 << 12 | done << 11 | tgt << 4 | 15); I((u32)v0 | v1 << 8 | v2 << 16 | (u32)v3 << 24); }
enum { VG = 256, K0 = 128, K1 = 129, F1 = 242, FM1 = 243, F4 = 246, MOV = 1, F2I = 8, U2F = 6, RCP = 42, RSQ = 46, ADD = 3, SUB = 4, MUL = 8, MAC = 31 };

enum { VS_GEO, VS_FULL, PS_COLOUR, PS_LIGHT, PS_SHINE, PS_FACE, PS_COPY, PS_SAMPLE, PS_GLASS, PS_NOTHING, NSH };
static u64 g_sh[NSH];
static u64 g_at = GUEST;
static void* guest(u64 n, u64* a) {
    g_at = (g_at + 255) & ~255ull;
    *a = g_at;
    g_at += n;
    assert(g_at <= GUEST + GUEST_SIZE);
    return (void*)(uintptr_t)*a;
}
static void mac_rows(int first) {  // v8..v11 = v4 row0 + v5 row1 + v6 row2 + row3, rows from s[first]
    for (int i = 0; i < 4; i++) {
        VOP1(MOV, 8 + i, first + 12 + i);
        for (int k = 0; k < 3; k++) VOP2(MAC, 8 + i, first + 4 * k + i, 4 + k);
    }
}
static void shaders(void) {
    for (int s = 0; s < NSH; s++) {
        g_pc = guest(1024, &g_sh[s]);
        switch (s) {
        case VS_GEO:  // s[0:3] a view's constants, or any others that begin with a matrix to the picture; s[4:7] places
            SMRD(12, 16, 0, 0);
            I(0xE0000000u | 3u << 18 | 1 << 13); I(0 | 4 << 8 | 1 << 16 | 128u << 24);  // buffer_load_format_xyzw v[4:7], v0, s[4:7] idxen
            SOPP(12, 0);
            mac_rows(16);
            EXP(12, 1, 8, 9, 10, 11);
            EXP(32, 0, 4, 5, 6, 7);
            break;
        case VS_FULL:
            VOP2(27, 1, K1, 0); VOP2(22, 2, K1, 0);  // v1 = v0 & 1, v2 = v0 >> 1
            VOP1(U2F, 1, VG + 1); VOP1(U2F, 2, VG + 2);
            VOP3(321, 1, VG + 1, F4, FM1); VOP3(321, 2, VG + 2, F4, FM1);
            VOP1(MOV, 3, K0); VOP1(MOV, 4, F1);
            EXP(12, 1, 1, 2, 3, 4);
            EXP(32, 0, 1, 2, 3, 4);
            break;
        case PS_COLOUR:
            for (int i = 0; i < 4; i++) { VINTRP(0, 4 + i, 0, i, 0); VINTRP(1, 4 + i, 0, i, 1); }
            EXP(0, 1, 4, 5, 6, 7);
            break;
        case PS_LIGHT:  // s[0:7] depth, s[8:11] constants: rows 3..6 lead from a pixel and its depth to a place
        case PS_SHINE:  // the same, and what a light does with it
            VOP1(F2I, 12, VG + 2); VOP1(F2I, 13, VG + 3); VOP1(MOV, 14, K0);
            MIMG(1, 1, 6, 12, 0, 0);  // image_load_mip v6
            SMRD(12, 16, 8, 12);
            SOPP(12, 0);
            VOP1(MOV, 4, VG + 2); VOP1(MOV, 5, VG + 3);
            mac_rows(16);
            VOP1(RCP, 12, VG + 11);
            for (int i = 8; i < 11; i++) VOP2(MUL, i, VG + 12, i);
            if (s == PS_LIGHT) { EXP(0, 1, 8, 9, 10, 6); break; }
            SMRD(12, 32, 8, 28); SMRD(11, 48, 8, 44);  // rows 7..12
            SOPP(12, 0);
            VOP2(SUB, 4, 32, 8);  // from a light at row 7
            VOP1(MOV, 5, 39);     // over a plane, row 8, and across a shadow map, rows 9..12
            for (int k = 0; k < 3; k++) { VOP2(MAC, 5, 36 + k, 8 + k); VOP2(MAC, 5, 40 + 4 * k, 8 + k); }
            VOP2(ADD, 5, 52, 5);
            VOP2(MUL, 11, VG + 8, 8); VOP2(MAC, 11, VG + 9, 9); VOP2(MAC, 11, VG + 10, 10);  // and which way it is looked at
            VOP1(RSQ, 11, VG + 11);
            VOP2(MUL, 6, VG + 8, 11); VOP2(MUL, 7, VG + 9, 11);
            EXP(0, 1, 4, 5, 6, 7);
            break;
        case PS_FACE:  // s[0:3] the view's constants: from a place to the camera
            for (int i = 0; i < 4; i++) { VINTRP(0, 4 + i, 0, i, 0); VINTRP(1, 4 + i, 0, i, 1); }
            SMRD(10, 16, 0, 28);
            SOPP(12, 0);
            for (int i = 0; i < 4; i++) VOP2(SUB, 4 + i, 16 + i, 4 + i);
            EXP(0, 1, 4, 5, 6, 7);
            break;
        case PS_COPY:
            VOP1(F2I, 12, VG + 2); VOP1(F2I, 13, VG + 3); VOP1(MOV, 14, K0);
            MIMG(1, 15, 4, 12, 0, 0);
            EXP(0, 1, 4, 5, 6, 7);
            break;
        case PS_SAMPLE:  // s[8:11] sampler, s[12:13] 1 / size
            VOP2(MUL, 12, 12, 2); VOP2(MUL, 13, 13, 3);
            MIMG(32, 15, 4, 12, 0, 8);
            EXP(0, 1, 4, 5, 6, 7);
            break;
        case PS_GLASS: case PS_NOTHING: {  // half red and all green, half see-through; and nothing at all
            static const int glass[4] = {240, F1, K0, 240};
            for (int i = 0; i < 4; i++) VOP1(MOV, 4 + i, s == PS_GLASS ? glass[i] : K0);
            EXP(0, 1, 4, 5, 6, 7);
            break;
        }
        }
        SOPP(1, 0);
    }
}

// ---- the made-up command processor: registers, and the two threads
static u32 g_ctx[0x400], g_rctx[0x400], g_shr[0x400], g_uc[0x400];
static DrawQ g_q;
static u64 g_ran;
static void run(u32 kind, void* body) {
    switch (kind) {
    case DM_DRAW: d1_draw_run(g_rctx, body); g_ran++; break;
    case DM_CTX: { const u32* m = body; memcpy(g_rctx + m[0], m + 2, m[1] * 4); break; }
    case DM_FLUSH: d1_draw_flush_why(*(int*)body); break;
    case DM_REGION: d1_draw_region(*(u32*)body); break;
    case DM_DMA: { const u64* m = body; assert(d1_draw_dma(m[0], m[1], m[2], 0, 0)); break; }
    }
}
static void setf(u32* r, float v) { memcpy(r, &v, 4); }
static void vsharp(u32* v, u64 a, u32 rows) {
    v[0] = (u32)a; v[1] = (u32)(a >> 32) | 16u << 16; v[2] = rows;
    v[3] = 4u | 5u << 3 | 6u << 6 | 7u << 9 | 7u << 12 | 14u << 15;  // x y z w, 32-bit floats
}
typedef struct { u64 a; u32 w, h; int depth; } Surf;
static Surf surf(u32 w, u32 h, int depth) {
    Surf s = {0, w, h, depth};
    g_at = (g_at + 0xffff) & ~0xffffull;
    s.a = g_at;
    g_at += 0x10000;  // only its address is used
    return s;
}
static void tsharp(u32* t, Surf s) {
    memset(t, 0, 32);
    t[0] = (u32)(s.a >> 8);
    t[1] = (u32)(s.a >> 40) | (s.depth ? 4u : 14u) << 20 | 7u << 26;
    t[2] = (s.w - 1) | (s.h - 1) << 14;
    t[3] = 0xfac | 14u << 20 | 9u << 28;
    t[4] = (s.w - 1) << 13;
}
static void into(const Surf* colour, const Surf* depth) {
    const Surf* s = colour ? colour : depth;
    memset(g_ctx, 0, sizeof g_ctx);
    g_ctx[0x00D] = g_ctx[0x091] = s->w | s->h << 16;
    g_ctx[0x206] = 0x3f;
    setf(&g_ctx[0x10F], s->w / 2.0f); setf(&g_ctx[0x110], s->w / 2.0f);
    setf(&g_ctx[0x111], s->h / -2.0f); setf(&g_ctx[0x112], s->h / 2.0f);
    setf(&g_ctx[0x113], 1);
    g_ctx[0x1B3] = g_ctx[0x1B4] = 0x302;
    g_ctx[0x202] = 1 << 4;
    if (colour) {
        g_ctx[0x08E] = 0xf;
        g_ctx[0x318] = (u32)(colour->a >> 8);
        g_ctx[0x319] = colour->w / 8 - 1;
        g_ctx[0x31A] = colour->w * colour->h / 64 - 1;
        g_ctx[0x31C] = 14 << 2 | 7 << 8;
        g_ctx[0x31D] = 14;
        g_ctx[0x1C5] = 9;
    }
    if (depth) {
        g_ctx[0x010] = 3;
        g_ctx[0x012] = g_ctx[0x014] = (u32)(depth->a >> 8);
        g_ctx[0x016] = (depth->w / 8 - 1) | (depth->h / 8 - 1) << 11;
        g_ctx[0x200] = 2 | 4 | 6 << 4;  // test and write, nearer is greater
    }
}
static u64 g_sent;
static void draw(int vs, int ps, u32 count) {
    g_shr[0x48] = (u32)(g_sh[vs] >> 8); g_shr[0x49] = (u32)(g_sh[vs] >> 40);
    g_shr[0x08] = ps < 0 ? 0 : (u32)(g_sh[ps] >> 8); g_shr[0x09] = ps < 0 ? 0 : (u32)(g_sh[ps] >> 40);
    g_uc[0x242] = 4;
    u32* m = dq_put(d1_split, DM_CTX, 8 + sizeof g_ctx);
    m[0] = 0; m[1] = 0x400;
    memcpy(m + 2, g_ctx, sizeof g_ctx);
    DrawInfo di = {.count = count, .instances = 1};
    d1_render_draw(g_ctx, g_shr, g_uc, &di);
    g_sent++;
}

// ---- the device
static VkBuffer buffer(u64 size, VkBufferUsageFlags use, void** map, u64* dev) {
    VkBuffer b;
    VkDeviceMemory m;
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, size, use | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, VK_SHARING_MODE_EXCLUSIVE};
    assert(!vkCreateBuffer(T.dev, &bi, NULL, &b));
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(T.dev, b, &mr);
    VkMemoryAllocateFlagsInfo f = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, NULL, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0};
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &f, mr.size,
                               d1vk_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    assert(!vkAllocateMemory(T.dev, &ai, NULL, &m) && !vkBindBufferMemory(T.dev, b, m, 0) && !vkMapMemory(T.dev, m, 0, VK_WHOLE_SIZE, 0, map));
    VkBufferDeviceAddressInfo da = {VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b};
    if (dev) *dev = vkGetBufferDeviceAddress(T.dev, &da);
    return b;
}
static const char* device(void) {
#ifdef _WIN32
    void* lib = dlopen("vulkan-1.dll", RTLD_NOW);
#else
    void* lib = dlopen("libvulkan.so.1", RTLD_NOW);
#endif
    PFN_vkGetInstanceProcAddr gipa = lib ? (PFN_vkGetInstanceProcAddr)(void*)dlsym(lib, "vkGetInstanceProcAddr") : NULL;
    if (!gipa) return "no Vulkan loader";
    vkCreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3};
    VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
    if (!vkCreateInstance || vkCreateInstance(&ici, NULL, &T.inst)) return "no Vulkan instance";
#define X(n) n = (PFN_##n)gipa(T.inst, #n);
    FUNCS(X)
#undef X
    u32 n = 8;
    VkPhysicalDevice pds[8];
    vkEnumeratePhysicalDevices(T.inst, &n, pds);
    for (u32 i = 0; i < n && !T.pd; i++) {
        VkPhysicalDeviceVulkan13Features f13 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceVulkan12Features f12 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13};
        VkPhysicalDeviceVulkan11Features f11 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &f12};
        VkPhysicalDeviceFeatures2 f = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f11};
        VkPhysicalDeviceProperties pp;
        vkGetPhysicalDeviceProperties(pds[i], &pp);
        if (pp.apiVersion < VK_API_VERSION_1_3 || pp.limits.maxPushConstantsSize < GCN_PUSH_SIZE) continue;
        vkGetPhysicalDeviceFeatures2(pds[i], &f);
        if (!f11.multiview || !f11.multiviewGeometryShader || !f12.bufferDeviceAddress || !f12.timelineSemaphore || !f13.dynamicRendering ||
            !f.features.shaderInt64 || !f.features.geometryShader) continue;
        T.pd = pds[i];
        printf("on %s\n", pp.deviceName);
        T.bounds = f.features.depthBounds;
    }
    if (!T.pd) return "no device with multiview";
    vkGetPhysicalDeviceMemoryProperties(T.pd, &T.mp);
    VkPhysicalDeviceVulkan13Features e13 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .dynamicRendering = 1};
    VkPhysicalDeviceVulkan12Features e12 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &e13, .bufferDeviceAddress = 1, .timelineSemaphore = 1};
    VkPhysicalDeviceVulkan11Features e11 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &e12, .multiview = 1, .multiviewGeometryShader = 1};
    VkPhysicalDeviceFeatures2 e = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &e11,
                                   .features = {.shaderInt64 = 1, .geometryShader = 1, .shaderImageGatherExtended = 1, .depthBounds = T.bounds}};
    float prio = 1;
    VkDeviceQueueCreateInfo qi = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, 0, 1, &prio};
    VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &e, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi};
    if (vkCreateDevice(T.pd, &dci, NULL, &T.dev)) return "no device";
    vkGetDeviceQueue(T.dev, 0, 0, &T.q);
    void* zero;
    buffer(PAGE, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &zero, &T.zero_dev);
    memset(zero, 0, PAGE);
    T.table = buffer((u64)GCN_MEM_PAGES * 8, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, (void**)&T.table_map, &T.table_dev);
    for (u64 p = 0; p < GCN_MEM_PAGES; p++) T.table_map[p] = T.zero_dev - p * PAGE;
    T.guest = buffer(GUEST_SIZE, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, (void**)&T.guest_map, &T.guest_dev);
    d1vk_set_extra_map(GUEST, GUEST_SIZE, T.guest_dev);
#ifdef _WIN32
    if (VirtualAlloc((void*)(uintptr_t)GUEST, GUEST_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) != (void*)(uintptr_t)GUEST) return "its addresses are taken";
#else
    if (mmap((void*)(uintptr_t)GUEST, GUEST_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void*)(uintptr_t)GUEST) return "its addresses are taken";
#endif
    return NULL;
}
// The target at s as the renderer has it, and layer l of it
static const Target* target(Surf s) {
    const Target* t = find_target(s.a);
    assert(t && t->w == s.w && t->h == s.h);
    return t;
}
static float (*picture(Surf s, u32 layer))[4] {
    const Target* t = target(s);
    void* map;
    VkBuffer b = buffer((u64)s.w * s.h * 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT, &map, NULL);
    VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, 0};
    VkCommandPool pool;
    VkCommandBuffer cb;
    VkFence f;
    VkFenceCreateInfo fi = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    assert(!vkCreateCommandPool(T.dev, &pi, NULL, &pool) && !vkCreateFence(T.dev, &fi, NULL, &f));
    VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    assert(!vkAllocateCommandBuffers(T.dev, &ai, &cb));
    VkCommandBufferBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    vkBeginCommandBuffer(cb, &bi);
    VkBufferImageCopy c = {0, 0, 0, {t->depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, 0, layer, 1}, {0, 0, 0}, {s.w, s.h, 1}};
    vkCmdCopyImageToBuffer(cb, t->img, VK_IMAGE_LAYOUT_GENERAL, b, 1, &c);
    vkEndCommandBuffer(cb);
    VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb};
    assert(!vkQueueSubmit(T.q, 1, &si, f) && !vkWaitForFences(T.dev, 1, &f, 1, UINT64_MAX));
    return map;
}

// ---- the made-up headset and camera
static D1VrHead g_head;
static int g_one;  // no VR: the only eye is the game's camera
static int headset_eyes(D1VrHead* out) { *out = g_head; return 1; }
static void env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}
static void qturn(const float q[4], const double v[3], double o[3]) {
    double t[3] = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0])};
    o[0] = v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1];
    o[1] = v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2];
    o[2] = v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0];
}
static void game_axes(const double v[3], double yaw, double o[3]) {  // the room's axes to the game's, for a body turned by yaw
    double x = -v[2], y = -v[0];
    o[0] = x * cos(yaw) - y * sin(yaw);
    o[1] = x * sin(yaw) + y * cos(yaw);
    o[2] = v[1];
}
static void qmul(const float a[4], const float b[4], float o[4]) {
    float r[4] = {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                  a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    memcpy(o, r, sizeof r);
}
typedef struct { double at[3]; double yaw; D1VrCam cam; float m[16]; u32 tag; float tan[2][4]; } Eyes;
static EyeM4 mat(const double r[4][4]) { EyeM4 m; memcpy(m.m, r, sizeof m.m); return m; }
static EyeM4 rigid_inverse(EyeM4 a) {
    EyeM4 b = {{{0}}};
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) b.m[i][j] = a.m[j][i];
    for (int j = 0; j < 3; j++) for (int k = 0; k < 3; k++) b.m[3][j] -= a.m[3][k] * b.m[k][j];
    b.m[3][3] = 1;
    return b;
}
static void put(float (*r)[4], EyeM4 m) { for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r[i][j] = (float)m.m[i][j]; }

// One frame's camera through the camera code, as d1interp.c drives it
static Eyes camera(void) {
    Eyes e = {.yaw = 0.8};
    float qy[4] = {0, sinf(0.15f), 0, cosf(0.15f)}, qp[4] = {sinf(-0.05f), 0, 0, cosf(-0.05f)}, qr[4] = {0, 0, sinf(0.1f), cosf(0.1f)}, q[4];
    qmul(qy, qp, q);
    qmul(q, qr, q);
    for (int i = 0; i < 2; i++) {
        double side[3] = {i ? 0.032 : -0.032, 0, 0}, o[3];
        qturn(q, side, o);
        for (int k = 0; k < 3; k++) g_head.eye[i].pos[k] = (float)o[k];
        memcpy(g_head.eye[i].q, q, sizeof q);
        float t[4] = {i ? -0.839f : -1.376f, i ? 1.376f : 0.839f, 0.966f, -1.28f};
        memcpy(g_head.tan[i], t, sizeof t);
    }
    D1VrCam game = {{120, -340, 25}, {(float)cos(e.yaw), (float)sin(e.yaw), 0}, {0, 0, 1}, 1.2f, 1.0f}, aim;
    for (int i = 0; i < 3; i++) e.at[i] = game.pos[i];
    for (int f = 0; f < 3; f++) {  // the projection is learnt from the first one, and the second says where the head starts:
        static const float moved[3] = {0.05f, 0.02f, -0.03f};
        for (int i = 0; f == 2 && i < 2; i++) for (int k = 0; k < 3; k++) g_head.eye[i].pos[k] += moved[k];
        float shift[3];
        e.cam = game;
        e.tag = d1_vr_view(&e.cam, 0, 0, 1, &aim, shift);
        memset(e.m, 0, sizeof e.m);
        e.m[0] = 1 / tanf(e.cam.fov / 2);
        e.m[5] = e.m[0] * 16 / 9;
        const double n = 0.05, fa = 4000;
        e.m[10] = (float)(fa / (n - fa)); e.m[11] = -1; e.m[14] = (float)(n * fa / (n - fa));
        if (e.tag) {
            assert(d1_vr_frustum(e.tag, e.m, 0));
            assert(shift[0] == 0 && shift[1] == 0 && shift[2] == 0);
        }
        d1_vr_projection(e.tag, e.cam.fov, e.m);
    }
    if (g_one) {
        assert(!e.tag && !memcmp(&e.cam, &game, sizeof game));
        return e;
    }
    D1VrPose p[2];
    u64 ns;
    assert(e.tag && d1_vr_drawn(d1_vr_pair(e.tag), p, e.tan, &ns));
    return e;
}
static void eye_ray(const Eyes* e, int eye, double px, double py, double from[3], double dir[3]) {
    if (g_one) {
        const float *f = e->cam.fwd, *u = e->cam.up;
        double right[3] = {f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0]};
        for (int i = 0; i < 3; i++) {
            from[i] = e->cam.pos[i];
            dir[i] = f[i] + right[i] * (2 * px / W - 1) / e->m[0] + u[i] * (1 - 2 * py / H) / e->m[5];
        }
        return;
    }
    const float* t = e->tan[eye];
    double pos[3] = {g_head.eye[eye].pos[0], g_head.eye[eye].pos[1], g_head.eye[eye].pos[2]};
    double d[3] = {t[0] + (t[1] - t[0]) * px / W, t[2] + (t[3] - t[2]) * py / H, -1}, r[3];
    qturn(g_head.eye[eye].q, d, r);
    game_axes(r, e->yaw, dir);
    game_axes(pos, e->yaw, r);
    for (int i = 0; i < 3; i++) from[i] = e->at[i] + r[i];
}
// Where the ray meets triangle p (in units of dir), or 0; *edge: how near to its edge, 0..1/3
static double meet(const double o[3], const double d[3], const double p[3][3], double* edge) {
    double a[3], b[3], s[3], h[3], q[3];
    for (int i = 0; i < 3; i++) { a[i] = p[1][i] - p[0][i]; b[i] = p[2][i] - p[0][i]; s[i] = o[i] - p[0][i]; }
#define CROSS(o, u, v) (o[0] = u[1] * v[2] - u[2] * v[1], o[1] = u[2] * v[0] - u[0] * v[2], o[2] = u[0] * v[1] - u[1] * v[0])
#define DOT(u, v) (u[0] * v[0] + u[1] * v[1] + u[2] * v[2])
    CROSS(h, d, b);
    double det = DOT(a, h);
    if (fabs(det) < 1e-12) return 0;
    double u = DOT(s, h) / det;
    CROSS(q, s, a);
    double v = DOT(d, q) / det, t = DOT(b, q) / det;
    *edge = fmin(fmin(u, v), 1 - u - v);
    return t > 0 ? t : 0;
}

enum { NTRI = 5 };
static double g_tri[NTRI][3][3];
static u64 g_places;
// Some triangles in front of the player, near and far, one of them just beside where the other eye looks past it
static void world(const Eyes* e) {
    float (*v)[4] = guest(NTRI * 3 * 16, &g_places);
    static const double spec[NTRI][4] = {{0.6, -0.1, 0.05, 0.25}, {1.5, 0.5, -0.2, 0.5}, {4, -1.5, 0.6, 1.4}, {12, 2, 1, 6}, {90, 0, 0, 260}};  // ahead, right, up, size
    for (int t = 0; t < NTRI; t++)
        for (int k = 0; k < 3; k++) {
            double a = 2.1 * k + t, room[3] = {spec[t][1] + spec[t][3] * cos(a), spec[t][2] + spec[t][3] * sin(a), -spec[t][0] - 0.2 * spec[t][3] * k}, r[3], g[3];
            qturn(g_head.eye[0].q, room, r);
            game_axes(r, e->yaw, g);
            for (int i = 0; i < 3; i++) { v[t * 3 + k][i] = (float)(e->at[i] + g[i]); g_tri[t][k][i] = v[t * 3 + k][i]; }
            v[t * 3 + k][3] = 1;
        }
}

// The next frame's camera, by a head that all but holds still: a headset's poses differ in their last digits all the same
static void next_camera(const Eyes* e, int n) {
    for (int i = 0; i < 2; i++)
        for (int k = 0; k < 3; k++) g_head.eye[i].pos[k] += (float)((n * 7 + i * 3 + k) % 5 - 2) * 3e-7f;
    D1VrCam c = {{(float)e->at[0], (float)e->at[1], (float)e->at[2]}, {(float)cos(e->yaw), (float)sin(e->yaw), 0}, {0, 0, 1}, 1.2f, 1.0f}, aim;
    float shift[3], m[16] = {0};
    u32 tag = d1_vr_view(&c, 0, 0, 1, &aim, shift);
    m[0] = 1 / tanf(c.fov / 2);
    m[5] = m[0] * 16 / 9;
    m[10] = e->m[10]; m[11] = -1; m[14] = e->m[14];
    assert(tag && d1_vr_frustum(tag, m, 0));
    d1_vr_projection(tag, c.fov, m);
}

static void submit(void) {  // everything drawn so far, and the GPU done with it
    memcpy(T.guest_map, (void*)(uintptr_t)GUEST, GUEST_SIZE);
    dq_drain(d1_split);
    d1_draw_flush();
}

static int check(void) {
    Eyes e = camera();
    world(&e);
    // the game's constants: world to picture (its depth turned round, as the game's are), and the camera's place
    double right[3], c2w[4][4] = {{0}};
    const float *f = e.cam.fwd, *u = e.cam.up;
    CROSS(right, f, u);
    for (int i = 0; i < 3; i++) { c2w[0][i] = right[i]; c2w[1][i] = u[i]; c2w[2][i] = -f[i]; c2w[3][i] = e.cam.pos[i]; }
    c2w[3][3] = 1;
    double c = -1 - (double)e.m[10], d = -(double)e.m[14];
    EyeM4 cam = mat(c2w), view = rigid_inverse(cam), proj = {{{e.m[0], 0, 0, 0}, {0, e.m[5], 0, 0}, {e.m[8], e.m[9], c, -1}, {0, 0, d, 0}}}, vp = eye_mul(&view, &proj);
    u64 cb_view, cb_shadow, cb_light, cb_volume, volume;
    float (*r)[4] = guest(13 * 16, &cb_view);
    put(r, vp); put(r + 4, cam);
    r[12][0] = W; r[12][1] = H; r[12][2] = 1.0f / W; r[12][3] = 1.0f / H;
    // a shadow map's view: from above, without perspective
    r = guest(8 * 16, &cb_shadow);
    EyeM4 sun = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {e.at[0], e.at[1], e.at[2] + 50, 1}}}, sunv = rigid_inverse(sun);
    EyeM4 ortho = {{{0.05, 0, 0, 0}, {0, 0.05, 0, 0}, {0, 0, 0.004, 0}, {0, 0, 0.6, 1}}}, svp = eye_mul(&sunv, &ortho);
    put(r, svp); put(r + 4, sun);
    // a light's: from a pixel and its depth to a place in the world's axes from the camera, among other numbers
    r = guest(16 * 16, &cb_light);
    for (int i = 0; i < 16; i++) for (int j = 0; j < 4; j++) r[i][j] = 0.25f * (float)(i + j);
    double sx = proj.m[0][0], sy = proj.m[1][1];
    EyeM4 back = {{{1 / sx, 0, 0, 0}, {0, 1 / sy, 0, 0}, {0, 0, 0, 1 / d}, {0, 0, -1, c / d}}}, rel = cam;
    EyeM4 pix = {{{2.0 / W, 0, 0, 0}, {0, -2.0 / H, 0, 0}, {0, 0, 1, 0}, {-1, 1, 0, 1}}};
    rel.m[3][0] = rel.m[3][1] = rel.m[3][2] = 0;
    back = eye_mul(&back, &rel);
    back = eye_mul(&pix, &back);
    put(r + 3, back);
    // a light's volume: its own axes to the picture in one matrix, nothing else that says "view"
    r = guest(6 * 16, &cb_volume);
    EyeM4 vol = {{{0.4, 0, 0, 0}, {0, 0, 0.4, 0}, {0, -0.4, 0, 0}, {e.at[0] + 0.6 * f[0], e.at[1] + 0.6 * f[1], e.at[2] + 0.6 * f[2], 1}}}, volp = eye_mul(&vol, &vp);
    put(r, volp);
    float (*vv)[4] = guest(3 * 16, &volume);
    static const float vt[3][4] = {{-0.6f, -0.5f, 0.1f, 1}, {0.7f, -0.4f, 0, 1}, {0, 0.6f, -0.1f, 1}};
    memcpy(vv, vt, sizeof vt);
    double vworld[3][3];
    for (int k = 0; k < 3; k++) for (int i = 0; i < 3; i++) vworld[k][i] = vt[k][0] * vol.m[0][i] + vt[k][1] * vol.m[1][i] + vt[k][2] * vol.m[2][i] + vol.m[3][i];

    Surf shadow = surf(SHADOW, SHADOW, 1), colour = surf(W, H, 0), depth = surf(W, H, 1), light = surf(W, H, 0), shine = surf(W, H, 0), face = surf(W, H, 0), post = surf(W, H, 0), sum = surf(8, 8, 0), volt = surf(W, H, 0);
    u64 draws0 = D.draws, sent0 = g_sent, pairs0 = E.pairs;
    for (int frame = 0; frame < 3; frame++) {  // the first one makes the targets; the others must find them so
        // shadow map
        into(NULL, &shadow);
        g_ctx[0] = 1;
        draw(VS_FULL, -1, 3);
        g_ctx[0] = 0;
        vsharp(&g_shr[0x4C], cb_shadow, 8); vsharp(&g_shr[0x50], g_places, NTRI * 3);
        draw(VS_GEO, -1, NTRI * 3);
        // the world
        into(NULL, &depth);
        g_ctx[0] = 1;
        draw(VS_FULL, -1, 3);
        into(&colour, &depth);
        vsharp(&g_shr[0x4C], cb_view, 13); vsharp(&g_shr[0x50], g_places, NTRI * 3);
        draw(VS_GEO, PS_COLOUR, NTRI * 3);
        // a light over the whole picture, from the depth buffer
        into(&light, NULL);
        tsharp(&g_shr[0x0C], depth); vsharp(&g_shr[0x14], cb_light, 16);
        draw(VS_FULL, PS_LIGHT, 3);
        into(&shine, NULL);
        tsharp(&g_shr[0x0C], depth); vsharp(&g_shr[0x14], cb_light, 16);
        draw(VS_FULL, PS_SHINE, 3);
        into(&face, &depth);
        g_ctx[0x200] = 2 | 2 << 4;
        vsharp(&g_shr[0x4C], cb_view, 13); vsharp(&g_shr[0x50], g_places, NTRI * 3); vsharp(&g_shr[0x0C], cb_view, 13);
        draw(VS_GEO, PS_FACE, NTRI * 3);
        // a light's volume, cut to the rectangle the middle of the head sees it in
        into(&volt, NULL);
        double x0 = W, x1 = 0;
        for (int k = 0; k < 3; k++) {
            double p[4];
            for (int j = 0; j < 4; j++) p[j] = vt[k][0] * volp.m[0][j] + vt[k][1] * volp.m[1][j] + vt[k][2] * volp.m[2][j] + volp.m[3][j];
            double x = (p[0] / p[3] + 1) * W / 2;
            x0 = fmin(x0, x); x1 = fmax(x1, x);
        }
        g_ctx[0x090] = (u32)x0; g_ctx[0x091] = (u32)(x1 + 1) | H << 16;
        vsharp(&g_shr[0x4C], cb_volume, 6); vsharp(&g_shr[0x50], volume, 3);
        draw(VS_GEO, PS_COLOUR, 3);
        // a pass over the finished picture, and one that sums it up in a few pixels
        into(&post, NULL);
        tsharp(&g_shr[0x0C], light);
        draw(VS_FULL, PS_COPY, 3);
        into(&sum, NULL);
        tsharp(&g_shr[0x0C], post);
        g_shr[0x14] = 0x92; g_shr[0x15] = g_shr[0x16] = g_shr[0x17] = 0;
        setf(&g_shr[0x18], 1 / 8.0f); setf(&g_shr[0x19], 1 / 8.0f);
        draw(VS_FULL, PS_SAMPLE, 3);
        submit();
    }
    // one recorded draw for each of the game's, whatever number of pictures it makes
    if (D.skipped) printf("skipped: %s\n", D.skip_reason);
    assert(g_sent - sent0 == 3 * 10 && D.draws - draws0 == 3 * 10 && !D.skipped);
    // what the player sees is there for both eyes; the shadow map and the summary once
    u32 pics = g_one ? 1 : 2;
    assert(eye_layers(target(colour)) == pics && eye_layers(target(depth)) == pics && eye_layers(target(light)) == pics && eye_layers(target(post)) == pics && eye_layers(target(volt)) == pics);
    assert(eye_layers(target(shadow)) == 1 && eye_layers(target(sum)) == 1);
    if (g_one) assert(!D.eyes && !E.nview && !E.pairs && !E.views && !D.eye_draws && !D.eye_passes && !D.eye_made && VIEW_2D == VK_IMAGE_VIEW_TYPE_2D);
    else assert(E.nview == 1 && E.pairs > pairs0 && E.owns == 3 && E.moves && E.unlike == 3);
    r = (void*)(uintptr_t)cb_light;

    int bad = 0, seen = 0, vseen = 0, differ = 0;
    float (*left)[4] = picture(colour, 0), (*lsum)[4] = picture(sum, 0), (*lpost)[4] = picture(post, 0);
    for (int eye = 0; eye < (int)pics; eye++) {
        float (*pc)[4] = picture(colour, eye), (*pl)[4] = picture(light, eye), (*pp)[4] = picture(post, eye), (*pv)[4] = picture(volt, eye), (*ps)[4] = picture(shine, eye), (*pf)[4] = picture(face, eye);
        const float* pd = (const float*)picture(depth, eye);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                int i = y * W + x;
                double o[3], dir[3], best = 1e30, edge = 1, near_edge = 1;
                eye_ray(&e, eye, x + 0.5, y + 0.5, o, dir);
                for (int t = 0; t < NTRI; t++) {
                    double ed = -1, k = meet(o, dir, g_tri[t], &ed);
                    if (k > 0 && fabs(ed) < 0.02) near_edge = 0;  // the rasteriser's business
                    if (k > 0 && ed > 0 && k < best) { best = k; edge = ed; }
                }
                (void)edge;
                double ve = -1, vk = meet(o, dir, vworld, &ve);
                if (vk > 0 && ve > 0.02) {
                    double err = 0;
                    for (int j = 0; j < 3; j++) {
                        double at = pv[i][0] * vol.m[0][j] + pv[i][1] * vol.m[1][j] + pv[i][2] * vol.m[2][j] + vol.m[3][j];
                        err = fmax(err, fabs(at - (o[j] + vk * dir[j])));
                    }
                    vseen++;
                    if (err > 0.01 && bad++ < 8) printf("eye %d, %d %d: the volume is %g off\n", eye, x, y, err);
                }
                if (!near_edge) continue;
                if (best > 1e29) { if (pd[i] != 0 && bad++ < 8) printf("eye %d, %d %d: something where nothing is\n", eye, x, y); continue; }
                double err = 0, lerr = 0;
                for (int j = 0; j < 3; j++) {
                    double at = o[j] + best * dir[j];
                    err = fmax(err, fabs(pc[i][j] - at));
                    lerr = fmax(lerr, fabs(pl[i][j] - (at - e.cam.pos[j])));
                }
                // lit as this eye sees it: the light where it was, the way to the camera is the way to the eye
                double p[3], want[4], len = 0, serr = 0, ferr = 0;
                for (int j = 0; j < 3; j++) { p[j] = o[j] + best * dir[j] - e.cam.pos[j]; len += best * dir[j] * best * dir[j]; }
                want[0] = r[7][0] - p[0];
                want[1] = r[8][3] + r[12][0];
                for (int j = 0; j < 3; j++) want[1] += (r[8][j] + r[9 + j][0]) * p[j];
                want[2] = best * dir[0] / sqrt(len);
                want[3] = best * dir[1] / sqrt(len);
                for (int j = 0; j < 4; j++) serr = fmax(serr, fabs(ps[i][j] - want[j]) / (j < 2 ? (1e-3 + 2e-3 * best) * (j ? 30 : 2) : 2e-3));
                for (int j = 0; j < 3; j++) ferr = fmax(ferr, fabs(pf[i][j] + best * dir[j]));
                if ((serr > 1 || ferr > 2e-3 * best + 1e-3) && bad++ < 8)
                    printf("eye %d, %d %d at %.2f: lit wrongly: %g %g %g %g, not %g %g %g %g; the way to the eye is %g off\n", eye, x, y, best, ps[i][0], ps[i][1], ps[i][2], ps[i][3], want[0], want[1], want[2], want[3], ferr);
                seen++;
                if (eye && fabsf(pc[i][0] - left[i][0]) + fabsf(pc[i][1] - left[i][1]) > 1e-3f) differ++;
                double tol = 2e-3 * best + 1e-3;
                if ((err > tol || lerr > 2 * tol || memcmp(pp[i], pl[i], 16)) && bad++ < 8)
                    printf("eye %d, %d %d at %.2f: %g off, light %g off, after the pass over it %s\n", eye, x, y, best, err, lerr, memcmp(pp[i], pl[i], 16) ? "changed" : "the same");
            }
    }
    // the summary is the left eye's: nearest pixels of its picture
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            int sx1 = (int)((x + 0.5) / 8 * W), sy1 = (int)((y + 0.5) / 8 * H);
            if (memcmp(lsum[y * 8 + x], lpost[sy1 * W + sx1], 16) && bad++ < 8) printf("the summary at %d %d is not the left eye's\n", x, y);
        }
    printf("%d pixels of the world, %d of the light's volume compared; %d of the right eye's differ from the left's\n", seen, vseen, differ);
    if (g_one) assert(seen > W * H / 2 && vseen > 1000);
    else assert(seen > W * H && vseen > 2000 && differ > W * H / 8);
    printf(bad ? "FAIL: %d wrong\n" : g_one ? "PASS: without VR one picture, and nothing made twice\n" : "PASS: both eyes from one frame, each draw recorded once\n", bad);
    return bad != 0;
}

// The game draws the ground in layers: the first one with its depth, the next ones where the depth is EQUAL. Their
// constants are the same but come in different buffers, and the game is at work on the next frames meanwhile. Each layer has
// to land on the last bit where the first one did, or it is gone for that frame. copied: the upper layer's constants get into
// their buffer by a copy among the GPU's commands, and until that has run another view's are in it.
static int layers(int copied) {
    Eyes e = camera();
    world(&e);
    double right[3], c2w[4][4] = {{0}};
    const float *f = e.cam.fwd, *u = e.cam.up;
    CROSS(right, f, u);
    for (int i = 0; i < 3; i++) { c2w[0][i] = right[i]; c2w[1][i] = u[i]; c2w[2][i] = -f[i]; c2w[3][i] = e.cam.pos[i]; }
    c2w[3][3] = 1;
    EyeM4 cam = mat(c2w), view = rigid_inverse(cam), proj = {{{e.m[0], 0, 0, 0}, {0, e.m[5], 0, 0}, {0, 0, -1 - (double)e.m[10], -1}, {0, 0, -(double)e.m[14], 0}}}, vp = eye_mul(&view, &proj);
    Surf ground = surf(W, H, 0), depth = surf(W, H, 1), upper = surf(W, H, 0);
    int lost = 0, all = 0;
    for (int n = 0; n < 12; n++) {
        u64 cb[3];
        float (*r[3])[4];
        for (int i = 0; i < 3; i++) { r[i] = guest(13 * 16, &cb[i]); put(r[i], vp); put(r[i] + 4, cam); }
        if (copied) for (int k = 0; k < 4; k++) { r[1][3][k] += 0.7f * r[1][0][k]; r[1][7][k] += 0.7f * r[1][4][k]; }
        into(NULL, &depth);
        g_ctx[0] = 1;
        draw(VS_FULL, -1, 3);
        into(&upper, NULL);
        draw(VS_FULL, PS_COLOUR, 3);  // -1..1 everywhere
        into(&ground, &depth);
        vsharp(&g_shr[0x4C], cb[0], 13); vsharp(&g_shr[0x50], g_places, NTRI * 3);
        draw(VS_GEO, PS_COLOUR, NTRI * 3);
        dq_drain(d1_split);
        next_camera(&e, n);
        if (copied) {
            assert(d1_split_dma(cb[1], cb[2], 13 * 16));
            memcpy(dq_put(d1_split, DM_DMA, 24), (u64[3]){cb[1], cb[2], 13 * 16}, 24);
        }
        into(&upper, &depth);
        g_ctx[0x200] = 2 | 2 << 4;  // where the depth is EQUAL, and it stays
        vsharp(&g_shr[0x4C], cb[1], 13); vsharp(&g_shr[0x50], g_places, NTRI * 3);
        draw(VS_GEO, PS_COLOUR, NTRI * 3);
        submit();
        memcpy(r[1], r[2], 13 * 16);  // (the GPU's copy went into the mirror of this memory)
        for (int eye = 0; eye < 2; eye++) {
            const float* d = (const float*)picture(depth, eye);
            float (*p)[4] = picture(upper, eye);
            int gone = 0, there = 0;
            for (int i = 0; i < W * H; i++) if (d[i] > 0) { there++; gone += fabsf(p[i][0]) < 2; }
            all += there; lost += gone;
            if (gone) printf("frame %d, eye %d: the upper layer is missing in %d of %d pixels\n", n, eye, gone, there);
        }
    }
    assert(all > W * H);
    printf("%s: layers of the same shape lie on each other in every frame%s\n", lost ? "FAIL" : "PASS", copied ? ", with constants still to be copied, too" : "");
    return lost != 0;
}

// The interface's own picture (d1hud.c) lies on nothing: its alpha says how much it covers, though the game doesn't write one for
// it, or a useless one. Any other picture gets what the game says.
static int see_through(void) {
    Surf own = surf(256, 128, 0), any = surf(256, 128, 0);
    d1_draw_see_through(own.a, own.a + 0x10000);
    const u32 over = 1u << 30 | 4 | 5 << 8, light = 1u << 30 | 4 | 1 << 8;
    const struct { Surf* s; u32 mask, blend[3]; float want[4]; } way[] = {
        {&own, 0x7, {over, over}, {0.375f, 0.75f, 0, 0.75f}},          // two of them one over the other let a quarter through
        {&own, 0xf, {over, over}, {0.375f, 0.75f, 0, 0.75f}},
        {&own, 0x7, {over, light}, {0.5f, 1, 0, 0.5f}},                // light covers nothing
        {&any, 0x7, {over, over}, {0.375f, 0.75f, 0, 0}},
        {&any, 0xf, {over, over}, {0.375f, 0.75f, 0, 0.375f}}};
    int bad = 0;
    for (unsigned i = 0; i < sizeof way / sizeof *way; i++) {
        into(way[i].s, NULL);
        draw(VS_FULL, PS_NOTHING, 3);
        for (int k = 0; k < 2; k++) {
            into(way[i].s, NULL);
            g_ctx[0x08E] = way[i].mask;
            g_ctx[0x1E0] = way[i].blend[k];
            draw(VS_FULL, PS_GLASS, 3);
        }
        submit();
        float (*p)[4] = picture(*way[i].s, 0);
        for (int c = 0; c < 4; c++)
            if (fabsf(p[256 * 64 + 100][c] - way[i].want[c]) > 0.005f) {
                bad = 1;
                printf("see-through %u, part %d: %g for %g\n", i, c, p[256 * 64 + 100][c], way[i].want[c]);
            }
    }
    VkImage img;
    VkImageView view;
    u32 w, h;
    d1_draw_lock();
    if (d1_draw_display_image(own.a, &img, &view, &w, &h) || !view || w != 256 || h != 128 || d1_draw_display_eyes(own.a)) bad = 1;  // one picture for both eyes
    d1_draw_unlock();
    d1_draw_see_through(0, 0);
    printf(bad ? "FAIL: the interface's own picture\n" : "PASS: the interface's own picture knows how much it covers\n");
    return bad;
}

// Pipelines are built while the game goes on, and draws whose isn't there yet are left out. A picture that lost one of the
// passes that fill it is not shown, nor one that nothing was drawn into; and where only blending or masks differ from a
// pipeline that exists, that one is used until the right one is there. "late" is a run of its own: the others build at once.
static atomic_int g_stall, g_built;
static PFN_vkCreateGraphicsPipelines g_real_create;
static VKAPI_ATTR VkResult VKAPI_CALL slow_create(VkDevice d, VkPipelineCache c, uint32_t n, const VkGraphicsPipelineCreateInfo* gp, const VkAllocationCallbacks* a, VkPipeline* p) {
    while (atomic_load(&g_stall)) usleep(1000);
    VkResult r = g_real_create(d, c, n, gp, a, p);
    atomic_fetch_add(&g_built, 1);
    return r;
}
static void all_built(void) {
    atomic_store(&g_stall, 0);
    while (pipes_open()) usleep(1000);
    atomic_store(&g_stall, 1);
}
static int late(void) {
    g_real_create = vkCreateGraphicsPipelines;
    vkCreateGraphicsPipelines = slow_create;
    atomic_store(&g_stall, 1);
    Surf pic = surf(W, H, 0), other = surf(W, H, 0);
#define PASS_INTO(s, mask, blend) (into(&(s), NULL), g_ctx[0x08E] = (mask), g_ctx[0x1E0] = (blend), draw(VS_FULL, PS_COLOUR, 3), dq_drain(d1_split))
    PASS_INTO(pic, 0xf, 0);
    assert(pipes_open() == 1 && d1_draw_flip(pic.a) && D.held == 1);  // nothing in it yet
    all_built();
    PASS_INTO(pic, 0xf, 0);
    assert(!d1_draw_flip(pic.a) && d1_draw_flip(pic.a));  // whole; then the same again, with nothing new in it
    PASS_INTO(other, 0xf, 0);
    assert(!d1_draw_flip(other.a) && d1_draw_flip(pic.a));  // what pic holds was shown before other
    PASS_INTO(pic, 0xf, 0);
    assert(!d1_draw_flip(pic.a));
    // another mask on the same target: made with the pipeline there is
    u64 before = D.stand_ins;
    PASS_INTO(pic, 0x7, 0);
    assert(pipes_open() == 1 && D.stand_ins == before + 1 && !d1_draw_flip(pic.a));
    all_built();
    PASS_INTO(pic, 0x7, 0);
    assert(D.stand_ins == before + 1 && !d1_draw_flip(pic.a));
    // one that blends is something else than one that doesn't
    PASS_INTO(pic, 0xf, 1u << 30 | 1 | 1 << 8);
    assert(pipes_open() == 1 && D.stand_ins == before + 1 && d1_draw_flip(pic.a));
    PASS_INTO(pic, 0xf, 1u << 30 | 1 | 1 << 8);
    D.hole_ns -= 5000000000ull;
    assert(!d1_draw_flip(pic.a));  // for seconds: a picture with a hole is better than none
    all_built();
    PASS_INTO(pic, 0xf, 1u << 30 | 1 | 1 << 8);
    assert(!d1_draw_flip(pic.a) && !D.hole_ns && atomic_load(&g_built) == 3);
    // and the log's account of who reads what (D1_GPU_PASSES): a pass that reads the picture before and after it is drawn again
    if (g_gp.mode) {
        for (int fresh = 0; fresh < 2; fresh++) {
            PASS_INTO(pic, 0xf, 0);
            d1_draw_flip(pic.a);
            if (fresh) { PASS_INTO(pic, 0xf, 0); }
            into(&other, NULL);
            tsharp(&g_shr[0x0C], pic);
            draw(VS_FULL, PS_COPY, 3);
            dq_drain(d1_split);
            assert(target(pic)->eye_read == 1u + (u64)fresh && target(pic)->eye_back == 1 && target(pic)->eye_back_ps == g_sh[PS_COPY] && !target(other)->eye_read);
        }
        eye_reads_log(1);
        assert(!target(pic)->eye_read && !target(pic)->eye_drawn && !target(pic)->eye_back);
    }
#undef PASS_INTO
    printf("PASS: a picture is shown when it is whole\n");
    return 0;
}

// What the thread that records does for a draw. The frame is the check's world pass, over and over, every draw with constants of its own.
static void bench(void) {
    enum { N = 4000, ROUNDS = 12 };
    Eyes e = camera();
    world(&e);
    double right[3], c2w[4][4] = {{0}};
    const float *f = e.cam.fwd, *u = e.cam.up;
    CROSS(right, f, u);
    for (int i = 0; i < 3; i++) { c2w[0][i] = right[i]; c2w[1][i] = u[i]; c2w[2][i] = -f[i]; c2w[3][i] = e.cam.pos[i]; }
    c2w[3][3] = 1;
    EyeM4 cam = mat(c2w), view = rigid_inverse(cam), proj = {{{e.m[0], 0, 0, 0}, {0, e.m[5], 0, 0}, {0, 0, -1 - (double)e.m[10], -1}, {0, 0, -(double)e.m[14], 0}}}, vp = eye_mul(&view, &proj);
    u64 cb, other, places;
    float (*r)[4] = guest(13 * 16, &cb);
    put(r, vp); put(r + 4, cam);
    r = guest(13 * 16, &other);  // the same view, for a player who looks elsewhere: one picture
    cam.m[1][0] = -cam.m[1][0]; cam.m[1][1] = -cam.m[1][1]; cam.m[1][2] = -cam.m[1][2];
    cam.m[0][0] = -cam.m[0][0]; cam.m[0][1] = -cam.m[0][1]; cam.m[0][2] = -cam.m[0][2];
    view = rigid_inverse(cam);
    vp = eye_mul(&view, &proj);
    put(r, vp); put(r + 4, cam);
    u8* v = guest(N * 48, &places);
    for (int i = 0; i < N; i++) memcpy(v + i * 48, (void*)(uintptr_t)g_places, 48);
    Surf c[2] = {surf(W, H, 0), surf(W, H, 0)}, z[2] = {surf(W, H, 1), surf(W, H, 1)};
    double ns[2] = {0, 0}, read[2] = {0, 0};
    for (int round = 0; round < ROUNDS; round++)
        for (int both = 0; both < 2; both++) {
            into(&c[both], &z[both]);
            u64 rec = D.rec_ns, t = now_ns();
            for (int i = 0; i < N; i++) {
                vsharp(&g_shr[0x4C], both ? cb : other, 13); vsharp(&g_shr[0x50], places + (u64)i * 48, 3);
                draw(VS_GEO, PS_COLOUR, 3);
            }
            t = now_ns() - t;
            submit();
            if (round >= 2) { ns[both] += (double)(D.rec_ns - rec); read[both] += (double)t; }
        }
    assert(eye_layers(target(c[0])) == 1 && eye_layers(target(c[1])) == 2);
    // a second time for the right eye: only the commands, with other constants, nothing looked up again
    begin_batch();
    Target* cols[8] = {(Target*)target(c[0])};
    u32 slices[8] = {0};
    ensure_pass(cols, slices, (Target*)target(z[0]), NULL, VK_NULL_HANDLE);
    issue_pass_commands();
    VkPipeline pipe = VK_NULL_HANDLE;
    for (u32 i = 0; i < D.pcap && !pipe; i++)
        if (D.pt[i].used && !(D.pt[i].key.color_control & PIPE_EYES) && D.pt[i].key.color[0] && D.pt[i].key.depth) pipe = D.pt[i].p;
    assert(pipe);
    u8 push[GCN_PUSH_SIZE] = {0};
    u64 zero = d1vk_zero_page(), table = d1vk_mem_table();
    memcpy(push, &table, 8); memcpy(push + GCN_PUSH_VS_FLAT, &zero, 8); memcpy(push + GCN_PUSH_PS_FLAT, &zero, 8);
    DynState st = g_dyn;
    st.vp = (VkViewport){0, H, W, -H, 0, 1};
    st.sc = (VkRect2D){{0, 0}, {W, H}};
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, D.dpool, 1, &D.dsl};
    assert(!vkAllocateDescriptorSets(D.dev, &dai, &set));
    u64 t = now_ns();
    for (int i = 0; i < N * 10; i++) {
        memcpy(push + GCN_PUSH_VS_USER, &i, 4);
        record_draw(pipe, set, push, GCN_PUSH_SIZE, &st, 0, VK_NULL_HANDLE, 0, VK_INDEX_TYPE_UINT16, 3, 1);
    }
    double again = (double)(now_ns() - t) / (N * 10);
    d1_draw_flush();
    double k = N * (ROUNDS - 2);
    printf("recording a draw: %.0f ns for one picture, %.0f ns for both eyes at once; its commands a second time: %.0f ns more\n", ns[0] / k, ns[1] / k, again);
    printf("reading a draw (this test's part included): %.0f ns for one picture, %.0f ns for both eyes\n", read[0] / k, read[1] / k);
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    g_loud = getenv("LOUD") != NULL;
    g_one = argc > 1 && !strcmp(argv[1], "one");
    env("D1_VR", g_one ? "" : "3");
    int is_late = argc > 1 && !strcmp(argv[1], "late");
    if (!is_late) env("D1_SYNC_PIPELINES", "1");
    else env("D1_GPU_PASSES", "1");
    env("D1_NO_PIPELINE_CACHE", "1");
    const char* no = device();
    if (no) { printf("SKIP: %s\n", no); return 0; }
    shaders();
    assert(!d1_draw_init());
    assert(d1_vr_both() == !g_one);
    d1_vr_source(headset_eyes);
    d1_vr_ready(1);
    assert(!dq_start(&g_q, 4u << 20, run) && d1_draw_split(&g_q));
    if (argc > 1 && !strcmp(argv[1], "bench")) { bench(); return 0; }
    if (is_late) _exit(late());
    int bad = check();
    bad |= see_through();
    if (!g_one) {
        bad |= layers(0);
        g_copies = 1;
        bad |= layers(1);
    }
    if (g_loud) d1_draw_stats();
    fflush(stdout);
    _exit(bad);
}

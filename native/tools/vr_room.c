// SPDX-License-Identifier: GPL-2.0-or-later
// A room of plain shapes in the headset, to check head tracking and stereo without the game.
//
// It takes the game's place around src/d1vr.c and src/d1xr.c: one eye a frame, look angles taken a tick late, a held clock,
// a weapon stored relative to the eye, labelled flips. What it shows is what those two do. It can't show that the game's
// own camera, units and projection are what d1interp.c takes them for.
//
//   make vr_room          (Windows: see the Makefile's rule), openxr_loader.dll beside it, the headset connected
//   vr_room [seconds]     default 120; the left and right arrow keys turn, as the stick does (Windows)
//
// What to look for: red posts on the left and blue ones on the right; the floor 1.6 m below the eyes with tiles of 1 m; the
// white ball 1 m ahead, 20 cm across, that stays put as you lean around it; the yellow ball swinging without a double
// edge; the grey-blue stick in the right hand, nearer than everything else.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

#include "../src/d1vr.h"
#include "../src/d1carry.h"
#include "../src/d1xr.h"
#include "../src/ui.h"
#ifdef _WIN32
#include <windows.h>
#endif

#define X(n) PFN_##n n;
FUNCS(X)
#undef X

enum { W = 1280, H = 720 };
static VkPhysicalDevice g_pd;
static VkDevice g_dev;
static VkQueue g_q;
static u32 g_qfam;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
VkDevice d1vk_device(void) { return g_dev; }
pthread_mutex_t* d1vk_lock(void) { return &g_lock; }
u32 d1vk_find_mem(u32 bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(g_pd, &mp);
    for (u32 i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    return 0;
}
void d1_log(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    puts("");
    fflush(stdout);
}
// No menus and no weapons here: two hands and the sights are tried with the stick, holsters and magazines need the game.
const char* g_userdir;
D1MouseUiMode d1_mouse_ui_mode(void) { return D1_UI_MODE_NONE; }
int d1_mouse_film(void) { return 0; }
int d1_ui_open(void) { return 0; }
int d1_mouse_in_vehicle(void) { return 0; }
int d1_mouse_in_sword(void) { return 0; }
int d1_carry_game(D1CarryGame* out) { *out = (D1CarryGame){.slot = -1, .next = -1}; return 0; }
void d1_carry_game_ask(const D1CarryOut* o) { (void)o; }
#define CK(x) do { VkResult r_ = (x); if (r_) { d1_log("%s failed: %d", #x, r_); return 1; } } while (0)

// ---- the room: z up, metres ----
typedef struct { float p[3], r; u8 c[3]; } Ball;
typedef struct { float lo[3], hi[3]; u8 c[3]; } Box;
typedef struct { Ball ball[8]; Box box[16]; int nball, nbox; } Room;

static float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross(const float* a, const float* b, float* o) {
    float r[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    memcpy(o, r, 12);
}

static u32 shade(const u8 c[3], float light) {
    u32 v = 0xFF000000u;
    for (int i = 0; i < 3; i++) v |= (u32)fminf(255, (float)c[i] * light) << (i * 8);
    return v;
}

static u32 trace(const Room* m, const float o[3], const float d[3]) {
    float best = 1e9f, n[3] = {0, 0, 1};
    static const u8 light[3] = {150, 150, 140}, dark[3] = {70, 75, 80}, sky[3] = {40, 60, 95};
    const u8* c = NULL;
    if (d[2] < -1e-4f) {
        best = -(o[2] + 1.6f) / d[2];
        float x = o[0] + d[0] * best, y = o[1] + d[1] * best;
        if (best > 0 && fabsf(x) < 12 && fabsf(y) < 12) c = ((int)floorf(x) + (int)floorf(y)) & 1 ? light : dark;
        else best = 1e9f;
    }
    for (int i = 0; i < m->nball; i++) {
        const Ball* b = &m->ball[i];
        float v[3] = {o[0] - b->p[0], o[1] - b->p[1], o[2] - b->p[2]}, a = dot(d, d), h = dot(v, d), q = h * h - a * (dot(v, v) - b->r * b->r);
        if (q <= 0) continue;
        float t = (-h - sqrtf(q)) / a;
        if (t <= 0.02f || t >= best) continue;
        best = t; c = b->c;
        for (int k = 0; k < 3; k++) n[k] = (v[k] + d[k] * t) / b->r;
    }
    for (int i = 0; i < m->nbox; i++) {
        const Box* b = &m->box[i];
        float t0 = 0.02f, t1 = best;
        int axis = -1;
        for (int k = 0; k < 3 && t0 < t1; k++) {
            float inv = 1 / (fabsf(d[k]) < 1e-7f ? copysignf(1e-7f, d[k]) : d[k]), a = (b->lo[k] - o[k]) * inv, z = (b->hi[k] - o[k]) * inv;
            if (a > z) { float s = a; a = z; z = s; }
            if (a > t0) { t0 = a; axis = k; }
            if (z < t1) t1 = z;
        }
        if (t0 >= t1 || axis < 0) continue;
        best = t0; c = b->c;
        n[0] = n[1] = n[2] = 0;
        n[axis] = d[axis] > 0 ? -1.0f : 1.0f;
    }
    return c ? shade(c, 0.55f + 0.45f * fmaxf(0, 0.4f * n[0] + 0.3f * n[1] + 0.866f * n[2])) : shade(sky, 1);
}

static void furnish(Room* m, float t) {
    *m = (Room){0};
    m->ball[m->nball++] = (Ball){{1, 0, 0}, 0.1f, {240, 240, 240}};
    m->ball[m->nball++] = (Ball){{2.5f, 1.2f * sinf(t * 2), 0.2f}, 0.15f, {240, 210, 40}};
    for (int i = 0; i < 5; i++) {
        float x = 1.5f + (float)i * 1.5f;
        m->box[m->nbox++] = (Box){{x - 0.08f, 1.42f, -1.6f}, {x + 0.08f, 1.58f, 0.6f}, {210, 50, 45}};    // left is +y
        m->box[m->nbox++] = (Box){{x - 0.08f, -1.58f, -1.6f}, {x + 0.08f, -1.42f, 0.6f}, {50, 90, 220}};
    }
    m->box[m->nbox++] = (Box){{-4, -1, -1.6f}, {-3.8f, 1, 0.4f}, {60, 160, 80}};  // behind the player
}

static void draw(u32* px, const Room* room, const D1VrCam* cam, const float weapon[3], const D1VrCam* aim, int stereo) {
    float hx = tanf(cam->fov / 2), hy = hx * H / W, left[3], side[3];
    cross(cam->up, cam->fwd, left);
    Room m = *room;
    cross(aim->up, aim->fwd, side);
    for (int k = 0; stereo && k < 4; k++) {  // the stick: relative to the eye, as the game keeps its weapon
        Ball* b = &m.ball[m.nball++];
        for (int i = 0; i < 3; i++) b->p[i] = cam->pos[i] + weapon[i] + aim->fwd[i] * (0.35f + 0.06f * (float)k) - side[i] * 0.15f - aim->up[i] * 0.15f;
        b->r = 0.03f;
        b->c[0] = 150; b->c[1] = 165; b->c[2] = 185;
    }
#pragma omp parallel for schedule(dynamic, 8)
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float u = (2 * ((float)x + 0.5f) / W - 1) * hx, v = (1 - 2 * ((float)y + 0.5f) / H) * hy, d[3];
            for (int i = 0; i < 3; i++) d[i] = cam->fwd[i] - left[i] * u + cam->up[i] * v;
            px[y * W + x] = trace(&m, cam->pos, d);
        }
}

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char** argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 120;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!getenv("D1_VR")) putenv("D1_VR=2");
    void* lib = dlopen("libvulkan.so.1", RTLD_NOW);
    PFN_vkGetInstanceProcAddr gipa = lib ? (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr") : NULL;
    if (!gipa) { d1_log("no Vulkan"); return 1; }
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "vr_room", 1, "d1native", 1, VK_API_VERSION_1_3};
    VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
    VkInstance inst;
    if (!d1_xr_create_instance(gipa, &ici, &inst)) return 2;  // it has said why
#define X(n) n = (PFN_##n)gipa(inst, #n);
    FUNCS(X)
#undef X
    g_pd = d1_xr_physical(inst);
    if (!g_pd) return 2;
    VkPhysicalDeviceProperties pp;
    vkGetPhysicalDeviceProperties(g_pd, &pp);
    d1_log("graphics card: %s", pp.deviceName);
    VkQueueFamilyProperties qf[16];
    u32 nq = 16;
    vkGetPhysicalDeviceQueueFamilyProperties(g_pd, &nq, qf);
    while (g_qfam + 1 < nq && !(qf[g_qfam].queueFlags & VK_QUEUE_GRAPHICS_BIT)) g_qfam++;
    float prio = 1;
    VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, g_qfam, 1, &prio};
    VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
    if (!d1_xr_create_device(gipa, g_pd, &dci, &g_dev)) return 2;
    vkGetDeviceQueue(g_dev, g_qfam, 0, &g_q);

    VkImage img[2];  // what vk.c calls the window and the game's picture
    for (int i = 0; i < 2; i++) {
        VkImageCreateInfo ii = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
                                .extent = {W, H, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
                                .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
        CK(vkCreateImage(g_dev, &ii, NULL, &img[i]));
        VkMemoryRequirements mr;
        vkGetImageMemoryRequirements(g_dev, img[i], &mr);
        VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size, d1vk_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
        VkDeviceMemory mem;
        CK(vkAllocateMemory(g_dev, &ai, NULL, &mem));
        CK(vkBindImageMemory(g_dev, img[i], mem, 0));
    }
    VkBufferCreateInfo bi = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = W * H * 4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
    VkBuffer buf;
    CK(vkCreateBuffer(g_dev, &bi, NULL, &buf));
    VkMemoryRequirements br;
    vkGetBufferMemoryRequirements(g_dev, buf, &br);
    VkMemoryAllocateInfo ba = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, br.size,
                               d1vk_find_mem(br.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    VkDeviceMemory bmem;
    u32* px;
    CK(vkAllocateMemory(g_dev, &ba, NULL, &bmem));
    CK(vkBindBufferMemory(g_dev, buf, bmem, 0));
    CK(vkMapMemory(g_dev, bmem, 0, VK_WHOLE_SIZE, 0, (void**)&px));
    VkCommandPoolCreateInfo cp = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, g_qfam};
    VkCommandPool pool;
    VkCommandBuffer cb;
    VkFence fence;
    CK(vkCreateCommandPool(g_dev, &cp, NULL, &pool));
    VkCommandBufferAllocateInfo ca = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    CK(vkAllocateCommandBuffers(g_dev, &ca, &cb));
    VkFenceCreateInfo fi = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    CK(vkCreateFence(g_dev, &fi, NULL, &fence));

    d1_xr_start(inst, g_pd, g_dev, g_qfam);
    d1_vr_ready(1);
    d1_log("%.0f seconds: put the headset on", seconds);
    float yaw = 0, pitch = 0, fly_yaw = 0, fly_pitch = 0, ref = 0, t = 0;
    int have = 0, frames = 0, pairs = 0;
    double start = now_s(), last = start, said = start, tick = start;
    while (now_s() - start < seconds) {
        double n = now_s();
        t += d1_vr_clock((float)fmin(n - last, 0.1));
        last = n;
        if (n - tick > 1.0 / 30) {  // the simulation: takes the last pass's angles, then looks again
            float stick = 0;
#ifdef _WIN32
            stick = (float)(!!(GetAsyncKeyState(VK_RIGHT) & 0x8000) - !!(GetAsyncKeyState(VK_LEFT) & 0x8000));
#endif
            yaw += fly_yaw; pitch += fly_pitch;
            fly_yaw = fly_pitch = 0;
            D1VrLook l;
            if (d1_vr_look(&(D1VrGameLook){.have_ref = have, .turns = 1, .pitch = pitch}, &ref, 1 / 30.0f, stick, &l)) {
                ref += l.head;
                have = 1;
                fly_yaw = l.head + l.turn;
                fly_pitch = l.pitch;
            }
            tick = n;
        }
        D1VrCam cam = {{0, 0, 0}, {cosf(yaw) * cosf(pitch), sinf(yaw) * cosf(pitch), sinf(pitch)},
                       {-cosf(yaw) * sinf(pitch), -sinf(yaw) * sinf(pitch), cosf(pitch)}, 1.2f, 0.9f}, aim = cam;
        float weapon[3] = {0}, m[16] = {0};
        u32 tag = d1_vr_view(&cam, fly_yaw, ref, 1, &aim, weapon);
        m[0] = 1 / tanf(cam.fov / 2);
        m[5] = m[0] * W / H;
        d1_vr_projection(tag, cam.fov, m);
        d1_vr_packet((u64)frames + 1, tag);
        d1_vr_record((u64)frames + 1, (u64)frames + 1);
        Room room;
        furnish(&room, t);
        draw(px, &room, &cam, weapon, &aim, tag != 0);

        pthread_mutex_lock(&g_lock);
        VkCommandBufferBeginInfo bb = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL};
        CK(vkResetCommandBuffer(cb, 0));
        CK(vkBeginCommandBuffer(cb, &bb));
        VkBufferImageCopy c = {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {W, H, 1}};
        for (int i = 0; i < 2; i++) {
            VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img[i],
                                      {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
            vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &b);
            vkCmdCopyBufferToImage(cb, buf, img[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        }
        VkImageMemoryBarrier g = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img[1],
                                  {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &g);
        D1XrPicture pic = {.win = img[0], .win_size = {W, H}, .pic = img[1], .layout = VK_IMAGE_LAYOUT_GENERAL, .w = W, .h = H,
                           .tag = d1_vr_flip((u64)frames + 1)};
        int in_headset = d1_xr_record(cb, &pic);
        CK(vkEndCommandBuffer(cb));
        VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb};
        CK(vkQueueSubmit(g_q, 1, &si, fence));
        if (in_headset) d1_xr_submitted();
        pthread_mutex_unlock(&g_lock);
        pairs += in_headset && tag;
        CK(vkWaitForFences(g_dev, 1, &fence, 1, UINT64_MAX));
        CK(vkResetFences(g_dev, 1, &fence));
        frames++;
        if (n - said > 5) {
            d1_log("%d pictures a second, %d pairs shown a second; facing %.0f degrees left, %.0f up", (int)(frames / (n - start)), (int)(pairs / (n - start)),
                   yaw * 57.29578, pitch * 57.29578);
            said = n;
        }
        if (!tag) usleep(8000);  // nobody is looking yet
    }
    d1_log("done: %d pictures, %d pairs", frames, pairs);
    fflush(stdout);
    _exit(0);
}

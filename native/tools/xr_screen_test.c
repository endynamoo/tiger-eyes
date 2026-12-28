// SPDX-License-Identifier: GPL-2.0-or-later
// The headset's side of VR (src/d1xr.c, with src/d1vr.c for stereo) against a made-up OpenXR runtime and Vulkan: no headset,
// GPU or game needed. The controllers have tools/xr_input_test.c; here is only how the session uses them.
// What it can't show: how a real runtime behaves, or what the picture looks like.
#define dlopen test_dlopen  // Windows: src/win32.c has the real ones
#define dlsym test_dlsym
#include "../src/d1xr.c"
#include "../src/d1xrinput.c"
#include "../src/d1vr.c"
#include <stdarg.h>
#include <stdio.h>

#ifndef D1_HAVE_OPENXR
void d1_log(const char* fmt, ...) { (void)fmt; }
int main(void) {
    puts("xr_screen_test: SKIPPED, no OpenXR headers (openxr/openxr.h) for this build");
    return 0;
}
#else
#undef NDEBUG
#include <assert.h>

static char g_said[8192];
void d1_log(const char* fmt, ...) {
    size_t n = strlen(g_said);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_said + n, sizeof g_said - n, fmt, ap);
    va_end(ap);
}
static int said(const char* s) { return strstr(g_said, s) != NULL; }

#define H(T, n) ((T)(uintptr_t)(n))
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_locked;  // the test's own count: OpenXR calls that may use the queue need the lock
pthread_mutex_t* d1vk_lock(void) { return &g_lock; }
VkDevice d1vk_device(void) { return H(VkDevice, 0xD); }
u32 d1vk_find_mem(u32 bits, VkMemoryPropertyFlags want) { (void)bits, (void)want; return 0; }
static int holds_lock(void) {
    if (g_locked) return 1;
    if (pthread_mutex_trylock(&g_lock)) return 1;  // somebody has it
    pthread_mutex_unlock(&g_lock);
    return 0;
}
#define FAKE_CALL() assert(!holds_lock())  // the runtime has locks of its own: whoever has ours doesn't call it
#include "xr_actions_fake.h"
static PFN_vkQueueSubmit g_submit;  // the runtime's, when it asked for one (F.asks)
static int g_submits;
static VkResult VKAPI_CALL f_submit(VkQueue q, uint32_t n, const VkSubmitInfo* s, VkFence f) {
    (void)q, (void)n, (void)s, (void)f;
    assert(holds_lock());
    g_submits++;
    return VK_SUCCESS;
}
static PFN_vkVoidFunction VKAPI_CALL f_gdpa(VkDevice d, const char* name) { (void)d; return !strcmp(name, "vkQueueSubmit") ? (PFN_vkVoidFunction)f_submit : NULL; }
static PFN_vkVoidFunction VKAPI_CALL f_gipa(VkInstance i, const char* name) {
    (void)i;
    return !strcmp(name, "vkGetDeviceProcAddr") ? (PFN_vkVoidFunction)f_gdpa : NULL;
}
// A call that uses the queue: the present (g_locked) never makes one, for the runtime may be waiting in another. The lock is
// held for all of it, or, when the runtime has our submit, only while it submits.
static void queue_call(void) {
    assert(!g_locked);
    if (g_submit) { assert(!holds_lock()); g_submit(NULL, 0, NULL, VK_NULL_HANDLE); assert(!holds_lock()); }
    else assert(holds_lock());
}

// Vulkan: the images' layouts are followed, and every copy is checked against them
PFN_vkCmdPipelineBarrier vkCmdPipelineBarrier;
PFN_vkCmdBlitImage vkCmdBlitImage;
PFN_vkCmdCopyImage vkCmdCopyImage;
PFN_vkDeviceWaitIdle vkDeviceWaitIdle;
PFN_vkCmdClearColorImage vkCmdClearColorImage;
PFN_vkCreateImage vkCreateImage;
PFN_vkDestroyImage vkDestroyImage;
PFN_vkGetImageMemoryRequirements vkGetImageMemoryRequirements;
PFN_vkAllocateMemory vkAllocateMemory;
PFN_vkFreeMemory vkFreeMemory;
PFN_vkBindImageMemory vkBindImageMemory;

enum { WINDOW = 1, PANEL = 2, GAME = 3, MID = 4, SWAP = 16 };  // MID and up: one for each screen; SWAP: four apart
static VkImageLayout g_layout[64];
static VkImageCreateInfo g_mid_ci;
static int g_mids, g_mems, g_blits, g_copies, g_idles, g_next_mid;
static VkImageBlit g_blit, g_blit_before, g_shown;
static int g_window;
static u32 g_shown_n;
static VkImage g_blit_from;
static void VKAPI_CALL f_barrier(VkCommandBuffer cb, VkPipelineStageFlags a, VkPipelineStageFlags b, VkDependencyFlags d, u32 nm, const VkMemoryBarrier* m,
                                 u32 nb, const VkBufferMemoryBarrier* bb, u32 ni, const VkImageMemoryBarrier* ib) {
    (void)cb, (void)a, (void)b, (void)d, (void)nm, (void)m, (void)nb, (void)bb;
    for (u32 i = 0; i < ni; i++) {
        VkImageLayout* l = &g_layout[(uintptr_t)ib[i].image];
        assert(ib[i].oldLayout == VK_IMAGE_LAYOUT_UNDEFINED || ib[i].oldLayout == *l);
        *l = ib[i].newLayout;
    }
}
static int g_panels;
static void VKAPI_CALL f_blit(VkCommandBuffer cb, VkImage s, VkImageLayout sl, VkImage d, VkImageLayout dl, u32 n, const VkImageBlit* r, VkFilter f) {
    (void)cb, (void)n, (void)f;
    if ((uintptr_t)d == WINDOW) {  // the left eye, for the PC's window
        assert((uintptr_t)s >= MID && (uintptr_t)s < SWAP && sl == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL && dl == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL &&
               g_layout[(uintptr_t)s] == sl && g_layout[WINDOW] == dl);
        g_shown = r[n - 1];
        g_shown_n = n;
        g_window++;
        return;
    }
    if ((uintptr_t)s == PANEL) {  // the interface's own picture, right into the headset's
        assert((uintptr_t)d >= SWAP && sl == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL && g_layout[PANEL] == sl && g_layout[(uintptr_t)d] == dl);
        assert(r->srcOffsets[1].x == 1600 && r->srcOffsets[1].y == 900 && r->dstOffsets[1].x == 1600 && r->dstOffsets[1].y == 900);
        g_panels++;
        return;
    }
    assert((uintptr_t)d >= MID && (uintptr_t)d < SWAP && g_layout[(uintptr_t)s] == sl && g_layout[(uintptr_t)d] == dl);
    assert(sl == ((uintptr_t)s == GAME ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) && dl == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    g_blit_before = g_blit;
    g_blit = *r;
    g_blit_from = s;
    g_blits++;
}
static void VKAPI_CALL f_copy(VkCommandBuffer cb, VkImage s, VkImageLayout sl, VkImage d, VkImageLayout dl, u32 n, const VkImageCopy* r) {
    (void)cb, (void)n, (void)r;
    assert((uintptr_t)s >= MID && (uintptr_t)s < SWAP && (uintptr_t)d >= SWAP && g_layout[(uintptr_t)s] == sl && g_layout[(uintptr_t)d] == dl);
    g_copies++;
}
static int g_clears;
// The weapon logic (src/d1vrcarry.c has its own test, tools/vr_carry_test.c)
static D1VrCarryMark g_hint[D1VC_MARKS];
static int g_hints, g_recentred, g_with_head;
void d1_vr_carry_start(int left) { (void)left; }
void d1_vr_carry_frame(const D1VrHead* head, D1VrHands hands[2], const u8 on[2], float* l1, float* r1, float* l2, float* r2, D1VrCarried* out) {
    (void)hands, (void)on, (void)l1, (void)r1, (void)l2, (void)r2;
    memset(out, 0, sizeof *out);
    g_with_head = head != NULL;
}
void d1_vr_carry_rest(void) {}
int d1_vr_carry_layout(int on_foot) { (void)on_foot; return 0; }
void d1_vr_carry_recentred(void) { g_recentred++; }
int d1_vr_carry_aim(s64 time, D1VrPose* aim) { (void)time, (void)aim; return 0; }
int d1_vr_carry_marks(const D1VrHead* head, D1VrCarryMark out[D1VC_MARKS]) { assert(head); memcpy(out, g_hint, sizeof g_hint); return g_hints; }
static void VKAPI_CALL f_clear(VkCommandBuffer cb, VkImage im, VkImageLayout l, const VkClearColorValue* c, u32 n, const VkImageSubresourceRange* r) {
    (void)cb, (void)c, (void)r;
    assert((uintptr_t)im >= MID && (uintptr_t)im < SWAP && g_layout[(uintptr_t)im] == l && l == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && n == 1);
    g_clears++;
}
static VkResult VKAPI_CALL f_idle(VkDevice d) { (void)d; g_idles++; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_mkimage(VkDevice d, const VkImageCreateInfo* ci, const VkAllocationCallbacks* a, VkImage* out) {
    (void)d, (void)a;
    g_mid_ci = *ci;
    g_mids++;
    *out = H(VkImage, MID + g_next_mid++ % 8);
    return VK_SUCCESS;
}
static void VKAPI_CALL f_rmimage(VkDevice d, VkImage i, const VkAllocationCallbacks* a) { (void)d, (void)a; assert((uintptr_t)i >= MID && (uintptr_t)i < SWAP); g_mids--; }
static void VKAPI_CALL f_req(VkDevice d, VkImage i, VkMemoryRequirements* r) { (void)d, (void)i; *r = (VkMemoryRequirements){4096, 256, 1}; }
static VkResult VKAPI_CALL f_alloc(VkDevice d, const VkMemoryAllocateInfo* ai, const VkAllocationCallbacks* a, VkDeviceMemory* out) {
    (void)d, (void)ai, (void)a;
    g_mems++;
    *out = H(VkDeviceMemory, 0x77);
    return VK_SUCCESS;
}
static void VKAPI_CALL f_free(VkDevice d, VkDeviceMemory m, const VkAllocationCallbacks* a) { (void)d, (void)m, (void)a; g_mems--; }
static VkResult VKAPI_CALL f_bind(VkDevice d, VkImage i, VkDeviceMemory m, VkDeviceSize o) { (void)d, (void)i, (void)m, (void)o; return VK_SUCCESS; }

// OpenXR
static struct {
    int no_loader, no_headset, no_runtime, rgba_only, no_format, instance_vk_fails;  // what goes wrong
    int asks;           // the runtime gets its Vulkan functions where we tell it to
    XrResult wait;                             // of the swapchain image
    int acquired[4], waits, released[4], chains, made;  // by swapchain
    XrSwapchainCreateInfo chain;
    XrSessionState events[8];
    int nev, begun, ended, frames, layers;
    int space_moved;    // the player recentred in the headset's own menu
    int in_frame;       // the headset's thread is at its frame: from xrWaitFrame to xrEndFrame
    float moves;        // how far the head goes in a headset frame, x
    XrCompositionLayerQuad quad, mark, hint;  // mark: the last layer; hint: the first after the picture
    XrCompositionLayerCylinderKHR bent;
    int curved;         // the last frame's screen was a cylinder
    XrTime now, step;   // of the frame, and how much later the next one is
    XrTime moves_at;    // of space_moved
    int panel;          // the interface's: 1 flat, 2 bent
    XrCompositionLayerQuad panel_flat;
    XrCompositionLayerCylinderKHR panel_bent;
    XrCompositionLayerProjectionView view[2];
    int stereo;         // the last frame's layer was a pair
    XrTime asked;       // of xrLocateViews
    int untracked;
    float head;         // the head's x
    float yaw;          // and where it faces, to the left
} F;
static int released(void) { return F.released[0] + F.released[1] + F.released[2] + F.released[3]; }
static int acquired(void) { return F.acquired[0] + F.acquired[1] + F.acquired[2] + F.acquired[3]; }
static XrResult XRAPI_CALL f_CreateInstance(const XrInstanceCreateInfo* ci, XrInstance* out) {
    int curve = K.has_curve && (!getenv("D1_VR_CURVE") || strcmp(getenv("D1_VR_CURVE"), "0"));
    assert(ci->enabledExtensionCount == 1 + (u32)K.has_plus + (u32)curve && !strcmp(ci->enabledExtensionNames[0], "XR_KHR_vulkan_enable2"));
    assert(!curve || !strcmp(ci->enabledExtensionNames[1 + K.has_plus], "XR_KHR_composition_layer_cylinder"));
    assert(!K.has_plus || !strcmp(ci->enabledExtensionNames[1], "XR_META_touch_controller_plus"));
    if (F.no_runtime) return XR_ERROR_RUNTIME_UNAVAILABLE;
    *out = H(XrInstance, 1);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_GetSystem(XrInstance i, const XrSystemGetInfo* gi, XrSystemId* out) {
    (void)i, (void)gi;
    if (F.no_headset) return XR_ERROR_FORM_FACTOR_UNAVAILABLE;
    *out = 5;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_GetSystemProperties(XrInstance i, XrSystemId s, XrSystemProperties* p) {
    (void)i, (void)s;
    snprintf(p->systemName, sizeof p->systemName, "Made-up headset");
    p->graphicsProperties.maxSwapchainImageWidth = 2048;
    p->graphicsProperties.maxSwapchainImageHeight = 2048;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_DestroyInstance(XrInstance i) { (void)i; return XR_SUCCESS; }
static XrResult XRAPI_CALL f_ResultToString(XrInstance i, XrResult r, char* b) { (void)i; snprintf(b, XR_MAX_RESULT_STRING_SIZE, "R%d", (int)r); return XR_SUCCESS; }
static XrResult XRAPI_CALL f_PollEvent(XrInstance i, XrEventDataBuffer* b) {
    (void)i;
    if (F.space_moved) {
        F.space_moved = 0;
        XrEventDataReferenceSpaceChangePending e = {.type = XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING, .changeTime = F.moves_at};
        memcpy(b, &e, sizeof e);
        return XR_SUCCESS;
    }
    if (!F.nev) return XR_EVENT_UNAVAILABLE;
    XrEventDataSessionStateChanged e = {.type = XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED, .state = F.events[0]};
    memmove(F.events, F.events + 1, sizeof F.events - sizeof *F.events);
    F.nev--;
    memcpy(b, &e, sizeof e);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_EnumerateEnvironmentBlendModes(XrInstance i, XrSystemId s, XrViewConfigurationType t, u32 cap, u32* n, XrEnvironmentBlendMode* m) {
    (void)i, (void)s, (void)t, (void)cap;
    *n = 1;
    m[0] = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_CreateSession(XrInstance i, const XrSessionCreateInfo* ci, XrSession* out) {
    (void)i;
    const XrGraphicsBindingVulkan2KHR* b = ci->next;
    queue_call();
    assert(b->type == XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR && b->device == H(VkDevice, 0xD) && b->queueFamilyIndex == 3);
    *out = H(XrSession, 2);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_DestroySession(XrSession s) { (void)s; queue_call(); return XR_SUCCESS; }
static XrResult XRAPI_CALL f_BeginSession(XrSession s, const XrSessionBeginInfo* b) { (void)s, (void)b; F.begun++; return XR_SUCCESS; }
static XrResult XRAPI_CALL f_EndSession(XrSession s) { (void)s; F.ended++; return XR_SUCCESS; }
static XrResult XRAPI_CALL f_CreateReferenceSpace(XrSession s, const XrReferenceSpaceCreateInfo* c, XrSpace* o) { (void)s, (void)c; *o = H(XrSpace, 3); return XR_SUCCESS; }
static XrResult XRAPI_CALL f_EnumerateSwapchainFormats(XrSession s, u32 cap, u32* n, int64_t* f) {
    (void)s, (void)cap;
    u32 k = 0;
    f[k++] = VK_FORMAT_R16G16B16A16_SFLOAT;
    if (!F.no_format) f[k++] = VK_FORMAT_R8G8B8A8_SRGB;
    if (!F.no_format && !F.rgba_only) f[k++] = VK_FORMAT_B8G8R8A8_SRGB;
    *n = k;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_CreateSwapchain(XrSession s, const XrSwapchainCreateInfo* ci, XrSwapchain* o) {
    (void)s;
    queue_call();
    assert(ci->width <= 2048 && ci->height <= 2048);
    F.chain = *ci;
    F.chains++;
    int k = F.made++ % 4;
    F.acquired[k] = F.released[k] = 0;
    *o = H(XrSwapchain, 4 + k);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_DestroySwapchain(XrSwapchain s) { (void)s; queue_call(); F.chains--; return XR_SUCCESS; }
static XrResult XRAPI_CALL f_EnumerateSwapchainImages(XrSwapchain s, u32 cap, u32* n, XrSwapchainImageBaseHeader* im) {
    assert(cap >= 3);
    *n = 3;
    for (u32 i = 0; i < 3; i++) ((XrSwapchainImageVulkan2KHR*)im)[i].image = H(VkImage, SWAP + ((uintptr_t)s - 4) * 4 + i);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_AcquireSwapchainImage(XrSwapchain s, const XrSwapchainImageAcquireInfo* a, u32* idx) {
    (void)a;
    int k = (int)((uintptr_t)s - 4);
    queue_call();
    assert(!F.acquired[k]);  // never two at once
    F.acquired[k] = 1;
    *idx = (u32)F.released[k] % 3;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_WaitSwapchainImage(XrSwapchain s, const XrSwapchainImageWaitInfo* w) {
    assert(F.acquired[(uintptr_t)s - 4] && w->timeout == 0 && !g_locked);  // the game never waits for the headset
    F.waits++;
    return F.wait;
}
static XrResult XRAPI_CALL f_ReleaseSwapchainImage(XrSwapchain s, const XrSwapchainImageReleaseInfo* r) {
    (void)r;
    int k = (int)((uintptr_t)s - 4);
    queue_call();
    assert(F.acquired[k]);
    assert(g_layout[SWAP + k * 4 + F.released[k] % 3] == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    F.acquired[k] = 0;
    F.released[k]++;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_WaitFrame(XrSession s, const XrFrameWaitInfo* w, XrFrameState* f) {
    (void)s, (void)w;
    assert(!holds_lock());  // it sleeps: the game's submissions must not wait behind it
    F.in_frame = 1;
    F.asked = 0;
    f->shouldRender = XR_TRUE;
    F.now += F.step;
    f->predictedDisplayTime = 1234 + F.now;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_BeginFrame(XrSession s, const XrFrameBeginInfo* b) { (void)s, (void)b; queue_call(); return XR_SUCCESS; }
static XrResult XRAPI_CALL f_EndFrame(XrSession s, const XrFrameEndInfo* e) {
    (void)s;
    queue_call();  // (Virtual Desktop waits for the headset in here)
    assert(e->displayTime == 1234 + F.now);
    // whatever the game draws while it waits has somewhere to go: else only every other headset frame gets a new picture
    assert(F.wait != XR_SUCCESS || ((!xr.flat.sc || xr.flat.state != IMG_NONE) && (!xr.eyes.sc || xr.eyes.state != IMG_NONE)));
    F.in_frame = 0;
    F.frames++;
    F.layers = (int)e->layerCount;
    F.stereo = e->layerCount && e->layers[0]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION;
    if (F.stereo) memcpy(F.view, ((const XrCompositionLayerProjection*)e->layers[0])->views, sizeof F.view);
    else if (e->layerCount) {
        F.curved = e->layers[0]->type == XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR;
        assert(F.curved ? K.has_curve : e->layers[0]->type == XR_TYPE_COMPOSITION_LAYER_QUAD);  // never one the runtime wasn't asked for
        if (F.curved) F.bent = *(const XrCompositionLayerCylinderKHR*)e->layers[0];
        else F.quad = *(const XrCompositionLayerQuad*)e->layers[0];
    }
    // over the world the interface's panel, over that the marks
    const XrCompositionLayerQuad* over = e->layerCount > 1 ? (const void*)e->layers[1] : NULL;
    const XrCompositionLayerCylinderKHR* over_bent = (const void*)over;
    F.panel = !over || !xr.hud.sc ? 0 : over->type == XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR ? 2 : over->subImage.swapchain == xr.hud.sc;
    if (F.panel == 1) F.panel_flat = *over;
    if (F.panel == 2) { assert(K.has_curve && over_bent->subImage.swapchain == xr.hud.sc); F.panel_bent = *over_bent; }
    u32 first = 1 + !!F.panel;
    if (e->layerCount > first) F.mark = *(const XrCompositionLayerQuad*)e->layers[e->layerCount - 1];
    if (e->layerCount > first + 1) F.hint = *(const XrCompositionLayerQuad*)e->layers[first];
    for (u32 i = first; i < e->layerCount; i++) assert(((const XrCompositionLayerQuad*)e->layers[i])->subImage.swapchain == xr.mark.sc);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_LocateViews(XrSession s, const XrViewLocateInfo* li, XrViewState* st, u32 cap, u32* n, XrView* v) {
    (void)s;
    assert(cap == 2 && li->space == H(XrSpace, 3));
    assert(F.in_frame && !holds_lock());  // only the headset's thread asks, never the game's
    float head = F.head + (li->displayTime >= F.asked + 1000000 && F.asked ? F.moves : 0);  // the second question: a headset frame later
    F.asked = li->displayTime;
    st->viewStateFlags = F.untracked ? XR_VIEW_STATE_ORIENTATION_VALID_BIT : XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT;
    *n = 2;
    for (int e = 0; e < 2; e++) {
        float side = e ? 0.03f : -0.03f;
        v[e].pose = (XrPosef){{0, sinf(F.yaw / 2), 0, cosf(F.yaw / 2)}, {head + side * cosf(F.yaw), 0, -side * sinf(F.yaw)}};
        v[e].fov = (XrFovf){-0.9f, 0.8f, 0.7f, -0.8f};
    }
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_GetVulkanGraphicsRequirements2KHR(XrInstance i, XrSystemId s, XrGraphicsRequirementsVulkan2KHR* r) { (void)i, (void)s, (void)r; return XR_SUCCESS; }
static XrResult XRAPI_CALL f_CreateVulkanInstanceKHR(XrInstance i, const XrVulkanInstanceCreateInfoKHR* c, VkInstance* o, VkResult* r) {
    (void)i;
    assert(c->systemId == 5 && c->vulkanCreateInfo);
    *r = F.instance_vk_fails ? VK_ERROR_EXTENSION_NOT_PRESENT : VK_SUCCESS;
    *o = F.instance_vk_fails ? VK_NULL_HANDLE : H(VkInstance, 0xA);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_GetVulkanGraphicsDevice2KHR(XrInstance i, const XrVulkanGraphicsDeviceGetInfoKHR* g, VkPhysicalDevice* o) {
    (void)i;
    assert(g->vulkanInstance == H(VkInstance, 0xA));
    *o = H(VkPhysicalDevice, 0xB);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_CreateVulkanDeviceKHR(XrInstance i, const XrVulkanDeviceCreateInfoKHR* c, VkDevice* o, VkResult* r) {
    (void)i;
    if (F.asks) {
        PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)c->pfnGetInstanceProcAddr(H(VkInstance, 0xA), "vkGetDeviceProcAddr");
        g_submit = (PFN_vkQueueSubmit)gdpa(H(VkDevice, 0xD), "vkQueueSubmit");
        assert(g_submit && !gdpa(H(VkDevice, 0xD), "vkNothing"));
    }
    *r = VK_SUCCESS;
    *o = H(VkDevice, 0xD);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_GetInstanceProcAddr(XrInstance i, const char* name, PFN_xrVoidFunction* out) {
    (void)i;
    *out = NULL;
#define X(n) if (!strcmp(name, #n)) *out = (PFN_xrVoidFunction)f_##n;
#define f_xrGetSystem f_GetSystem
#define f_xrGetSystemProperties f_GetSystemProperties
#define f_xrDestroyInstance f_DestroyInstance
#define f_xrResultToString f_ResultToString
#define f_xrPollEvent f_PollEvent
#define f_xrEnumerateEnvironmentBlendModes f_EnumerateEnvironmentBlendModes
#define f_xrCreateSession f_CreateSession
#define f_xrDestroySession f_DestroySession
#define f_xrBeginSession f_BeginSession
#define f_xrEndSession f_EndSession
#define f_xrCreateReferenceSpace f_CreateReferenceSpace
#define f_xrEnumerateSwapchainFormats f_EnumerateSwapchainFormats
#define f_xrCreateSwapchain f_CreateSwapchain
#define f_xrDestroySwapchain f_DestroySwapchain
#define f_xrEnumerateSwapchainImages f_EnumerateSwapchainImages
#define f_xrAcquireSwapchainImage f_AcquireSwapchainImage
#define f_xrWaitSwapchainImage f_WaitSwapchainImage
#define f_xrReleaseSwapchainImage f_ReleaseSwapchainImage
#define f_xrWaitFrame f_WaitFrame
#define f_xrBeginFrame f_BeginFrame
#define f_xrEndFrame f_EndFrame
#define f_xrLocateViews f_LocateViews
#define f_xrGetVulkanGraphicsRequirements2KHR f_GetVulkanGraphicsRequirements2KHR
#define f_xrCreateVulkanInstanceKHR f_CreateVulkanInstanceKHR
#define f_xrGetVulkanGraphicsDevice2KHR f_GetVulkanGraphicsDevice2KHR
#define f_xrCreateVulkanDeviceKHR f_CreateVulkanDeviceKHR
    XR_FUNCS(X)
#undef X
    if (!strcmp(name, "xrCreateInstance")) *out = (PFN_xrVoidFunction)f_CreateInstance;
    return *out ? XR_SUCCESS : fake_actions(i, name, out);
}
void* dlopen(const char* name, int flags) { (void)flags; assert(strstr(name, "openxr_loader")); return F.no_loader ? NULL : &F; }
void* dlsym(void* h, const char* sym) { assert(h == &F && !strcmp(sym, "xrGetInstanceProcAddr")); return (void*)f_GetInstanceProcAddr; }

static void env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}
static void fresh(void) {
    memset(&xr, 0, sizeof xr);
    memset(&F, 0, sizeof F);
    memset(&V, 0, sizeof V);
    memset(&K, 0, sizeof K);
    memset(&in, 0, sizeof in);
    hand_over(NULL, NULL, 0);
    memset(&own, 0, sizeof own);
    g_submit = NULL;
    g_submits = 0;
    pose.tracked = 0; pose.told_ns = 0; pose.lag_ns = 0;
    atomic_store(&g_ready, 0);
    g_mids = g_mems = 0;
    memset(g_layout, 0, sizeof g_layout);
    g_said[0] = 0;
    g_blits = g_copies = 0;
}
static VkInstance made(void) {
    VkInstanceCreateInfo ci = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance inst = VK_NULL_HANDLE;
    int r = d1_xr_create_instance(f_gipa, &ci, &inst);
    assert(r == (inst != VK_NULL_HANDLE) && r == xr.on);
    return inst;
}
// everything d1_xr_start does but its thread: the test runs that one's steps itself
static void session(void) {
    assert(made());
    assert(d1_xr_physical(H(VkInstance, 0xA)) == H(VkPhysicalDevice, 0xB));
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    VkDevice dev = VK_NULL_HANDLE;
    assert(d1_xr_create_device(f_gipa, H(VkPhysicalDevice, 0xB), &dci, &dev) && dev == H(VkDevice, 0xD));
    xr.width = d1_vr_env("D1_VR_SCREEN_WIDTH", 3.0f, 0.5f, 20.0f);
    xr.dist = d1_vr_env("D1_VR_SCREEN_DISTANCE", 2.5f, 0.5f, 20.0f);
    int locked = queue_enter();
    assert(session_make(H(VkInstance, 0xA), H(VkPhysicalDevice, 0xB), dev, 3));
    queue_leave(locked);
    d1_xrin_attach(xr.inst, xr.session);
}
static void event(XrSessionState s) { F.events[F.nev++] = s; }
static int g_plain;
static int g_eyes;  // the game's picture has one for each eye
static int g_with_panel;
static int present_tag(u32 w, u32 h, u32 tag) {  // as vk.c does: a window half the size of the game's picture
    pthread_mutex_lock(&g_lock);
    g_locked = 1;
    g_layout[WINDOW] = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    g_layout[GAME] = VK_IMAGE_LAYOUT_GENERAL;
    D1XrPicture p = {.win = H(VkImage, WINDOW), .win_size = {w, h}, .pic = H(VkImage, GAME), .layout = VK_IMAGE_LAYOUT_GENERAL,
                     .w = w * 2, .h = h * 2, .tag = tag, .plain = g_plain, .eyes = g_eyes};
    g_layout[PANEL] = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    if (tag && g_with_panel && (g_eyes || d1_vr_eye(tag))) p.hud = H(VkImage, PANEL), p.hud_w = 1600, p.hud_h = 900, p.hud_width = 2 * 1.4f * tanf(0.5235988f), p.hud_dist = 1.4f;
    int r = d1_xr_record(H(VkCommandBuffer, 9), &p);
    assert(g_layout[WINDOW] == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && g_layout[GAME] == VK_IMAGE_LAYOUT_GENERAL);  // as vk.c goes on with them
    d1_xr_submitted();
    g_locked = 0;
    pthread_mutex_unlock(&g_lock);
    return r;
}
static int present(u32 w, u32 h) { return present_tag(w, h, 0); }

static void test_not_available(void) {
    fresh();
    env("D1_VR", "0");
    assert(!made() && !g_said[0]);  // off: not a word, and the loader isn't touched
    assert(!present(1280, 720) && !d1_xr_physical(H(VkInstance, 1)));
    env("D1_VR", "1");
    fresh(); F.no_loader = 1;         assert(!made() && said("loader is missing"));
    fresh(); F.no_runtime = 1;        assert(!made() && said("xrCreateInstance answered"));
    fresh(); F.no_headset = 1;        assert(!made() && said("no headset is connected") && !xr.inst);
    fresh(); F.instance_vk_fails = 1; assert(!made() && said("could not make a Vulkan instance"));
    fresh();
    assert(made());
    d1_xr_off("a test");
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    VkDevice dev;
    assert(!d1_xr_create_device(NULL, NULL, &dci, &dev) && !d1_xr_physical(H(VkInstance, 0xA)) && !present(1280, 720));
}

static void test_picture(int asks) {
    fresh();
    F.asks = asks;
    session();
    assert(!present(1920, 1080) && !F.chains);  // the headset hasn't asked for pictures yet
    event(XR_SESSION_STATE_READY);
    assert(pump_events() && F.begun == 1);
    assert(headset_frame() && F.frames == 1 && F.layers == 0);  // nothing to show yet
    assert(!present(1920, 1080) && headset_frame() && F.chains == 1 && F.layers == 0);  // the headset's thread makes the screen
    assert(present(1920, 1080) && !released() && g_blits == 1 && g_blit_from == H(VkImage, WINDOW) && g_copies == 1);
    assert(F.chain.width == 1920 && F.chain.height == 1080 && F.chain.format == VK_FORMAT_B8G8R8A8_SRGB);
    assert(g_mid_ci.format == VK_FORMAT_B8G8R8A8_UNORM);  // no colour conversion on the way
    assert(headset_frame() && released() == 1 && F.layers == 1);
    assert(!asks || g_submits > 5);
    assert(F.quad.size.width == 3.0f && fabsf(F.quad.size.height - 3.0f * 1080 / 1920) < 1e-5f && F.quad.pose.position.z == -2.5f);

    // the headset still reads the image: the game's presents go on, and the image isn't acquired twice
    F.wait = XR_TIMEOUT_EXPIRED;
    assert(present(1920, 1080) && headset_frame() && released() == 2);  // the image that was free already
    assert(!present(1920, 1080) && !present(1920, 1080) && headset_frame() && acquired() && released() == 2);
    assert(F.layers == 1);  // the last picture stays up
    F.wait = XR_SUCCESS;
    assert(headset_frame() && present(1920, 1080) && headset_frame() && released() == 3);
    // a game faster than the headset: the newest picture is the one that is shown, and none is refused
    assert(present(1920, 1080) && present(1920, 1080) && present(1920, 1080) && headset_frame() && released() == 4);
    assert(present(1920, 1080));  // and there is a free image straight after, before the next headset frame

    // a new window size: a new screen, no larger than the headset takes, the old one freed
    assert(!present(3840, 2160) && headset_frame() && present(3840, 2160) && F.chains == 1 && F.chain.width == 2048 && F.chain.height == 1152 && g_mids == 1 && g_mems == 1);
    assert(g_blit.srcOffsets[1].x == 3840 && g_blit.dstOffsets[1].x == 2048);
    assert(!present(0, 0) && F.chains == 1);  // minimised

    // the window has only the game's picture in it, and that is larger: it is what the screen shows, unless a panel is open
    g_plain = 1;
    assert(!present(960, 540) && headset_frame() && present(960, 540) && F.chain.width == 1920 && F.chain.height == 1080 && g_blit_from == H(VkImage, GAME));
    g_plain = 0;
    assert(!present(960, 540) && headset_frame() && present(960, 540) && F.chain.width == 960 && g_blit_from == H(VkImage, WINDOW));
    assert(!present(3840, 2160) && headset_frame() && present(3840, 2160));

    // taken off, and put on again
    event(XR_SESSION_STATE_STOPPING);
    assert(pump_events() && F.ended == 1);
    int before = released();
    assert(!present(3840, 2160) && released() == before);
    event(XR_SESSION_STATE_READY);
    assert(pump_events() && F.begun == 2 && present(3840, 2160));
    event(XR_SESSION_STATE_EXITING);
    assert(!pump_events());
    screen_free(&xr.flat);
    screen_free(&xr.eyes);
    assert(!F.chains && !g_mids && !g_mems);
}

// The head moves, and the headset's thread has seen it
static void look(float x) {
    F.head = x;
    F.in_frame = 1;
    F.asked = 0;
    head_publish(1234, 11000000);
    F.in_frame = 0;
}
// One frame of a made-up game, through the camera code: what vk.c would be told about it
static u32 draw(void) {
    D1VrCam c = {{10, 20, 30}, {1, 0, 0}, {0, 0, 1}, 1.2f, 1.0f}, aim;
    float shift[3], m[16] = {0};
    u32 tag = d1_vr_view(&c, 0, 0, 1, &aim, shift);
    m[0] = 1 / tanf(c.fov / 2);
    m[5] = m[0] * 16 / 9;
    d1_vr_projection(tag, c.fov, m);
    return tag;
}

static void test_stereo(void) {
    fresh();
    env("D1_VR", "2");
    env("D1_VR_DOT", "0");  // test_mark has it
    env("D1_VR_HINTS", "0");
    session();
    d1_vr_ready(1);
    D1VrHead h;
    u32 l0, r0;
    assert(!headset_eyes(&h));  // no headset frame yet: nothing to aim at
    event(XR_SESSION_STATE_READY);
    assert(pump_events() && !headset_eyes(&h) && headset_frame() && headset_eyes(&h) && F.asked >= 1234 && F.asked < 1234 + 100000001);
    assert(h.eye[0].pos[0] == -0.03f && h.eye[1].pos[0] == 0.03f && h.tan[0][0] < 0 && h.tan[0][1] > 0 && h.tan[0][2] > 0 && h.tan[0][3] < 0);
    assert(!draw());  // the projection is learnt from this one
    assert(!present(960, 540) && headset_frame() && present(960, 540) && headset_frame() && F.layers == 1 && !F.stereo);  // so it is on the flat screen
    l0 = draw(); r0 = draw();
    assert(!present_tag(960, 540, l0) && !present_tag(960, 540, r0) && headset_frame() && !F.stereo);  // the eyes' screen is made
    look(0.1f);
    u32 l = draw();
    look(0.2f);
    u32 r = draw();
    int flat = released();
    g_blits = 0;
    assert(l && r == l + 1 && !present_tag(960, 540, l) && released() == flat);  // half a pair is kept back
    assert(headset_frame() && !F.stereo);
    assert(g_blit_from == H(VkImage, GAME) && g_blit.srcOffsets[1].x == 1920 && g_blit.dstOffsets[0].x == 0);
    assert(present_tag(960, 540, r) && released() == flat && g_blits == 2);
    assert(F.chain.width == 2048 && F.chain.height == 576 && g_blit.dstOffsets[0].x == 1024 && g_blit.dstOffsets[1].x == 2048);  // side by side, as large as fits
    assert(headset_frame() && released() == flat + 1 && !F.layers && xr.blink.until > xr_now());  // dark for a blink first
    xr.blink.until = 0;
    assert(headset_frame() && released() == flat + 1 && F.stereo && F.layers == 1);
    // shown from where it was drawn, not from where the head is now; each eye its own half, at the angles really drawn
    assert(fabsf(F.view[0].pose.position.x - 0.07f) < 1e-6f && fabsf(F.view[1].pose.position.x - 0.13f) < 1e-6f);
    assert(F.view[0].subImage.imageRect.offset.x == 0 && F.view[1].subImage.imageRect.offset.x == 1024 && F.view[1].subImage.imageRect.extent.width == 1024);
    assert(F.view[0].fov.angleRight >= 0.9f && F.view[0].fov.angleUp >= 0.8f && F.view[0].fov.angleLeft == -F.view[0].fov.angleRight &&
           F.view[0].fov.angleDown == -F.view[0].fov.angleUp && F.view[0].fov.angleRight > F.view[0].fov.angleUp);
    // The window keeps the left eye, whichever is drawn, busy headset or not: the middle of it, in the window's shape
    assert(g_window == 2 && g_shown.srcOffsets[0].x >= 0 && g_shown.srcOffsets[1].x <= 1024 && g_shown.dstOffsets[1].x == 960 && g_shown.dstOffsets[1].y == 540);
    {
        const float* t = xr.left_tan;
        float x = (float)(g_shown.srcOffsets[1].x - g_shown.srcOffsets[0].x) / 1024 * (t[1] - t[0]);
        float y = (float)(g_shown.srcOffsets[1].y - g_shown.srcOffsets[0].y) / 576 * (t[2] - t[3]);
        assert(fabsf(x / y - 960.0f / 540) < 0.02f);
    }
    int shown;
    for (int way = WIN_FULL; way <= WIN_EYES; way++) {
        xr.window = way;
        l = draw(); r = draw();
        int n = g_window;
        assert(headset_frame());
        present_tag(960, 540, l); present_tag(960, 540, r);
        assert(g_window == n + (way == WIN_FULL ? 2 : 0) && (way == WIN_EYES || (g_shown.srcOffsets[0].y == 0 && g_shown.srcOffsets[1].y == 576)));
    }
    // both eyes side by side, in the right half the right eye's half of the picture. While only the left eye is drawn the window shows the last pair
    // again, not that eye alone: in a recording every second picture was a single one.
    xr.window = WIN_PAIR;
    l = draw(); r = draw();
    shown = g_window;
    assert(headset_frame() && !present_tag(960, 540, l) && g_window == shown + 1 && g_shown_n == 2 && present_tag(960, 540, r) && g_window == shown + 2 && g_shown_n == 2);
    assert(g_shown.srcOffsets[0].x >= 1024 && g_shown.srcOffsets[1].x <= 2048 && g_shown.dstOffsets[0].x == 480 && g_shown.dstOffsets[1].x == 960);
    xr.window = WIN_LEFT;
    assert(headset_frame());
    // eyes of two different pairs never meet, and a busy headset costs a pair, not a wait
    l = draw(); r = draw();
    u32 l2 = draw(), r2 = draw();
    flat = released();
    assert(!present_tag(960, 540, l) && !present_tag(960, 540, r2) && !present_tag(960, 540, r) && released() == flat);
    F.wait = XR_TIMEOUT_EXPIRED;
    l = draw(); r = draw();
    assert(!present_tag(960, 540, l) && present_tag(960, 540, r) && headset_frame() && released() == flat + 1);
    l = draw(); r = draw();
    shown = g_window;
    assert(!present_tag(960, 540, l) && !present_tag(960, 540, r) && headset_frame() && released() == flat + 1 && F.stereo);
    assert(g_window == shown + 2);
    F.wait = XR_SUCCESS;
    // two pairs before the headset's next frame: the newer one, with its own head pose
    assert(headset_frame());
    look(0.3f);
    l = draw(); r = draw();
    look(0.5f);
    l2 = draw(); r2 = draw();
    assert(!present_tag(960, 540, l) && present_tag(960, 540, r));
    look(0.9f);
    assert(!present_tag(960, 540, l2) && present_tag(960, 540, r2) && headset_frame() && released() == flat + 2);
    assert(fabsf(F.view[0].pose.position.x - 0.47f) < 1e-6f);
    // a menu: after a few flat pictures the flat screen, and stereo again with the next pair
    assert(!present(960, 540) && !present(960, 540) && headset_frame() && F.stereo);
    assert(present(960, 540) && headset_frame() && !F.layers);
    xr.blink.until = 0;
    assert(headset_frame() && !F.stereo && F.layers == 1);
    l = draw(); r = draw();
    assert(!present_tag(960, 540, l) && headset_frame() && !F.stereo && F.layers == 1 && present_tag(960, 540, r) && headset_frame() && !F.layers);
    xr.blink.until = 0;
    assert(headset_frame() && F.stereo);
    // an eye the game didn't draw as told has no projection: its pair isn't shown
    D1VrCam c = {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}, 1.2f, 1.0f}, aim;
    float shift[3];
    l = d1_vr_view(&c, 0, 0, 1, &aim, shift); r = draw();
    assert(l && !present_tag(960, 540, l) && !present_tag(960, 540, r));
    // between two headset frames the head goes on as the headset says it will; a thread that is stuck says nothing any more
    F.moves = 0.1f;
    look(0);
    u64 told = pose.told_ns;
    float before = h.eye[0].pos[0];
    pose.told_ns = xr_now() - 5500000;
    assert(headset_eyes(&h) && h.eye[0].pos[0] >= -0.03f + 0.05f && h.eye[0].pos[0] < -0.03f + 0.2f + 1e-6f && h.eye[0].pos[0] != before);
    pose.told_ns = xr_now() - 100000000;
    assert(headset_eyes(&h) && fabsf(h.eye[0].pos[0] - (-0.03f + 0.2f)) < 1e-6f);  // but no further than two frames
    pose.told_ns = xr_now() - 600000000;
    assert(!headset_eyes(&h));
    pose.told_ns = told;
    F.moves = 0;
    F.untracked = 1;
    look(0);
    assert(!headset_eyes(&h) && !draw());
    F.untracked = 0;
    screen_free(&xr.flat);
    screen_free(&xr.eyes);
    assert(!F.chains && !g_mids && !g_mems);
    env("D1_VR", "1");
}

static void hold_stick_click(void) {
    int before = K.buzz[1].given;
    fake_push(FAKE_R "input/thumbstick/click", 1, 0);
    assert(headset_frame());
    in.pad.r3_at -= D1VP_RECENTER_MS;  // the while it takes
    assert(headset_frame() && K.buzz[1].given == before + 1);
    fake_all_up();
    assert(headset_frame());
}

static void test_controllers(void) {
    fresh();
    K.has_plus = 1;
    session();
    PadState p;
    assert(K.attached && said("controls ready: Oculus Touch, Touch Plus") && !d1_xrin_get(&p));
    K.holds = FAKE_PLUS;
    event(XR_SESSION_STATE_READY);
    assert(pump_events() && !K.syncs && headset_frame() && K.syncs == 1 && d1_xrin_get(&p) && !p.buttons);
    fake_push(FAKE_R "input/a/click", 1, 0);
    assert(headset_frame() && K.syncs == 2 && d1_xrin_get(&p) && p.buttons == D1VP_CROSS);  // once a headset frame
    fake_all_up();
    // the hands, in the room the head is in and for the moment the head is taken for
    D1VrHands two;
    K.at[1] = (XrPosef){{0, 0, 0, 1}, {0.2f, -0.3f, -0.4f}};
    pose.lag_ns = 30000000;
    assert(headset_frame() && d1_xrin_hands(&two) && two.gun == 1 && two.hand[1].placed && two.hand[1].grip.pos[1] == -0.3f && !two.hand[0].placed);
    assert(two.time >= 1234 + 30000000 && two.time < 1234 + 30000000 + 25000000 && K.located_in == H(XrSpace, 3));
    pose.lag_ns = 0;
    assert(!present(1920, 1080) && headset_frame() && present(1920, 1080) && headset_frame() && F.quad.pose.position.z == -2.5f && F.quad.pose.orientation.w == 1);

    // recentred: the screen is as far ahead of where the player is and faces now, upright
    F.head = 1;
    F.yaw = 1.5707963f;  // to the left: -x
    hold_stick_click();
    const XrPosef* q = &F.quad.pose;
    assert(fabsf(q->position.x - (1 - 2.5f)) < 1e-4f && fabsf(q->position.z) < 1e-4f && fabsf(q->position.y) < 1e-6f);
    assert(fabsf(q->orientation.y - 0.70710678f) < 1e-4f && fabsf(q->orientation.w - 0.70710678f) < 1e-4f && !q->orientation.x && !q->orientation.z);
    F.untracked = 1;
    F.head = 5;
    hold_stick_click();  // the headset doesn't know where it is: the screen stays
    assert(headset_frame() && fabsf(q->position.x - (1 - 2.5f)) < 1e-4f);
    F.untracked = 0;
    // the headset's own recentre moves the room itself: the player is in its middle then
    F.head = F.yaw = 0;
    F.space_moved = 1;
    g_recentred = 0;
    assert(pump_events() && headset_frame() && q->position.x == 0 && q->position.z == -2.5f && q->orientation.w == 1 && g_recentred == 1);

    // a runtime without actions: the game is in the headset all the same
    d1_xrin_stop();
    assert(headset_frame() && !d1_xrin_get(&p));
    screen_free(&xr.flat);
    fresh();
    K.no_actions = 1;
    session();
    event(XR_SESSION_STATE_READY);
    assert(said("no controllers") && pump_events() && headset_frame() && !present(1920, 1080) && headset_frame() && present(1920, 1080) && headset_frame() && F.layers == 1 && !d1_xrin_get(&p));
    screen_free(&xr.flat);
}

// The screen bent round the player: where the flat one is, as wide to the eye; and both come along when the player turns away
static void frames(float seconds) { for (float t = 0; t < seconds; t += 1 / 90.0f) assert(headset_frame()); }
static float screen_yaw(void) {
    const XrPosef* p = F.curved ? &F.bent.pose : &F.quad.pose;
    assert(!p->orientation.x && !p->orientation.z);
    return 2 * atan2f(p->orientation.y, p->orientation.w);
}
static void test_curve(void) {
    static const struct { int offered; const char* curve; int bent; } how[] = {{1, "", 1}, {0, "", 0}, {1, "0", 0}, {1, "1", 1}};
    for (int k = 0; k < 4; k++) {
        env("D1_VR_CURVE", how[k].curve);
        fresh();
        K.has_curve = how[k].offered;
        K.has_plus = k & 1;
        F.step = 11111111;
        F.head = 0.3f;
        F.yaw = 0.5f;  // where the player looks when it comes up, not where the room began
        session();
        assert(xr.curve == how[k].bent && said("is flat") == (!how[k].offered && k == 1));
        event(XR_SESSION_STATE_READY);
        assert(pump_events() && headset_frame() && !present(960, 540) && headset_frame() && present(960, 540) && headset_frame() && F.layers == 1);
        assert(F.curved == how[k].bent && fabsf(screen_yaw() - 0.5f) < 1e-4f);
        if (F.curved) {
            const XrCompositionLayerCylinderKHR* b = &F.bent;
            assert(fabsf(b->pose.position.x - 0.3f) < 1e-5f && b->pose.position.y == 0 && fabsf(b->pose.position.z) < 1e-5f);  // about the player
            assert(b->radius == 2.5f && fabsf(b->centralAngle - 2 * atanf(1.5f / 2.5f)) < 1e-6f && fabsf(b->aspectRatio - 16 / 9.0f) < 1e-5f);
            assert(b->subImage.swapchain == xr.flat.sc && b->subImage.imageRect.extent.width == 960 && b->subImage.imageRect.extent.height == 540 && !b->layerFlags);
        } else {
            const XrVector3f* p = &F.quad.pose.position;
            assert(fabsf(p->x - (0.3f - 2.5f * sinf(0.5f))) < 1e-4f && fabsf(p->z + 2.5f * cosf(0.5f)) < 1e-4f && F.quad.size.width == 3);
        }
        F.yaw = 0.9f;                  // looking about, up to the screen's edge
        frames(2);
        assert(fabsf(screen_yaw() - 0.5f) < 1e-4f && !said("comes round"));
        F.yaw = 2.4f;                  // turned away: it waits, and comes
        frames(0.4f);
        assert(fabsf(screen_yaw() - 0.5f) < 1e-4f);
        frames(2.5f);
        assert(fabsf(screen_yaw() - 2.4f) < 0.06f && said("comes round"));
        if (F.curved) assert(fabsf(F.bent.pose.position.x - 0.3f) < 0.01f);
        // the headset's own recentre is told before it happens: only then the head's new pose counts
        F.space_moved = 1;
        F.moves_at = 1234 + F.now + 5 * F.step;
        assert(pump_events());
        float before = screen_yaw();
        for (int i = 0; i < 4; i++) { assert(headset_frame()); assert(fabsf(screen_yaw() - before) < 1e-3f); }
        F.yaw = 0.1f;
        F.head = 0;
        assert(headset_frame() && fabsf(screen_yaw() - 0.1f) < 1e-4f);
        // taken off and put on again, turned round
        event(XR_SESSION_STATE_STOPPING);
        event(XR_SESSION_STATE_READY);
        F.yaw = -2;
        assert(pump_events() && headset_frame() && fabsf(screen_yaw() + 2) < 1e-4f);
        screen_free(&xr.flat);
    }
    // a wide one: its edge is 50 degrees to the side, and looking there is looking at it
    env("D1_VR_CURVE", "");
    env("D1_VR_SCREEN_WIDTH", "6");
    fresh();
    K.has_curve = 1;
    F.step = 11111111;
    session();
    event(XR_SESSION_STATE_READY);
    assert(pump_events() && headset_frame() && !present(960, 540) && headset_frame() && present(960, 540) && headset_frame());
    F.yaw = 0.8f;
    frames(3);
    assert(F.curved && screen_yaw() == 0);
    F.yaw = 1;
    frames(3);
    assert(fabsf(screen_yaw() - 1) < 0.06f);
    screen_free(&xr.flat);
    env("D1_VR_SCREEN_WIDTH", "");
    // it can stay where it is; recentring brings it all the same
    env("D1_VR_FOLLOW", "0");
    env("D1_VR_CURVE", "");
    fresh();
    K.has_curve = 1;
    K.holds = FAKE_TOUCH;
    F.step = 11111111;
    session();
    event(XR_SESSION_STATE_READY);
    assert(pump_events() && headset_frame() && !present(960, 540) && headset_frame() && present(960, 540) && headset_frame());
    F.yaw = 2;
    frames(3);
    assert(F.curved && screen_yaw() == 0);
    hold_stick_click();
    assert(fabsf(screen_yaw() - 2) < 1e-4f);
    screen_free(&xr.flat);
    env("D1_VR_FOLLOW", "");
}

// Where the gun points: a second layer over the pair, and only over the pair
static void test_mark(void) {
    screen_free(&xr.flat);
    env("D1_VR", "2");
    for (int off = 0; off < 2; off++) {
        env("D1_VR_DOT", off ? "0" : "");
        env("D1_VR_HINTS", off ? "0" : "");
        fresh();
        d1_vr_hand_source(d1_xrin_hands);
        session();
        d1_vr_ready(1);
        K.holds = FAKE_TOUCH;
        K.at[1] = (XrPosef){{0, 0, 0, 1}, {0.2f, -0.3f, -0.4f}};
        event(XR_SESSION_STATE_READY);
        assert(pump_events() && headset_frame() && !draw());
        g_clears = 0;
        for (int i = 0; i < 4; i++) {
            u32 l = draw(), r = draw();
            present_tag(960, 540, l);
            present_tag(960, 540, r);
            assert(headset_frame());
        }
        assert(F.stereo && F.layers == 1 && g_clears == (off ? 0 : MARK_KINDS));  // filled once; the gun isn't in the hand yet
        d1_vr_gun(1, (D1VrKick){0, 0}, 10);
        assert(headset_frame() && F.stereo && F.layers == 1 + !off);
        if (off) continue;
        // 10 metres from the muzzle, which is 30 cm before the hand; the aim pose is 5 cm before the grip
        assert(fabsf(F.mark.pose.position.x - 0.2f) < 1e-5f && fabsf(F.mark.pose.position.y + 0.3f) < 1e-5f && fabsf(F.mark.pose.position.z + 10.75f) < 1e-4f);
        assert(F.mark.size.width > 0.05f && F.mark.size.width < 0.08f && F.mark.eyeVisibility == XR_EYE_VISIBILITY_BOTH && F.mark.layerFlags);
        K.at[1].position.x = 0.5f;  // with the newest hand, not the one of the last picture
        assert(headset_frame() && fabsf(F.mark.pose.position.x - 0.5f) < 1e-5f && g_clears == MARK_KINDS);
        // what the hands reach for: a magazine and a holster, each in its colour, and where the gun points over them
        assert(F.mark.subImage.imageRect.offset.x == 1 && g_with_head);
        g_hint[0] = (D1VrCarryMark){.at = {{1, 2, 3}, {0, 0, 0, 1}}, .w = 0.03f, .h = 0.1f, .look = D1VC_MAGAZINE_NEAR};
        g_hint[1] = (D1VrCarryMark){.at = {{0, 0, 0}, {0, 0, 0, 1}}, .w = 0.05f, .h = 0.05f, .look = D1VC_PLACE};
        g_hints = 2;
        assert(headset_frame() && F.layers == 4 && F.mark.subImage.imageRect.offset.x == 1 && F.hint.pose.position.z == 3 && F.hint.size.height == 0.1f);
        assert(F.hint.subImage.imageRect.offset.x == (1 + D1VC_MAGAZINE_NEAR) * MARK_PX + 1 && F.hint.subImage.imageRect.extent.width == MARK_PX - 2);
        g_hints = 0;
        K.at[1].orientation.w = 0;
        assert(headset_frame() && F.layers == 1);  // the hand isn't seen
        K.at[1].orientation.w = 1;
        d1_vr_gun(0, (D1VrKick){0, 0}, 0);
        assert(headset_frame() && F.layers == 1);  // the head aims
        d1_vr_gun(1, (D1VrKick){0, 0}, 0);
        assert(headset_frame() && F.layers == 1);  // sprinting: the gun is in the hand, but doesn't aim
        d1_vr_gun(1, (D1VrKick){0, 0}, 10);
        F.yaw = 1.2f;                              // (the player has turned round in the room meanwhile)
        for (int i = 0; i < 4; i++) { present(960, 540); assert(headset_frame()); }
        assert(!F.layers);                         // a menu: dark for a blink, the mark with it
        xr.blink.until = 0;
        assert(headset_frame() && !F.stereo && F.layers == 1);
        assert(fabsf(screen_yaw() - 1.2f) < 1e-4f);  // and it comes up before them
        for (int i = 0; i < 4; i++) {
            u32 l = draw(), r = draw();
            present_tag(960, 540, l);
            present_tag(960, 540, r);
            assert(headset_frame());
        }
        assert(xr.stereo);
        F.yaw = -1;                                // the next one too, not where the last one was
        for (int i = 0; i < 4; i++) { present(960, 540); assert(headset_frame()); }
        xr.blink.until = 0;
        assert(headset_frame() && !F.stereo && F.layers == 1 && fabsf(screen_yaw() + 1) < 1e-4f);
    }
    screen_free(&xr.flat);
    screen_free(&xr.eyes);
    screen_free(&xr.mark);
    d1_vr_hand_source(NULL);
    env("D1_VR_DOT", "");
    env("D1_VR_HINTS", "");
}

// The interface's panel: over the pair it was drawn for, see-through, before the player and coming along; the marks over it
static float panel_yaw(void) {
    assert(F.panel);
    const XrQuaternionf* q = F.panel == 2 ? &F.panel_bent.pose.orientation : &F.panel_flat.pose.orientation;
    return atan2f(2 * (q->x * q->z + q->w * q->y), 1 - 2 * (q->x * q->x + q->y * q->y));
}
static void pairs(int n) {
    for (int i = 0; i < n; i++) {
        u32 l = draw(), r = draw();
        present_tag(960, 540, l);
        present_tag(960, 540, r);
        assert(headset_frame());
    }
}
static void test_panel(void) {
    env("D1_VR", "2");
    env("D1_VR_DOT", "");
    env("D1_VR_HINTS", "0");
    for (int curve = 0; curve < 2; curve++) {
        fresh();
        K.has_curve = curve;
        K.holds = FAKE_TOUCH;
        K.at[1] = (XrPosef){{0, 0, 0, 1}, {0.2f, -0.3f, -0.4f}};
        d1_vr_hand_source(d1_xrin_hands);
        session();
        d1_vr_ready(1);
        event(XR_SESSION_STATE_READY);
        assert(pump_events() && headset_frame() && !draw());
        F.step = 11111111;
        F.yaw = 0.4f;
        g_with_panel = 0;
        pairs(4);
        assert(F.stereo && F.layers == 1 && !F.panel && !xr.hud.sc);  // none drawn: none made
        g_with_panel = 1;
        g_panels = 0;
        pairs(4);
        assert(F.stereo && F.layers == 2 && F.panel == 1 + curve && g_panels >= 2 && said("the interface hangs before the player"));
        assert(fabsf(panel_yaw() - 0.4f) < 1e-4f);
        const float down = 8 * 0.017453292f;
        if (curve) {
            const XrCompositionLayerCylinderKHR* p = &F.panel_bent;
            assert(p->layerFlags == XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT && p->radius == 1.4f && fabsf(p->centralAngle - 1.0471976f) < 1e-5f && fabsf(p->aspectRatio - 16 / 9.0f) < 1e-5f);
            assert(fabsf(p->pose.position.x) < 1e-5f && !p->pose.position.y && p->subImage.imageRect.extent.width == 1600);  // about the head
        } else {
            const XrVector3f* p = &F.panel_flat.pose.position;
            assert(F.panel_flat.layerFlags == XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT && fabsf(p->y + 1.4f * sinf(down)) < 1e-4f);
            assert(fabsf(p->x + 1.4f * cosf(down) * sinf(0.4f)) < 1e-4f && fabsf(F.panel_flat.size.width / F.panel_flat.size.height - 16 / 9.0f) < 1e-4f);
        }
        d1_vr_gun(1, (D1VrKick){0, 0}, 10);
        assert(headset_frame() && F.layers == 3 && F.panel && fabsf(F.mark.pose.position.x - 0.2f) < 1e-5f);  // the mark over it
        // looking about it stays; turned away it comes, and with a new pair or without
        F.yaw = 0.7f;
        pairs(100);
        assert(fabsf(panel_yaw() - 0.4f) < 1e-4f);
        F.yaw = 1.8f;
        for (int i = 0; i < 260; i++) assert(headset_frame());
        assert(fabsf(panel_yaw() - 1.8f) < 0.06f && said("turned away from the interface"));
        // the headset still reads all of its images: the last picture stays up
        F.wait = XR_TIMEOUT_EXPIRED;
        assert(headset_frame() && headset_frame() && F.panel);
        F.wait = XR_SUCCESS;
        assert(headset_frame());
        // a pair without one (the game shows none, or draws it into the picture again)
        g_with_panel = 0;
        pairs(2);
        assert(F.stereo && !F.panel);
        g_with_panel = 1;
        pairs(2);
        assert(F.panel);
        // a menu is all on the flat screen; after it the panel is where the player looks by then
        for (int i = 0; i < 4; i++) { present(960, 540); assert(headset_frame()); }
        xr.blink.until = 0;
        assert(headset_frame() && !F.stereo && F.layers == 1 && !F.panel);
        F.yaw = -2;
        pairs(3);
        xr.blink.until = 0;
        assert(headset_frame() && F.stereo && F.panel && fabsf(panel_yaw() + 2) < 1e-4f);
        F.yaw = 1;
        hold_stick_click();  // recentred
        assert(F.panel && fabsf(panel_yaw() - 1) < 1e-4f);
        screen_free(&xr.flat);
        screen_free(&xr.eyes);
        screen_free(&xr.hud);
        screen_free(&xr.mark);
        d1_vr_gun(0, (D1VrKick){0, 0}, 0);
    }
    g_with_panel = 0;
    d1_vr_hand_source(NULL);
    env("D1_VR_HINTS", "");
}

// D1_VR=3: each present has the whole pair, one eye in each layer of the game's picture
static void test_both(void) {
    fresh();
    env("D1_VR", "3");
    env("D1_VR_DOT", "0");  // (its picture would count among the released)
    env("D1_VR_HINTS", "0");
    session();
    d1_vr_both_eyes(1, "");
    d1_vr_ready(1);
    event(XR_SESSION_STATE_READY);
    assert(pump_events() && headset_frame() && !draw());
    g_eyes = 1;
    u32 a = draw();
    assert(a && !d1_vr_eye(a) && !present_tag(960, 540, a) && headset_frame() && !F.stereo);  // the eyes' screen is made
    look(0.1f);
    u32 b = draw();
    look(0.3f);
    int before = released();
    g_blits = 0;
    assert(d1_vr_pair(b) == d1_vr_pair(a) + 1 && !d1_vr_eye(b) && present_tag(960, 540, b) && g_blits == 2);
    assert(g_blit_before.srcSubresource.baseArrayLayer == 0 && g_blit_before.dstOffsets[0].x == 0 && g_blit_before.dstOffsets[1].x == 1024 &&
           g_blit.srcSubresource.baseArrayLayer == 1 && g_blit.dstOffsets[0].x == 1024 && g_blit.dstOffsets[1].x == 2048 && g_blit.dstSubresource.baseArrayLayer == 0);
    assert(headset_frame() && released() == before + 1 && F.stereo);
    assert(fabsf(F.view[0].pose.position.x - 0.07f) < 1e-6f && fabsf(F.view[1].pose.position.x - 0.13f) < 1e-6f);  // both from the one pose it was drawn for
    // a pair with every present, not with every second
    for (int i = 0; i < 5; i++) assert(present_tag(960, 540, draw()) && headset_frame() && released() == before + 2 + i);
    // the window shows the left eye, or both, also while the headset has no free image
    F.wait = XR_TIMEOUT_EXPIRED;
    assert(headset_frame());
    for (int way = 0; way < 2; way++) {
        xr.window = way ? WIN_PAIR : WIN_LEFT;
        int n = g_window;
        present_tag(960, 540, draw());
        present_tag(960, 540, draw());
        assert(g_window == n + 2 && g_shown_n == 1u + (u32)way);
    }
    F.wait = XR_SUCCESS;
    xr.window = WIN_LEFT;
    assert(headset_frame());
    // the world still has holes: flat, and in stereo with the first frame after that
    for (int i = 0; i < 5; i++) {  // (the headset's thread makes the flat screen when the first such picture asks for it)
        u32 tag = draw();
        atomic_store(&g_settling, 1);
        present_tag(960, 540, tag);
        assert(headset_frame() && F.stereo == (i < 2));
    }
    xr.blink.until = 0;  // (dark for a blink at the change)
    assert(headset_frame() && !F.stereo && F.layers == 1);
    atomic_store(&g_settling, 0);
    assert(present_tag(960, 540, draw()) && headset_frame() && !F.layers);
    xr.blink.until = 0;
    assert(headset_frame() && F.stereo && F.layers == 1);
    // the interface's panel comes with each of them
    g_with_panel = 1;
    for (int i = 0; i < 4; i++) assert(present_tag(960, 540, draw()) && headset_frame());
    assert(F.stereo && F.layers == 2 && F.panel);
    g_with_panel = 0;
    assert(present_tag(960, 540, draw()) && headset_frame() && F.layers == 1);
    // the renderer has no picture for each eye after all (its first frames): flat, not half a pair
    g_eyes = 0;
    for (int i = 0; i < 2; i++) assert(!present_tag(960, 540, draw()));
    present_tag(960, 540, draw());
    assert(headset_frame() && !F.stereo && !F.untracked);
    d1_vr_both_eyes(0, "");
    env("D1_VR_DOT", "");
    env("D1_VR_HINTS", "");
    screen_free(&xr.flat);
    screen_free(&xr.eyes);
    screen_free(&xr.hud);
    env("D1_VR", "1");
}

static void test_choices(void) {
    fresh();
    F.rgba_only = 1;
    env("D1_VR_SCREEN_WIDTH", "4.5");
    env("D1_VR_SCREEN_DISTANCE", "near");
    session();
    assert(xr.format == VK_FORMAT_R8G8B8A8_SRGB && xr.raw == VK_FORMAT_R8G8B8A8_UNORM);  // the blit reorders the channels
    assert(xr.width == 4.5f && xr.dist == 2.5f && said("D1_VR_SCREEN_DISTANCE=near"));
    env("D1_VR_SCREEN_WIDTH", "");
    env("D1_VR_SCREEN_DISTANCE", "");
    fresh();
    F.no_format = 1;
    assert(made());
    int locked = queue_enter();
    assert(!session_make(H(VkInstance, 0xA), H(VkPhysicalDevice, 0xB), H(VkDevice, 0xD), 3) && said("no 8-bit sRGB"));
    queue_leave(locked);
}

int main(void) {
    d1_vr_source(headset_eyes);
    vkCmdPipelineBarrier = f_barrier; vkCmdBlitImage = f_blit; vkCmdCopyImage = f_copy; vkDeviceWaitIdle = f_idle;
    vkCmdClearColorImage = f_clear;
    vkCreateImage = f_mkimage; vkDestroyImage = f_rmimage; vkGetImageMemoryRequirements = f_req; vkAllocateMemory = f_alloc;
    vkFreeMemory = f_free; vkBindImageMemory = f_bind;
    test_not_available();
    test_picture(0);
    test_picture(1);  // a runtime that uses the queue functions we give it
    test_stereo();
    test_controllers();
    test_curve();
    test_mark();
    test_panel();
    test_both();
    test_choices();
    puts("xr_screen_test: ok");
    return 0;
}
#endif

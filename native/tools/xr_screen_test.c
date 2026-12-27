// SPDX-License-Identifier: GPL-2.0-or-later
// The VR screen (src/d1xr.c) against a made-up OpenXR runtime and Vulkan: no headset, GPU or game needed.
// What it can't show: how a real runtime behaves, or what the picture looks like.
#include "../src/d1xr.c"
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

// Vulkan: the images' layouts are followed, and every copy is checked against them
PFN_vkCmdPipelineBarrier vkCmdPipelineBarrier;
PFN_vkCmdBlitImage vkCmdBlitImage;
PFN_vkCmdCopyImage vkCmdCopyImage;
PFN_vkDeviceWaitIdle vkDeviceWaitIdle;
PFN_vkCreateImage vkCreateImage;
PFN_vkDestroyImage vkDestroyImage;
PFN_vkGetImageMemoryRequirements vkGetImageMemoryRequirements;
PFN_vkAllocateMemory vkAllocateMemory;
PFN_vkFreeMemory vkFreeMemory;
PFN_vkBindImageMemory vkBindImageMemory;

enum { WINDOW = 1, MID = 2, SWAP = 16 };
static VkImageLayout g_layout[64];
static VkImageCreateInfo g_mid_ci;
static int g_mids, g_mems, g_blits, g_copies, g_idles;
static VkImageBlit g_blit;
static void VKAPI_CALL f_barrier(VkCommandBuffer cb, VkPipelineStageFlags a, VkPipelineStageFlags b, VkDependencyFlags d, u32 nm, const VkMemoryBarrier* m,
                                 u32 nb, const VkBufferMemoryBarrier* bb, u32 ni, const VkImageMemoryBarrier* ib) {
    (void)cb, (void)a, (void)b, (void)d, (void)nm, (void)m, (void)nb, (void)bb;
    for (u32 i = 0; i < ni; i++) {
        VkImageLayout* l = &g_layout[(uintptr_t)ib[i].image];
        assert(ib[i].oldLayout == VK_IMAGE_LAYOUT_UNDEFINED || ib[i].oldLayout == *l);
        *l = ib[i].newLayout;
    }
}
static void VKAPI_CALL f_blit(VkCommandBuffer cb, VkImage s, VkImageLayout sl, VkImage d, VkImageLayout dl, u32 n, const VkImageBlit* r, VkFilter f) {
    (void)cb, (void)n, (void)f;
    assert((uintptr_t)s == WINDOW && (uintptr_t)d == MID && g_layout[WINDOW] == sl && g_layout[MID] == dl);
    assert(sl == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL && dl == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    g_blit = *r;
    g_blits++;
}
static void VKAPI_CALL f_copy(VkCommandBuffer cb, VkImage s, VkImageLayout sl, VkImage d, VkImageLayout dl, u32 n, const VkImageCopy* r) {
    (void)cb, (void)n, (void)r;
    assert((uintptr_t)s == MID && (uintptr_t)d >= SWAP && g_layout[MID] == sl && g_layout[(uintptr_t)d] == dl);
    g_copies++;
}
static VkResult VKAPI_CALL f_idle(VkDevice d) { (void)d; g_idles++; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_mkimage(VkDevice d, const VkImageCreateInfo* ci, const VkAllocationCallbacks* a, VkImage* out) {
    (void)d, (void)a;
    g_mid_ci = *ci;
    g_mids++;
    *out = H(VkImage, MID);
    return VK_SUCCESS;
}
static void VKAPI_CALL f_rmimage(VkDevice d, VkImage i, const VkAllocationCallbacks* a) { (void)d, (void)a; assert((uintptr_t)i == MID); g_mids--; }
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
    XrResult wait;                             // of the swapchain image
    int acquired, waits, released, chains;
    XrSwapchainCreateInfo chain;
    XrSessionState events[8];
    int nev, begun, ended, frames, layers;
    XrCompositionLayerQuad quad;
} F;
static XrResult XRAPI_CALL f_CreateInstance(const XrInstanceCreateInfo* ci, XrInstance* out) {
    assert(ci->enabledExtensionCount == 1 && !strcmp(ci->enabledExtensionNames[0], "XR_KHR_vulkan_enable2"));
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
    assert(holds_lock() && b->type == XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR && b->device == H(VkDevice, 0xD) && b->queueFamilyIndex == 3);
    *out = H(XrSession, 2);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_DestroySession(XrSession s) { (void)s; assert(holds_lock()); return XR_SUCCESS; }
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
    assert(holds_lock() && ci->width <= 2048 && ci->height <= 2048);
    F.chain = *ci;
    F.chains++;
    F.acquired = 0;
    *o = H(XrSwapchain, 4);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_DestroySwapchain(XrSwapchain s) { (void)s; assert(holds_lock()); F.chains--; return XR_SUCCESS; }
static XrResult XRAPI_CALL f_EnumerateSwapchainImages(XrSwapchain s, u32 cap, u32* n, XrSwapchainImageBaseHeader* im) {
    (void)s;
    assert(cap >= 3);
    *n = 3;
    for (u32 i = 0; i < 3; i++) ((XrSwapchainImageVulkan2KHR*)im)[i].image = H(VkImage, SWAP + i);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_AcquireSwapchainImage(XrSwapchain s, const XrSwapchainImageAcquireInfo* a, u32* idx) {
    (void)s, (void)a;
    assert(holds_lock() && !F.acquired);  // never two at once
    F.acquired = 1;
    *idx = (u32)F.released % 3;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_WaitSwapchainImage(XrSwapchain s, const XrSwapchainImageWaitInfo* w) {
    (void)s;
    assert(F.acquired && w->timeout == 0);  // the game never waits for the headset
    F.waits++;
    return F.wait;
}
static XrResult XRAPI_CALL f_ReleaseSwapchainImage(XrSwapchain s, const XrSwapchainImageReleaseInfo* r) {
    (void)s, (void)r;
    assert(holds_lock() && F.acquired);
    assert(g_layout[SWAP + F.released % 3] == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    F.acquired = 0;
    F.released++;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_WaitFrame(XrSession s, const XrFrameWaitInfo* w, XrFrameState* f) {
    (void)s, (void)w;
    assert(!holds_lock());  // it sleeps: the game's submissions must not wait behind it
    f->shouldRender = XR_TRUE;
    f->predictedDisplayTime = 1234;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL f_BeginFrame(XrSession s, const XrFrameBeginInfo* b) { (void)s, (void)b; assert(holds_lock()); return XR_SUCCESS; }
static XrResult XRAPI_CALL f_EndFrame(XrSession s, const XrFrameEndInfo* e) {
    (void)s;
    assert(holds_lock() && e->displayTime == 1234);
    F.frames++;
    F.layers = (int)e->layerCount;
    if (e->layerCount) F.quad = *(const XrCompositionLayerQuad*)e->layers[0];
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
    (void)i, (void)c;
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
#define f_xrGetVulkanGraphicsRequirements2KHR f_GetVulkanGraphicsRequirements2KHR
#define f_xrCreateVulkanInstanceKHR f_CreateVulkanInstanceKHR
#define f_xrGetVulkanGraphicsDevice2KHR f_GetVulkanGraphicsDevice2KHR
#define f_xrCreateVulkanDeviceKHR f_CreateVulkanDeviceKHR
    XR_FUNCS(X)
#undef X
    if (!strcmp(name, "xrCreateInstance")) *out = (PFN_xrVoidFunction)f_CreateInstance;
    return *out ? XR_SUCCESS : XR_ERROR_FUNCTION_UNSUPPORTED;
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
    memset(g_layout, 0, sizeof g_layout);
    g_said[0] = 0;
    g_blits = g_copies = 0;
}
static VkInstance made(void) {
    VkInstanceCreateInfo ci = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance inst = VK_NULL_HANDLE;
    int r = d1_xr_create_instance(NULL, &ci, &inst);
    assert(r == (inst != VK_NULL_HANDLE) && r == xr.on);
    return inst;
}
// everything d1_xr_start does but its thread: the test runs that one's steps itself
static void session(void) {
    assert(made());
    assert(d1_xr_physical(H(VkInstance, 0xA)) == H(VkPhysicalDevice, 0xB));
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    VkDevice dev = VK_NULL_HANDLE;
    assert(d1_xr_create_device(NULL, H(VkPhysicalDevice, 0xB), &dci, &dev) && dev == H(VkDevice, 0xD));
    xr.width = metres("D1_VR_SCREEN_WIDTH", 3.0f, 0.5f, 20.0f);
    xr.dist = metres("D1_VR_SCREEN_DISTANCE", 2.5f, 0.5f, 20.0f);
    pthread_mutex_lock(&g_lock);
    assert(session_make(H(VkInstance, 0xA), H(VkPhysicalDevice, 0xB), dev, 3));
    pthread_mutex_unlock(&g_lock);
}
static void event(XrSessionState s) { F.events[F.nev++] = s; }
static int present(u32 w, u32 h) {  // as vk.c does
    pthread_mutex_lock(&g_lock);
    g_locked = 1;
    g_layout[WINDOW] = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    int r = d1_xr_record(H(VkCommandBuffer, 9), H(VkImage, WINDOW), (VkExtent2D){w, h});
    assert(g_layout[WINDOW] == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);  // the rest of the present goes on from here
    if (r) d1_xr_submitted();
    g_locked = 0;
    pthread_mutex_unlock(&g_lock);
    return r;
}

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

static void test_picture(void) {
    fresh();
    session();
    assert(!present(1920, 1080) && !F.chains);  // the headset hasn't asked for pictures yet
    event(XR_SESSION_STATE_READY);
    assert(pump_events() && F.begun == 1);
    assert(headset_frame() && F.frames == 1 && F.layers == 0);  // nothing to show yet
    assert(present(1920, 1080) && F.released == 1 && g_blits == 1 && g_copies == 1);
    assert(F.chain.width == 1920 && F.chain.height == 1080 && F.chain.format == VK_FORMAT_B8G8R8A8_SRGB);
    assert(g_mid_ci.format == VK_FORMAT_B8G8R8A8_UNORM);  // no colour conversion on the way
    assert(headset_frame() && F.layers == 1);
    assert(F.quad.size.width == 3.0f && fabsf(F.quad.size.height - 3.0f * 1080 / 1920) < 1e-5f && F.quad.pose.position.z == -2.5f);

    // the headset still reads the image: the game's presents go on, and the image isn't acquired twice
    F.wait = XR_TIMEOUT_EXPIRED;
    assert(!present(1920, 1080) && !present(1920, 1080) && F.acquired && F.released == 1);
    assert(headset_frame() && F.layers == 1);  // the last picture stays up
    F.wait = XR_SUCCESS;
    assert(present(1920, 1080) && F.released == 2);

    // a new window size: a new screen, no larger than the headset takes, the old one freed
    assert(present(3840, 2160) && F.chains == 1 && F.chain.width == 2048 && F.chain.height == 1152 && g_mids == 1 && g_mems == 1);
    assert(g_blit.srcOffsets[1].x == 3840 && g_blit.dstOffsets[1].x == 2048);
    assert(!present(0, 0) && F.chains == 1);  // minimised

    // taken off, and put on again
    event(XR_SESSION_STATE_STOPPING);
    assert(pump_events() && F.ended == 1);
    int before = F.released;
    assert(!present(3840, 2160) && F.released == before);
    event(XR_SESSION_STATE_READY);
    assert(pump_events() && F.begun == 2 && present(3840, 2160));
    event(XR_SESSION_STATE_EXITING);
    assert(!pump_events());
    pthread_mutex_lock(&g_lock);
    screen_free();
    pthread_mutex_unlock(&g_lock);
    assert(!F.chains && !g_mids && !g_mems);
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
    pthread_mutex_lock(&g_lock);
    assert(!session_make(H(VkInstance, 0xA), H(VkPhysicalDevice, 0xB), H(VkDevice, 0xD), 3) && said("no 8-bit sRGB"));
    pthread_mutex_unlock(&g_lock);
}

int main(void) {
    vkCmdPipelineBarrier = f_barrier; vkCmdBlitImage = f_blit; vkCmdCopyImage = f_copy; vkDeviceWaitIdle = f_idle;
    vkCreateImage = f_mkimage; vkDestroyImage = f_rmimage; vkGetImageMemoryRequirements = f_req; vkAllocateMemory = f_alloc;
    vkFreeMemory = f_free; vkBindImageMemory = f_bind;
    test_not_available();
    test_picture();
    test_choices();
    puts("xr_screen_test: ok");
    return 0;
}
#endif

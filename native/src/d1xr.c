// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the game on a virtual screen in a PC VR headset, through OpenXR.
//
// D1_VR=1 turns it on. The window's finished picture (upscaling, overlay and F10 panel included) is copied into
// an OpenXR swapchain at each present, and a thread of its own shows it as one flat screen at the headset's rate.
// The game's rate and the headset's are independent: the present never waits for the headset, and between two
// pictures the headset keeps showing the last one, held still in the room by the runtime.
//
// The game itself is not touched: no camera, no stereo, no head tracking of the view, no motion controllers.
//
// Locking: OpenXR may use the Vulkan queue inside most calls that take a session or a swapchain, so all of those
// run with d1vk_lock() held, as every queue submission does. xrWaitFrame, the one that blocks, runs without it.
//
// The OpenXR loader is opened at run time (openxr_loader.dll, libopenxr_loader.so.1). Without the headers
// (openxr/openxr.h) this file builds to stubs.
#include "d1xr.h"

#if defined(__has_include)
#if __has_include(<openxr/openxr.h>) && __has_include(<openxr/openxr_platform.h>)
#define D1_HAVE_OPENXR 1
#endif
#endif

#ifndef D1_HAVE_OPENXR

int d1_xr_create_instance(PFN_vkGetInstanceProcAddr gipa, const VkInstanceCreateInfo* ci, VkInstance* out) {
    (void)gipa, (void)ci, (void)out;
    if (d1_switch("D1_VR")) d1_log("[xr] D1_VR=1, but this build was made without the OpenXR headers: no VR");
    return 0;
}
VkPhysicalDevice d1_xr_physical(VkInstance inst) { (void)inst; return VK_NULL_HANDLE; }
int d1_xr_create_device(PFN_vkGetInstanceProcAddr gipa, VkPhysicalDevice pd, const VkDeviceCreateInfo* ci, VkDevice* out) {
    (void)gipa, (void)pd, (void)ci, (void)out;
    return 0;
}
void d1_xr_off(const char* why) { (void)why; }
void d1_xr_start(VkInstance inst, VkPhysicalDevice pd, VkDevice dev, u32 qfam) { (void)inst, (void)pd, (void)dev, (void)qfam; }
int d1_xr_record(VkCommandBuffer cb, VkImage win, VkExtent2D size) { (void)cb, (void)win, (void)size; return 0; }
void d1_xr_submitted(void) {}

#else

#include <dlfcn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <unistd.h>

#define XR_NO_PROTOTYPES
#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#define XR_FUNCS(X)                                                                                             \
    X(xrGetSystem) X(xrGetSystemProperties) X(xrDestroyInstance) X(xrResultToString) X(xrPollEvent)             \
    X(xrEnumerateEnvironmentBlendModes) X(xrCreateSession) X(xrDestroySession) X(xrBeginSession) X(xrEndSession) \
    X(xrCreateReferenceSpace) X(xrEnumerateSwapchainFormats) X(xrCreateSwapchain) X(xrDestroySwapchain)         \
    X(xrEnumerateSwapchainImages) X(xrAcquireSwapchainImage) X(xrWaitSwapchainImage) X(xrReleaseSwapchainImage) \
    X(xrWaitFrame) X(xrBeginFrame) X(xrEndFrame) X(xrGetVulkanGraphicsRequirements2KHR)                         \
    X(xrCreateVulkanInstanceKHR) X(xrGetVulkanGraphicsDevice2KHR) X(xrCreateVulkanDeviceKHR)
#define X(n) static PFN_##n n;
XR_FUNCS(X)
#undef X

enum { IMG_NONE, IMG_ACQUIRED, IMG_READY, IMG_RECORDED };  // the swapchain image the next picture goes into
#define MAX_XR_IMAGES 16

static struct {
    int on;  // the runtime made our Vulkan instance: VR is possible this run
    void* lib;
    XrInstance inst;
    XrSystemId sys;
    XrSession session;
    XrSpace space;
    XrEnvironmentBlendMode blend;
    u32 max_w, max_h;
    float width, dist;  // of the screen, metres
    // below: under d1vk_lock()
    atomic_int running;  // between xrBeginSession and xrEndSession
    int64_t format;      // the swapchain's, and the same channel order without the sRGB conversion
    VkFormat raw;
    XrSwapchain sc;
    VkImage img[MAX_XR_IMAGES];
    u32 w, h;            // the screen's picture
    u32 win_w, win_h;    // the window it was made for; kept after a failure, so one size is tried once
    VkImage mid;
    VkDeviceMemory mid_mem;
    int state;
    u32 idx;
    int shown;           // a picture has been released: there is something to show
} xr;

static int xr_ok(XrResult r, const char* what) {
    if (XR_SUCCEEDED(r)) return 1;
    char name[XR_MAX_RESULT_STRING_SIZE] = "";
    if (!xr.inst || !xrResultToString || XR_FAILED(xrResultToString(xr.inst, r, name))) snprintf(name, sizeof name, "%d", (int)r);
    d1_log("[xr] %s failed: %s", what, name);
    return 0;
}

void d1_xr_off(const char* why) {
    if (!xr.on) return;
    xr.on = 0;
    d1_log("[xr] no VR this run: %s", why);
    // The instance stays: the Vulkan instance may have been made through it.
}

static float metres(const char* name, float def, float lo, float hi) {
    const char* e = getenv(name);
    if (!e || !*e) return def;
    char* end;
    float v = strtof(e, &end);
    if (*end || !(v >= lo && v <= hi)) {
        d1_log("[xr] %s=%s is not a number from %g to %g: using %g", name, e, lo, hi, def);
        return def;
    }
    return v;
}

// The runtime, the headset and what they need from Vulkan. 1: ready to make the Vulkan instance.
static int runtime_open(void) {
    xr.lib = dlopen("libopenxr_loader.so.1", RTLD_NOW);
    if (!xr.lib) { d1_log("[xr] no VR: the OpenXR loader is missing (openxr_loader.dll beside the program, or your system's OpenXR loader package)"); return 0; }
    PFN_xrGetInstanceProcAddr get = (PFN_xrGetInstanceProcAddr)dlsym(xr.lib, "xrGetInstanceProcAddr");
    PFN_xrCreateInstance create = NULL;
    if (!get || XR_FAILED(get(XR_NULL_HANDLE, "xrCreateInstance", (PFN_xrVoidFunction*)&create)) || !create) {
        d1_log("[xr] no VR: the OpenXR loader has no xrCreateInstance");
        return 0;
    }
    const char* ext[] = {XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME};
    XrInstanceCreateInfo ci = {.type = XR_TYPE_INSTANCE_CREATE_INFO, .enabledExtensionCount = 1, .enabledExtensionNames = ext};
    snprintf(ci.applicationInfo.applicationName, sizeof ci.applicationInfo.applicationName, "Destiny (d1native)");
    snprintf(ci.applicationInfo.engineName, sizeof ci.applicationInfo.engineName, "d1native");
    ci.applicationInfo.applicationVersion = 1;
    ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);  // nothing newer is used, and every runtime takes it
    XrResult r = create(&ci, &xr.inst);
    if (XR_FAILED(r)) {
        xr.inst = XR_NULL_HANDLE;
        d1_log("[xr] no VR: xrCreateInstance answered %d (is a headset program set as the OpenXR runtime, and does it do Vulkan?)", (int)r);
        return 0;
    }
#define X(n) if (XR_FAILED(get(xr.inst, #n, (PFN_xrVoidFunction*)&n)) || !n) { d1_log("[xr] no VR: the runtime has no %s", #n); return 0; }
    XR_FUNCS(X)
#undef X
    XrSystemGetInfo gi = {.type = XR_TYPE_SYSTEM_GET_INFO, .formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
    r = xrGetSystem(xr.inst, &gi, &xr.sys);
    if (r == XR_ERROR_FORM_FACTOR_UNAVAILABLE) { d1_log("[xr] no VR: no headset is connected. Connect it first, then start the game"); return 0; }
    if (!xr_ok(r, "xrGetSystem")) return 0;
    XrSystemProperties sp = {.type = XR_TYPE_SYSTEM_PROPERTIES};
    if (!xr_ok(xrGetSystemProperties(xr.inst, xr.sys, &sp), "xrGetSystemProperties")) return 0;
    xr.max_w = sp.graphicsProperties.maxSwapchainImageWidth;
    xr.max_h = sp.graphicsProperties.maxSwapchainImageHeight;
    // The runtime wants this asked before the Vulkan instance is made. A newer Vulkan than it was tested with is allowed.
    XrGraphicsRequirementsVulkan2KHR need = {.type = XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR};
    if (!xr_ok(xrGetVulkanGraphicsRequirements2KHR(xr.inst, xr.sys, &need), "xrGetVulkanGraphicsRequirements2KHR")) return 0;
    d1_log("[xr] headset: %s", sp.systemName);
    return 1;
}

int d1_xr_create_instance(PFN_vkGetInstanceProcAddr gipa, const VkInstanceCreateInfo* ci, VkInstance* out) {
    if (!d1_switch("D1_VR")) return 0;
    if (!runtime_open()) {
        if (xr.inst && xrDestroyInstance) xrDestroyInstance(xr.inst);
        xr.inst = XR_NULL_HANDLE;
        return 0;
    }
    XrVulkanInstanceCreateInfoKHR ici = {.type = XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR, .systemId = xr.sys,
                                         .pfnGetInstanceProcAddr = gipa, .vulkanCreateInfo = ci};
    VkResult vr = VK_SUCCESS;
    VkInstance made = VK_NULL_HANDLE;
    if (!xr_ok(xrCreateVulkanInstanceKHR(xr.inst, &ici, &made, &vr), "xrCreateVulkanInstanceKHR")) return 0;
    if (vr != VK_SUCCESS || !made) { d1_log("[xr] no VR: the runtime could not make a Vulkan instance (%d)", vr); return 0; }
    *out = made;
    xr.on = 1;
    return 1;
}

VkPhysicalDevice d1_xr_physical(VkInstance inst) {
    if (!xr.on) return VK_NULL_HANDLE;
    XrVulkanGraphicsDeviceGetInfoKHR gi = {.type = XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR, .systemId = xr.sys, .vulkanInstance = inst};
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    if (xr_ok(xrGetVulkanGraphicsDevice2KHR(xr.inst, &gi, &pd), "xrGetVulkanGraphicsDevice2KHR") && pd) return pd;
    d1_xr_off("the runtime named no graphics card");
    return VK_NULL_HANDLE;
}

int d1_xr_create_device(PFN_vkGetInstanceProcAddr gipa, VkPhysicalDevice pd, const VkDeviceCreateInfo* ci, VkDevice* out) {
    if (!xr.on) return 0;
    XrVulkanDeviceCreateInfoKHR dci = {.type = XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR, .systemId = xr.sys, .pfnGetInstanceProcAddr = gipa,
                                       .vulkanPhysicalDevice = pd, .vulkanCreateInfo = ci};
    VkResult vr = VK_SUCCESS;
    VkDevice made = VK_NULL_HANDLE;
    if (xr_ok(xrCreateVulkanDeviceKHR(xr.inst, &dci, &made, &vr), "xrCreateVulkanDeviceKHR") && vr == VK_SUCCESS && made) {
        *out = made;
        return 1;
    }
    d1_xr_off("the runtime could not make the Vulkan device");
    return 0;
}

// ------------------------------------------------------------------------------------------
// The screen's picture

// The window's bytes are sRGB-encoded already, so the swapchain has to be an sRGB one and get them unconverted:
// a blit into raw (scales, reorders the channels), then a copy, which converts nothing.
static int pick_format(void) {
    static const struct { VkFormat xr, raw; } want[] = {{VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_B8G8R8A8_UNORM},
                                                         {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_R8G8B8A8_UNORM}};
    int64_t have[128];
    u32 n = 0;
    if (!xr_ok(xrEnumerateSwapchainFormats(xr.session, 128, &n, have), "xrEnumerateSwapchainFormats")) return 0;
    for (u32 k = 0; k < sizeof want / sizeof *want; k++)
        for (u32 i = 0; i < n; i++)
            if (have[i] == want[k].xr) { xr.format = want[k].xr; xr.raw = want[k].raw; return 1; }
    d1_log("[xr] the headset offers no 8-bit sRGB picture format");
    return 0;
}

static void image_barrier(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_MEMORY_WRITE_BIT,
                              VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to, VK_QUEUE_FAMILY_IGNORED,
                              VK_QUEUE_FAMILY_IGNORED, img, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &b);
}

static void screen_free(void) {
    VkDevice dev = d1vk_device();
    if (xr.sc || xr.mid) vkDeviceWaitIdle(dev);  // every submission is made with the lock we hold
    if (xr.sc) xrDestroySwapchain(xr.sc);
    if (xr.mid) vkDestroyImage(dev, xr.mid, NULL);
    if (xr.mid_mem) vkFreeMemory(dev, xr.mid_mem, NULL);
    xr.sc = XR_NULL_HANDLE;
    xr.mid = VK_NULL_HANDLE;
    xr.mid_mem = VK_NULL_HANDLE;
    xr.state = IMG_NONE;
    xr.shown = 0;
}

static int mid_make(void) {
    VkDevice dev = d1vk_device();
    VkImageCreateInfo ii = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = xr.raw,
                            .extent = {xr.w, xr.h, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
                            .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                            .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    if (vkCreateImage(dev, &ii, NULL, &xr.mid)) { xr.mid = VK_NULL_HANDLE; return 0; }
    VkMemoryRequirements mr;
    vkGetImageMemoryRequirements(dev, xr.mid, &mr);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size, d1vk_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    if (vkAllocateMemory(dev, &ai, NULL, &xr.mid_mem)) { xr.mid_mem = VK_NULL_HANDLE; return 0; }
    return vkBindImageMemory(dev, xr.mid, xr.mid_mem, 0) == VK_SUCCESS;
}

// The swapchain for a window of this size: the window's shape, no larger than the headset takes.
static int screen_make(u32 w, u32 h) {
    if (xr.win_w == w && xr.win_h == h) return xr.sc != XR_NULL_HANDLE;
    screen_free();
    xr.win_w = w;
    xr.win_h = h;
    double k = 1.0;
    if (xr.max_w && w > xr.max_w) k = (double)xr.max_w / w;
    if (xr.max_h && h * k > xr.max_h) k = (double)xr.max_h / h;
    xr.w = (u32)(w * k);
    xr.h = (u32)(h * k);
    if (!xr.w || !xr.h) return 0;
    XrSwapchainCreateInfo ci = {.type = XR_TYPE_SWAPCHAIN_CREATE_INFO, .usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT,
                                .format = xr.format, .sampleCount = 1, .width = xr.w, .height = xr.h, .faceCount = 1, .arraySize = 1, .mipCount = 1};
    if (!xr_ok(xrCreateSwapchain(xr.session, &ci, &xr.sc), "xrCreateSwapchain")) { xr.sc = XR_NULL_HANDLE; return 0; }
    XrSwapchainImageVulkan2KHR im[MAX_XR_IMAGES];
    for (u32 i = 0; i < MAX_XR_IMAGES; i++) im[i] = (XrSwapchainImageVulkan2KHR){.type = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR};
    u32 n = 0;
    if (!xr_ok(xrEnumerateSwapchainImages(xr.sc, MAX_XR_IMAGES, &n, (XrSwapchainImageBaseHeader*)im), "xrEnumerateSwapchainImages") || !mid_make()) {
        d1_log("[xr] no screen for a %ux%u window", w, h);
        screen_free();
        return 0;
    }
    for (u32 i = 0; i < n; i++) xr.img[i] = im[i].image;
    d1_log("[xr] screen picture %ux%u, %u images", xr.w, xr.h, n);
    return 1;
}

int d1_xr_record(VkCommandBuffer cb, VkImage win, VkExtent2D size) {
    if (!xr.on || !atomic_load(&xr.running) || !size.width || !size.height || !screen_make(size.width, size.height)) return 0;
    if (xr.state == IMG_NONE) {
        XrSwapchainImageAcquireInfo ai = {.type = XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        if (XR_FAILED(xrAcquireSwapchainImage(xr.sc, &ai, &xr.idx)) || xr.idx >= MAX_XR_IMAGES) return 0;
        xr.state = IMG_ACQUIRED;
    }
    if (xr.state == IMG_ACQUIRED) {
        // Zero wait: while the headset still reads the image, this picture is skipped and the game goes on.
        XrSwapchainImageWaitInfo wi = {.type = XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, .timeout = 0};
        XrResult r = xrWaitSwapchainImage(xr.sc, &wi);
        if (r == XR_TIMEOUT_EXPIRED || XR_FAILED(r)) return 0;  // still acquired: waited for again next time
        xr.state = IMG_READY;
    }
    VkImage out = xr.img[xr.idx];
    VkImageSubresourceLayers layer = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    image_barrier(cb, win, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    image_barrier(cb, xr.mid, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit bl = {layer, {{0, 0, 0}, {(s32)size.width, (s32)size.height, 1}}, layer, {{0, 0, 0}, {(s32)xr.w, (s32)xr.h, 1}}};
    vkCmdBlitImage(cb, win, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, xr.mid, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_LINEAR);
    image_barrier(cb, win, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    image_barrier(cb, xr.mid, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    image_barrier(cb, out, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy c = {layer, {0, 0, 0}, layer, {0, 0, 0}, {xr.w, xr.h, 1}};
    vkCmdCopyImage(cb, xr.mid, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    image_barrier(cb, out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);  // what the runtime expects back
    xr.state = IMG_RECORDED;
    return 1;
}

void d1_xr_submitted(void) {
    if (xr.state != IMG_RECORDED) return;
    XrSwapchainImageReleaseInfo ri = {.type = XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    xr.state = IMG_NONE;
    if (!xr_ok(xrReleaseSwapchainImage(xr.sc, &ri), "xrReleaseSwapchainImage")) return;
    if (!xr.shown) d1_log("[xr] the game's picture is on the headset's screen");
    xr.shown = 1;
}

// ------------------------------------------------------------------------------------------
// The headset's side

// The screen stands straight ahead of where the player faced at the start (or at the runtime's own recentre).
static XrCompositionLayerQuad screen_layer(void) {
    return (XrCompositionLayerQuad){
        .type = XR_TYPE_COMPOSITION_LAYER_QUAD, .space = xr.space, .eyeVisibility = XR_EYE_VISIBILITY_BOTH,
        .subImage = {.swapchain = xr.sc, .imageRect = {{0, 0}, {(s32)xr.w, (s32)xr.h}}},
        .pose = {{0, 0, 0, 1}, {0, 0, -xr.dist}}, .size = {xr.width, xr.width * (float)xr.h / (float)xr.w}};
}

// 0: the session is over for good.
static int pump_events(void) {
    XrEventDataBuffer ev = {.type = XR_TYPE_EVENT_DATA_BUFFER};
    int alive = 1;
    while (xrPollEvent(xr.inst, &ev) == XR_SUCCESS) {
        if (ev.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) alive = 0;
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            XrSessionState st = ((const XrEventDataSessionStateChanged*)&ev)->state;
            if (st == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo bi = {.type = XR_TYPE_SESSION_BEGIN_INFO, .primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
                if (xr_ok(xrBeginSession(xr.session, &bi), "xrBeginSession")) {
                    atomic_store(&xr.running, 1);
                    d1_log("[xr] the headset is showing the game");
                }
            } else if (st == XR_SESSION_STATE_STOPPING) {  // taken off, or its menu closed us: READY comes again
                atomic_store(&xr.running, 0);
                xr_ok(xrEndSession(xr.session), "xrEndSession");
                d1_log("[xr] the headset stopped showing the game");
            } else if (st == XR_SESSION_STATE_EXITING || st == XR_SESSION_STATE_LOSS_PENDING) alive = 0;
        }
        ev = (XrEventDataBuffer){.type = XR_TYPE_EVENT_DATA_BUFFER};
    }
    return alive;
}

// One headset frame. 0: the session is lost.
static int headset_frame(void) {
    XrFrameWaitInfo wi = {.type = XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState fs = {.type = XR_TYPE_FRAME_STATE};
    XrResult r = xrWaitFrame(xr.session, &wi, &fs);  // sleeps until the headset wants a frame: no lock held
    if (XR_FAILED(r)) return xr_ok(r, "xrWaitFrame");
    pthread_mutex_lock(d1vk_lock());
    XrFrameBeginInfo bi = {.type = XR_TYPE_FRAME_BEGIN_INFO};
    r = xrBeginFrame(xr.session, &bi);
    if (XR_SUCCEEDED(r)) {
        XrCompositionLayerQuad quad = screen_layer();
        const XrCompositionLayerBaseHeader* layers[] = {(const XrCompositionLayerBaseHeader*)&quad};
        XrFrameEndInfo ei = {.type = XR_TYPE_FRAME_END_INFO, .displayTime = fs.predictedDisplayTime, .environmentBlendMode = xr.blend,
                             .layerCount = fs.shouldRender && xr.shown ? 1 : 0, .layers = layers};
        r = xrEndFrame(xr.session, &ei);
    }
    pthread_mutex_unlock(d1vk_lock());
    return xr_ok(r, "a headset frame");
}

static void* headset_thread(void* arg) {
    (void)arg;
    while (pump_events()) {
        if (!atomic_load(&xr.running)) usleep(20000);
        else if (!headset_frame()) break;
    }
    pthread_mutex_lock(d1vk_lock());
    atomic_store(&xr.running, 0);
    screen_free();
    xrDestroySession(xr.session);
    xr.session = XR_NULL_HANDLE;
    xr.on = 0;
    pthread_mutex_unlock(d1vk_lock());
    d1_log("[xr] the VR session ended: the game goes on in its window");
    return NULL;
}

static int session_make(VkInstance inst, VkPhysicalDevice pd, VkDevice dev, u32 qfam) {
    XrGraphicsBindingVulkan2KHR gb = {.type = XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR, .instance = inst, .physicalDevice = pd, .device = dev,
                                      .queueFamilyIndex = qfam, .queueIndex = 0};
    XrSessionCreateInfo si = {.type = XR_TYPE_SESSION_CREATE_INFO, .next = &gb, .systemId = xr.sys};
    if (!xr_ok(xrCreateSession(xr.inst, &si, &xr.session), "xrCreateSession")) { xr.session = XR_NULL_HANDLE; return 0; }
    XrReferenceSpaceCreateInfo rs = {.type = XR_TYPE_REFERENCE_SPACE_CREATE_INFO, .referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL,
                                     .poseInReferenceSpace = {{0, 0, 0, 1}, {0, 0, 0}}};
    if (!xr_ok(xrCreateReferenceSpace(xr.session, &rs, &xr.space), "xrCreateReferenceSpace")) return 0;
    XrEnvironmentBlendMode bm[8];
    u32 n = 0;
    if (!xr_ok(xrEnumerateEnvironmentBlendModes(xr.inst, xr.sys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 8, &n, bm), "xrEnumerateEnvironmentBlendModes") || !n)
        return 0;
    xr.blend = bm[0];  // the runtime's own preference
    return pick_format();
}

void d1_xr_start(VkInstance inst, VkPhysicalDevice pd, VkDevice dev, u32 qfam) {
    if (!xr.on) return;
    xr.width = metres("D1_VR_SCREEN_WIDTH", 3.0f, 0.5f, 20.0f);
    xr.dist = metres("D1_VR_SCREEN_DISTANCE", 2.5f, 0.5f, 20.0f);
    pthread_mutex_lock(d1vk_lock());
    int ok = session_make(inst, pd, dev, qfam);
    if (!ok && xr.session) { xrDestroySession(xr.session); xr.session = XR_NULL_HANDLE; }
    pthread_mutex_unlock(d1vk_lock());
    pthread_t t;
    if (!ok) { d1_xr_off("the session could not be made"); return; }
    if (pthread_create(&t, NULL, headset_thread, NULL)) { d1_xr_off("no thread for the headset"); return; }
    pthread_detach(t);
    d1_log("[xr] VR session ready: a screen %.1f m wide, %.1f m away", xr.width, xr.dist);
}

#endif

// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the game in a PC VR headset, through OpenXR.
//
// D1_VR=1: on a virtual screen. The window's finished picture (upscaling, overlay and F10 panel included) is copied into
// an OpenXR swapchain at each present, and a thread of its own shows it as one screen at the headset's rate: bent round the
// player where the runtime can (XR_KHR_composition_layer_cylinder), and coming along when they turn away (d1vrscreen.h).
// The game's rate and the headset's are independent: the present never waits for the headset, and between two
// pictures the headset keeps showing the last one, held still in the room by the runtime.
//
// D1_VR=2: in stereo. d1vr.c makes the game draw a left and a right picture in turn and labels them. Both go side by side into
// a second swapchain, which is handed over only when the pair is whole, with the head pose it was drawn for: the
// runtime turns it to where the head is by then. Pictures without a label (menus, cutscenes, loading) go to the flat screen.
//
// Locking: OpenXR may use the Vulkan queue inside most calls that take a session or a swapchain, and every submission needs
// d1vk_lock(). A headset frame must not hold it, though: Virtual Desktop's runtime waits for the headset inside xrEndFrame,
// and the game, which needs the lock for each submission, then gets two pictures a second. So the runtime is given a
// vkGetInstanceProcAddr of ours, whose queue functions take the lock themselves, for just that call. A runtime that
// doesn't ask it for them gets the lock around each of its calls.
// The runtime has locks of its own, too: whoever holds ours must not call it. So once the session is up, only the
// headset's thread does. It makes the swapchains, has an image ready for the next picture, and hands over what the present
// has filled; the present only records a copy.
//
// Over the world, in stereo: the game's instruments and messages on a panel of their own (d1hud.c), and a mark where the gun points.
//
// The OpenXR loader is opened at run time (openxr_loader.dll, libopenxr_loader.so.1). Without the headers
// (openxr/openxr.h) this file builds to stubs.
#include "d1xr.h"
#include "d1vr.h"
#include "d1xrinput.h"
#include "d1vrcarry.h"
#include "d1vrroom.h"
#include "d1vrscreen.h"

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
int d1_xr_record(VkCommandBuffer cb, const D1XrPicture* p) { (void)cb, (void)p; return 0; }
void d1_xr_submitted(void) {}

#else

#include <dlfcn.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <time.h>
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
    X(xrWaitFrame) X(xrBeginFrame) X(xrEndFrame) X(xrLocateViews) X(xrGetVulkanGraphicsRequirements2KHR)        \
    X(xrCreateVulkanInstanceKHR) X(xrGetVulkanGraphicsDevice2KHR) X(xrCreateVulkanDeviceKHR)
#define X(n) static PFN_##n n;
XR_FUNCS(X)
#undef X

enum { IMG_NONE, IMG_READY, IMG_FILLED };  // the swapchain image the next picture goes into: none, free, a picture is in it (a newer one may replace it)
#define MAX_XR_IMAGES 16
enum { WIN_LEFT, WIN_FULL, WIN_EYES, WIN_PAIR };  // the left eye, cut to the window's shape; all of it, stretched; whichever eye is drawn; both, side by side

// Something that stands before the player and comes along
typedef struct {
    D1VrFollow at;
    XrTime seen;    // as of when
    int came;       // for the log
} Standing;

typedef struct {
    XrSwapchain sc;
    VkImage img[MAX_XR_IMAGES];
    u32 w, h;          // the whole picture: for the eyes, both side by side
    u32 for_w, for_h;  // the source it was made for; kept after a failure, so one size is tried once
    u32 want_w, want_h;  // the source the present has now
    VkImage mid;
    VkDeviceMemory mid_mem;
    VkImageLayout at;  // mid's layout: what is in it stays, so the window can show the last pair again
    int state;
    u32 idx;
    int acquired, shown;  // the headset's thread's own: idx is not free yet; a picture has been released, there is something to show
} Screen;

static struct {
    int on;  // the runtime made our Vulkan instance: VR is possible this run
    void* lib;
    XrInstance inst;
    XrSystemId sys;
    XrSession session;
    XrSpace space;
    XrEnvironmentBlendMode blend;
    u32 max_w, max_h;
    float width, dist;  // of the flat screen, metres
    int curve;           // the runtime has cylinder layers, and D1_VR_CURVE isn't 0
    int follow;          // D1_VR_FOLLOW
    int mark_on, hints_on;  // D1_VR_DOT, D1_VR_HINTS
    // the headset thread's: where the flat screen and the interface's panel stand; and whether the runtime moves the room itself, and when
    Standing screen, panel;
    XrTime moved_at;
    int moved;
    atomic_int running;  // between xrBeginSession and xrEndSession
    // below: under d1vk_lock()
    int64_t format;      // the swapchains', and the same channel order without the sRGB conversion
    VkFormat raw;
    Screen flat, eyes;
    Screen mark;         // a few pixels of a colour for each kind of mark, side by side, filled once
    int marked;          // ... in this present's commands
    Screen hud;          // the interface's panel
    int hud_put, hud_next, hud_on; // ... in this present's commands; the pair it records, and the last one submitted, have one
    float hud_width, hud_dist;
    Screen* pending;     // recorded, not yet submitted
    u32 left;            // the pair whose left eye is in eyes.mid
    float left_tan[4];   // that eye's edges
    int window;          // what the window shows in stereo: WIN_*
    int stereo;          // the eyes are shown, not the flat screen
    D1VrBlink blink;     // the headset's thread's
    int flat_run;        // pictures without a label in a row
    struct { D1VrPose eye[2]; float tan[2][4]; u64 ns; } next, filled, seen;  // the pair recorded, submitted, released
} xr;

// Where the head will be. The headset's thread asks the runtime, once a headset frame: for the moment a picture begun right then will
// be seen, and for one headset frame later. The game only blends the two. Its own lock: the game asks while it builds a view, and
// must not wait behind a submission.
static struct {
    pthread_mutex_t m;
    D1VrHead head[2];
    int tracked;
    u64 told_ns, period_ns;  // when head[0] was for "now", and how much later head[1] is; told 0: nothing yet
    u64 lag_ns;              // from a head pose taken to its pair handed over, smoothed
} pose = {.m = PTHREAD_MUTEX_INITIALIZER};

// The queue functions the runtime gets: the same, with the lock. t_locked: this thread has it already (a present's calls).
static __thread int t_locked;
static struct {
    PFN_vkGetInstanceProcAddr gipa;
    PFN_vkGetDeviceProcAddr gdpa;
    PFN_vkQueueSubmit submit;
    PFN_vkQueueSubmit2 submit2;
    PFN_vkQueueWaitIdle wait_idle;
    PFN_vkDeviceWaitIdle device_idle;
    atomic_int taken;  // the runtime has a submit of ours
} own;

#define WITH_LOCK(call)                                            \
    if (t_locked) return call;                                     \
    pthread_mutex_lock(d1vk_lock());                               \
    VkResult r = call;                                             \
    pthread_mutex_unlock(d1vk_lock());                             \
    return r
static VKAPI_ATTR VkResult VKAPI_CALL own_submit(VkQueue q, uint32_t n, const VkSubmitInfo* s, VkFence f) { WITH_LOCK(own.submit(q, n, s, f)); }
static VKAPI_ATTR VkResult VKAPI_CALL own_submit2(VkQueue q, uint32_t n, const VkSubmitInfo2* s, VkFence f) { WITH_LOCK(own.submit2(q, n, s, f)); }
static VKAPI_ATTR VkResult VKAPI_CALL own_wait_idle(VkQueue q) { WITH_LOCK(own.wait_idle(q)); }
static VKAPI_ATTR VkResult VKAPI_CALL own_device_idle(VkDevice d) { WITH_LOCK(own.device_idle(d)); }

static PFN_vkVoidFunction own_or(const char* name, PFN_vkVoidFunction real) {
    if (!real || !name) return real;
    if (!strcmp(name, "vkQueueSubmit")) { own.submit = (PFN_vkQueueSubmit)real; atomic_store(&own.taken, 1); return (PFN_vkVoidFunction)own_submit; }
    if (!strcmp(name, "vkQueueSubmit2") || !strcmp(name, "vkQueueSubmit2KHR")) {
        own.submit2 = (PFN_vkQueueSubmit2)real;
        atomic_store(&own.taken, 1);
        return (PFN_vkVoidFunction)own_submit2;
    }
    if (!strcmp(name, "vkQueueWaitIdle")) { own.wait_idle = (PFN_vkQueueWaitIdle)real; return (PFN_vkVoidFunction)own_wait_idle; }
    if (!strcmp(name, "vkDeviceWaitIdle")) { own.device_idle = (PFN_vkDeviceWaitIdle)real; return (PFN_vkVoidFunction)own_device_idle; }
    return real;
}
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL own_gdpa(VkDevice dev, const char* name) { return own_or(name, own.gdpa(dev, name)); }
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL own_gipa(VkInstance inst, const char* name) {
    PFN_vkVoidFunction real = own.gipa(inst, name);
    if (real && name && !strcmp(name, "vkGetDeviceProcAddr")) { own.gdpa = (PFN_vkGetDeviceProcAddr)real; return (PFN_vkVoidFunction)own_gdpa; }
    if (real && name && !strcmp(name, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)own_gipa;
    return own_or(name, real);
}

// Around calls that may use the queue: the lock, unless the runtime takes it by itself.
static int queue_enter(void) {
    if (atomic_load(&own.taken)) return 0;
    pthread_mutex_lock(d1vk_lock());
    t_locked = 1;
    return 1;
}
static void queue_leave(int locked) {
    if (!locked) return;
    t_locked = 0;
    pthread_mutex_unlock(d1vk_lock());
}

static u64 xr_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64)ts.tv_sec * 1000000000ull + (u64)ts.tv_nsec;
}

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

static int runtime_has(PFN_xrGetInstanceProcAddr get, const char* name) {
    PFN_xrEnumerateInstanceExtensionProperties list = NULL;
    u32 n = 0;
    if (XR_FAILED(get(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", (PFN_xrVoidFunction*)&list)) || !list || XR_FAILED(list(NULL, 0, &n, NULL)) || !n) return 0;
    XrExtensionProperties* have = calloc(n, sizeof *have);
    if (!have) return 0;
    int found = 0;
    for (u32 i = 0; i < n; i++) have[i].type = XR_TYPE_EXTENSION_PROPERTIES;
    if (XR_SUCCEEDED(list(NULL, n, &n, have)))
        for (u32 i = 0; i < n; i++) found |= !strcmp(have[i].extensionName, name);
    free(have);
    return found;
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
    const char* ext[3] = {XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME};
    u32 exts = 1 + d1_xrin_extensions(get, ext + 1);
    const char* curve = getenv("D1_VR_CURVE");
    int bent = !(curve && !strcmp(curve, "0"));
    xr.curve = bent && runtime_has(get, XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME);
    if (xr.curve) ext[exts++] = XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME;
    if (bent && !xr.curve) d1_log("[xr] this headset program has no curved pictures (%s): the screen is flat", XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME);
    XrInstanceCreateInfo ci = {.type = XR_TYPE_INSTANCE_CREATE_INFO, .enabledExtensionCount = exts, .enabledExtensionNames = ext};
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
    own.gipa = gipa;
    XrVulkanInstanceCreateInfoKHR ici = {.type = XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR, .systemId = xr.sys,
                                         .pfnGetInstanceProcAddr = own_gipa, .vulkanCreateInfo = ci};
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
    own.gipa = gipa;
    XrVulkanDeviceCreateInfoKHR dci = {.type = XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR, .systemId = xr.sys, .pfnGetInstanceProcAddr = own_gipa,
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

// The headset's thread's: what a screen was made of, once nobody can reach it.
static void screen_free(Screen* s) {
    Screen old;
    pthread_mutex_lock(d1vk_lock());  // a present records and submits without letting go of it
    old = *s;
    *s = (Screen){.want_w = old.want_w, .want_h = old.want_h};
    if (old.mid) vkDeviceWaitIdle(d1vk_device());
    pthread_mutex_unlock(d1vk_lock());
    if (old.mid) vkDestroyImage(d1vk_device(), old.mid, NULL);
    if (old.mid_mem) vkFreeMemory(d1vk_device(), old.mid_mem, NULL);
    if (!old.sc) return;
    int locked = queue_enter();
    xrDestroySwapchain(old.sc);
    queue_leave(locked);
}

static int mid_make(Screen* s) {
    VkDevice dev = d1vk_device();
    VkImageCreateInfo ii = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = xr.raw,
                            .extent = {s->w, s->h, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
                            .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                            .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    if (vkCreateImage(dev, &ii, NULL, &s->mid)) { s->mid = VK_NULL_HANDLE; return 0; }
    VkMemoryRequirements mr;
    vkGetImageMemoryRequirements(dev, s->mid, &mr);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size, d1vk_find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    if (vkAllocateMemory(dev, &ai, NULL, &s->mid_mem)) { s->mid_mem = VK_NULL_HANDLE; return 0; }
    return vkBindImageMemory(dev, s->mid, s->mid_mem, 0) == VK_SUCCESS;
}

// The headset's thread's: the swapchain for the pictures the present has, `across` of them side by side: their shape, no larger than the
// headset takes.
static void screen_make(Screen* s, u32 across) {
    pthread_mutex_lock(d1vk_lock());
    u32 w = s->want_w, h = s->want_h;
    int have = s->for_w == w && s->for_h == h;
    pthread_mutex_unlock(d1vk_lock());
    if (have || !w || !h) return;
    screen_free(s);
    Screen n = {.for_w = w, .for_h = h};
    double k = 1.0;
    if (xr.max_w && (double)w * across > xr.max_w) k = (double)xr.max_w / across / w;
    if (xr.max_h && h * k > xr.max_h) k = (double)xr.max_h / h;
    n.w = (u32)(w * k) * across;
    n.h = (u32)(h * k);
    XrSwapchainCreateInfo ci = {.type = XR_TYPE_SWAPCHAIN_CREATE_INFO, .usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT,
                                .format = xr.format, .sampleCount = 1, .width = n.w, .height = n.h, .faceCount = 1, .arraySize = 1, .mipCount = 1};
    XrSwapchainImageVulkan2KHR im[MAX_XR_IMAGES];
    for (u32 i = 0; i < MAX_XR_IMAGES; i++) im[i] = (XrSwapchainImageVulkan2KHR){.type = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR};
    u32 count = 0;
    int ok = 0;
    if (n.w && n.h) {
        int locked = queue_enter();
        ok = xr_ok(xrCreateSwapchain(xr.session, &ci, &n.sc), "xrCreateSwapchain");
        if (!ok) n.sc = XR_NULL_HANDLE;
        ok = ok && xr_ok(xrEnumerateSwapchainImages(n.sc, MAX_XR_IMAGES, &count, (XrSwapchainImageBaseHeader*)im), "xrEnumerateSwapchainImages");
        queue_leave(locked);
        ok = ok && mid_make(&n);
    }
    for (u32 i = 0; i < count; i++) n.img[i] = im[i].image;
    pthread_mutex_lock(d1vk_lock());
    n.want_w = s->want_w, n.want_h = s->want_h;
    *s = n;
    pthread_mutex_unlock(d1vk_lock());
    if (ok) { d1_log("[xr] %s %ux%u, %u images", across > 1 ? "stereo picture, both eyes" : "screen picture", n.w, n.h, count); return; }
    d1_log("[xr] no screen for a %ux%u picture", w, h);
    screen_free(s);
    pthread_mutex_lock(d1vk_lock());
    s->for_w = w, s->for_h = h;
    pthread_mutex_unlock(d1vk_lock());
}

// The headset's thread's: a free image for the next picture. It doesn't wait for one: while the headset still reads them all, the
// present leaves its picture out and the game goes on.
static void screen_next(Screen* s) {
    if (!s->sc || s->state != IMG_NONE) return;  // (only this thread takes a state away from NONE)
    int locked = queue_enter();
    XrSwapchainImageAcquireInfo ai = {.type = XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (!s->acquired) s->acquired = XR_SUCCEEDED(xrAcquireSwapchainImage(s->sc, &ai, &s->idx)) && s->idx < MAX_XR_IMAGES;
    XrSwapchainImageWaitInfo wi = {.type = XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, .timeout = 0};
    XrResult r = s->acquired ? xrWaitSwapchainImage(s->sc, &wi) : XR_TIMEOUT_EXPIRED;
    queue_leave(locked);
    if (r == XR_TIMEOUT_EXPIRED || XR_FAILED(r)) return;  // still acquired: waited for again next time
    s->acquired = 0;
    pthread_mutex_lock(d1vk_lock());
    s->state = IMG_READY;
    pthread_mutex_unlock(d1vk_lock());
}

// The headset's thread's: what the present has put into the image goes to the headset, a pair together with its head pose.
static void screen_hand_over(Screen* s) {
    pthread_mutex_lock(d1vk_lock());
    int filled = s->state == IMG_FILLED;
    if (filled) {
        s->state = IMG_NONE;
        if (s == &xr.eyes) xr.seen = xr.filled;
    }
    pthread_mutex_unlock(d1vk_lock());
    if (!filled) return;
    XrSwapchainImageReleaseInfo ri = {.type = XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    int locked = queue_enter();
    XrResult r = xrReleaseSwapchainImage(s->sc, &ri);
    queue_leave(locked);
    if (!xr_ok(r, "xrReleaseSwapchainImage")) return;
    if (!s->shown) d1_log(s == &xr.eyes ? "[xr] the game is in stereo in the headset" : s == &xr.mark ? "[xr] marks can be shown: where the gun points, and what the hands reach for" :
                          s == &xr.hud ? "[xr] the interface hangs before the player" :
                          "[xr] the game's picture is on the headset's screen");
    s->shown = 1;
}

// The present's: is it one for pictures of w x h, and can one go into it now?
static int screen_fits(Screen* s, u32 w, u32 h) {
    s->want_w = w, s->want_h = h;  // (made by the headset's thread)
    return s->sc && s->for_w == w && s->for_h == h;
}
static int screen_ready(Screen* s, u32 w, u32 h) { return screen_fits(s, w, h) && s->state != IMG_NONE; }

static const VkImageSubresourceLayers k_layer = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};

// The source into one of `across` parts of s->mid, which is in TRANSFER_DST_OPTIMAL.
static void to_mid(VkCommandBuffer cb, Screen* s, const D1XrPicture* p, u32 part, u32 across) {
    int win = p->pic == p->win;
    if (win) image_barrier(cb, p->win, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    s32 w = (s32)(s->w / across), x = w * (s32)part;
    VkImageBlit bl = {k_layer, {{p->x, p->y, 0}, {p->x + (s32)p->w, p->y + (s32)p->h, 1}}, k_layer, {{x, 0, 0}, {x + w, (s32)s->h, 1}}};
    if (p->eyes) bl.srcSubresource.baseArrayLayer = part;
    vkCmdBlitImage(cb, p->pic, win ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : p->layout, s->mid, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_LINEAR);
    if (win) image_barrier(cb, p->win, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
}

static void mid_to(VkCommandBuffer cb, Screen* s, VkImageLayout to) {
    image_barrier(cb, s->mid, s->at, to);  // (from a layout to itself: only the order of the two writes)
    s->at = to;
}

// The marks' colours; red, green and blue already carry the see-through. The first is where the gun points, the others are d1vrcarry.h's.
static const float k_mark[1 + D1VC_LOOKS][4] = {
    {0.75f, 0.12f, 0.05f, 0.80f},
    [1 + D1VC_MAGAZINE] = {0.55f, 0.36f, 0.08f, 0.60f}, [1 + D1VC_MAGAZINE_NEAR] = {0.20f, 0.80f, 0.30f, 0.85f},
    [1 + D1VC_PLACE] = {0.10f, 0.25f, 0.45f, 0.45f}, [1 + D1VC_PLACE_NEAR] = {0.25f, 0.65f, 0.85f, 0.85f}};
enum { MARK_PX = 8, MARK_KINDS = 1 + D1VC_LOOKS };
// With the first picture that goes to the headset once the marks have an image: their colours, for good.
static void fill_mark(VkCommandBuffer cb) {
    if (!screen_ready(&xr.mark, MARK_PX * MARK_KINDS, MARK_PX) || xr.mark.state != IMG_READY) return;
    VkImage out = xr.mark.img[xr.mark.idx];
    VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    image_barrier(cb, out, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    for (s32 i = 0; i < MARK_KINDS; i++) {
        VkClearColorValue c;
        memcpy(c.float32, k_mark[i], sizeof c.float32);
        mid_to(cb, &xr.mark, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdClearColorImage(cb, xr.mark.mid, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &c, 1, &all);
        mid_to(cb, &xr.mark, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkImageCopy r = {k_layer, {i * MARK_PX, 0, 0}, k_layer, {i * MARK_PX, 0, 0}, {MARK_PX, MARK_PX, 1}};
        vkCmdCopyImage(cb, xr.mark.mid, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    }
    image_barrier(cb, out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    xr.marked = 1;
}

// The interface's panel for this pair. It holds light already, and the headset's image is told so: the blit writes the codes.
static void to_panel(VkCommandBuffer cb, const D1XrPicture* p) {
    Screen* s = &xr.hud;
    if (!p->hud || !screen_ready(s, p->hud_w, p->hud_h)) return;  // (while the headset still reads them all: the last one stays)
    VkImage out = s->img[s->idx];
    VkImageBlit bl = {k_layer, {{0, 0, 0}, {(s32)p->hud_w, (s32)p->hud_h, 1}}, k_layer, {{0, 0, 0}, {(s32)s->w, (s32)s->h, 1}}};
    image_barrier(cb, out, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdBlitImage(cb, p->hud, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_LINEAR);
    image_barrier(cb, out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    xr.hud_put = 1;
}

static void to_headset(VkCommandBuffer cb, Screen* s) {
    VkImage out = s->img[s->idx];
    mid_to(cb, s, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    image_barrier(cb, out, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy c = {k_layer, {0, 0, 0}, k_layer, {0, 0, 0}, {s->w, s->h, 1}};
    vkCmdCopyImage(cb, s->mid, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    image_barrier(cb, out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);  // what the runtime expects back
    xr.pending = s;
    if (s == &xr.eyes && (xr.mark_on || xr.hints_on) && !xr.mark.shown) fill_mark(cb);
}
// ... and what lies over the pair
static void pair_to_headset(VkCommandBuffer cb, const D1XrPicture* p) {
    to_headset(cb, &xr.eyes);
    to_panel(cb, p);
    xr.hud_next = p->hud != VK_NULL_HANDLE;
    if (p->hud) xr.hud_width = p->hud_width, xr.hud_dist = p->hud_dist;
}

static int record_flat(VkCommandBuffer cb, const D1XrPicture* p) {
    D1XrPicture win = {.win = p->win, .pic = p->win, .w = p->win_size.width, .h = p->win_size.height};
    if (p->plain && p->pic != p->win && p->h > p->win_size.height) win = *p;  // a small window: the game's own picture is sharper
    if (!screen_ready(&xr.flat, win.w, win.h)) return 0;
    mid_to(cb, &xr.flat, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    to_mid(cb, &xr.flat, &win, 0, 1);
    to_headset(cb, &xr.flat);
    return 1;
}

// The eyes come in turn, which flickers in the window: it keeps the left one. An eye's picture isn't in the shape its pixels say, so the part of it
// that looks right in the window's shape is taken.
static void record_window(VkCommandBuffer cb, const D1XrPicture* p, Screen* s) {
    if (xr.window == WIN_EYES || !(xr.left_tan[1] > xr.left_tan[0]) || !(xr.left_tan[2] > xr.left_tan[3])) return;
    float w = (float)(s->w / 2), h = (float)s->h, x0 = 0, x1 = w, y0 = 0, y1 = h;
    u32 eyes = xr.window == WIN_PAIR ? 2 : 1, each = p->win_size.width / eyes;
    if (xr.window != WIN_FULL) {
        float across = xr.left_tan[1] - xr.left_tan[0], up = xr.left_tan[2] - xr.left_tan[3], shape = (float)each / (float)p->win_size.height;
        float cx = -xr.left_tan[0] / across * w, cy = xr.left_tan[2] / up * h;  // straight ahead
        float half_x = fminf(cx, w - cx), half_y = half_x / w * across / shape / up * h;
        if (half_y > fminf(cy, h - cy)) { half_y = fminf(cy, h - cy); half_x = half_y / h * up * shape / across * w; }
        x0 = cx - half_x; x1 = cx + half_x; y0 = cy - half_y; y1 = cy + half_y;
        if (x1 - x0 < 16 || y1 - y0 < 16) return;
    }
    mid_to(cb, s, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkImageBlit bl[2];
    for (u32 e = 0; e < eyes; e++) {  // (both eyes have the same edges, D1_VR_FRUSTUM=both, so the same part of each is taken)
        s32 from = (s32)(s->w / 2 * e), to = (s32)(each * e);
        bl[e] = (VkImageBlit){k_layer, {{from + (s32)x0, (s32)y0, 0}, {from + (s32)x1, (s32)y1, 1}}, k_layer, {{to, 0, 0}, {to + (s32)each, (s32)p->win_size.height, 1}}};
    }
    vkCmdBlitImage(cb, s->mid, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, p->win, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, eyes, bl, VK_FILTER_LINEAR);
}

static int record_eye(VkCommandBuffer cb, const D1XrPicture* p) {
    u32 pair = d1_vr_pair(p->tag);
    Screen* s = &xr.eyes;
    if (p->eyes) {  // one frame has both
        xr.left = 0;
        if (!p->w || !p->h || !screen_fits(s, p->w, p->h) || !d1_vr_drawn(pair, xr.next.eye, xr.next.tan, &xr.next.ns)) return 0;
        mid_to(cb, s, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        to_mid(cb, s, p, 0, 2);
        to_mid(cb, s, p, 1, 2);
        memcpy(xr.left_tan, xr.next.tan[0], sizeof xr.left_tan);
        record_window(cb, p, s);
        if (!screen_ready(s, p->w, p->h)) return 0;
        pair_to_headset(cb, p);
        return 1;
    }
    if (!d1_vr_eye(p->tag)) {
        xr.left = 0;
        if (!p->w || !p->h || !screen_fits(s, p->w, p->h)) return 0;
        if (xr.window == WIN_PAIR && s->at != VK_IMAGE_LAYOUT_UNDEFINED) record_window(cb, p, s);  // the last pair, until this one is whole
        mid_to(cb, s, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        to_mid(cb, s, p, 0, 2);
        xr.left = pair;
        if (!d1_vr_edges(p->tag, xr.left_tan)) memset(xr.left_tan, 0, sizeof xr.left_tan);
        if (xr.window != WIN_PAIR) record_window(cb, p, s);
        return 0;  // nothing to hand over yet
    }
    int whole = xr.left == pair && s->for_w == p->w && s->for_h == p->h;
    xr.left = 0;
    if (whole) {
        mid_to(cb, s, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        to_mid(cb, s, p, 1, 2);  // before the window changes: it may be where the picture is
        record_window(cb, p, s);
    }
    if (!whole || !d1_vr_drawn(pair, xr.next.eye, xr.next.tan, &xr.next.ns) || !screen_ready(s, p->w, p->h)) return 0;
    pair_to_headset(cb, p);
    return 1;
}

int d1_xr_record(VkCommandBuffer cb, const D1XrPicture* p) {
    xr.pending = NULL;
    xr.marked = xr.hud_put = 0;
    if (!xr.on || !atomic_load(&xr.running) || !p->win_size.width || !p->win_size.height) return 0;
    // (a frame meant for both eyes that has one picture after all is shown flat, like a menu; so is a world still full of holes)
    if (p->tag && (p->eyes || !d1_vr_both()) && !d1_vr_settling()) { xr.flat_run = 0; return record_eye(cb, p); }
    // one or two pictures without a label between pairs are not a menu: the last pair stays
    if (xr.stereo && ++xr.flat_run < 3) return 0;
    xr.stereo = 0;
    return record_flat(cb, p);
}

void d1_xr_submitted(void) {
    Screen* s = xr.pending;
    xr.pending = NULL;
    if (!s) return;
    s->state = IMG_FILLED;
    if (xr.marked) xr.mark.state = IMG_FILLED;
    if (xr.hud_put) xr.hud.state = IMG_FILLED;
    xr.marked = xr.hud_put = 0;
    if (s != &xr.eyes) return;
    xr.stereo = 1;
    xr.hud_on = xr.hud_next;
    xr.filled = xr.next;
    u64 lag = xr_now() - xr.filled.ns;
    pthread_mutex_lock(&pose.m);
    pose.lag_ns = pose.lag_ns ? (pose.lag_ns * 7 + lag) / 8 : lag;
    pthread_mutex_unlock(&pose.m);
}

// ------------------------------------------------------------------------------------------
// The headset's side

static const u64 k_stale_ns = 500000000ull;  // the headset's thread hasn't said anything for so long: it is stuck, or the headset is off

// A picture before the player, standing as f says. Bent, it is part of a cylinder round the point it stands around: all of it is `dist`
// away and faces the eye, so looking from one end to the other is turning the eyes, nothing else. Either way it is as wide to the eye as
// something `width` metres wide would be at that distance.
typedef union { XrCompositionLayerBaseHeader base; XrCompositionLayerQuad flat; XrCompositionLayerCylinderKHR bent; } Panel;
static float panel_reach(float width, float dist) { return atanf(width * 0.5f / dist); }  // half of that, as an angle
static Panel panel_layer(const Standing* f, const Screen* s, float width, float dist, float tilt, XrCompositionLayerFlags flags) {
    D1VrPose p = d1_vr_before(&f->at, xr.curve ? 0 : dist, tilt);
    XrPosef at = {{p.q[0], p.q[1], p.q[2], p.q[3]}, {p.pos[0], p.pos[1], p.pos[2]}};
    XrSwapchainSubImage sub = {.swapchain = s->sc, .imageRect = {{0, 0}, {(s32)s->w, (s32)s->h}}};
    float shape = (float)s->w / (float)s->h;
    if (xr.curve)
        return (Panel){.bent = {.type = XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR, .layerFlags = flags, .space = xr.space, .eyeVisibility = XR_EYE_VISIBILITY_BOTH, .subImage = sub,
                                .pose = at, .radius = dist, .centralAngle = 2 * panel_reach(width, dist), .aspectRatio = shape}};
    return (Panel){.flat = {.type = XR_TYPE_COMPOSITION_LAYER_QUAD, .layerFlags = flags, .space = xr.space, .eyeVisibility = XR_EYE_VISIBILITY_BOTH, .subImage = sub,
                            .pose = at, .size = {width, width / shape}}};
}

// The pair as it was drawn: each eye's own place, and the angles its picture really covers.
static void eye_views(XrCompositionLayerProjectionView v[2]) {
    s32 w = (s32)xr.eyes.w / 2;
    for (int e = 0; e < 2; e++) {
        const D1VrPose* p = &xr.seen.eye[e];
        const float* t = xr.seen.tan[e];
        v[e] = (XrCompositionLayerProjectionView){
            .type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW,
            .pose = {{p->q[0], p->q[1], p->q[2], p->q[3]}, {p->pos[0], p->pos[1], p->pos[2]}},
            .fov = {atanf(t[0]), atanf(t[1]), atanf(t[2]), atanf(t[3])},
            .subImage = {.swapchain = xr.eyes.sc, .imageRect = {{e * w, 0}, {w, (s32)xr.eyes.h}}}};
    }
}

static int locate_head(XrTime at, D1VrHead* out) {
    XrViewLocateInfo li = {.type = XR_TYPE_VIEW_LOCATE_INFO, .viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, .displayTime = at, .space = xr.space};
    XrViewState st = {.type = XR_TYPE_VIEW_STATE};
    XrView v[2] = {{.type = XR_TYPE_VIEW}, {.type = XR_TYPE_VIEW}};
    u32 n = 0;
    const XrViewStateFlags need = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT;
    if (XR_FAILED(xrLocateViews(xr.session, &li, &st, 2, &n, v)) || n != 2 || (st.viewStateFlags & need) != need) return 0;
    for (int e = 0; e < 2; e++) {
        out->eye[e] = (D1VrPose){{v[e].pose.position.x, v[e].pose.position.y, v[e].pose.position.z},
                                 {v[e].pose.orientation.x, v[e].pose.orientation.y, v[e].pose.orientation.z, v[e].pose.orientation.w}};
        out->tan[e][0] = tanf(v[e].fov.angleLeft);
        out->tan[e][1] = tanf(v[e].fov.angleRight);
        out->tan[e][2] = tanf(v[e].fov.angleUp);
        out->tan[e][3] = tanf(v[e].fov.angleDown);
    }
    return 1;
}
// The headset's thread's, at the start of its frame. The moment a picture begun now will be seen, on the runtime's clock.
static XrTime head_publish(XrTime display, u64 period) {
    pthread_mutex_lock(&pose.m);
    u64 lag = pose.lag_ns < 100000000ull ? pose.lag_ns : 100000000ull;
    pthread_mutex_unlock(&pose.m);
    if (period < 1000000ull || period > 100000000ull) period = 11111111ull;  // a runtime that doesn't say
    XrTime seen = display + (XrTime)lag;
    D1VrHead h[2];
    int ok = locate_head(seen, &h[0]) && locate_head(seen + (XrTime)period, &h[1]);
    pthread_mutex_lock(&pose.m);
    if (ok) memcpy(pose.head, h, sizeof h);
    pose.tracked = ok;
    pose.told_ns = xr_now();
    pose.period_ns = period;
    pthread_mutex_unlock(&pose.m);
    return seen;
}
// Any thread's: the head for a picture begun now.
static int headset_eyes(D1VrHead* out) {
    if (!atomic_load(&xr.running)) return 0;
    D1VrHead h[2];
    pthread_mutex_lock(&pose.m);
    u64 since = xr_now() - pose.told_ns;
    int ok = pose.tracked && pose.told_ns && since < k_stale_ns;
    float t = ok ? fminf((float)since / (float)pose.period_ns, 2.0f) : 0;
    if (ok) memcpy(h, pose.head, sizeof h);
    pthread_mutex_unlock(&pose.m);
    if (!ok) return 0;
    *out = h[0];
    for (int e = 0; e < 2; e++) d1_vr_between(&h[0].eye[e], &h[1].eye[e], t, &out->eye[e]);
    return 1;
}

// The flat screen or the interface's panel, in a frame that shows it at `now`: before the player when it comes up and when they recentre, and
// coming along when they have turned away from it. While the headset doesn't know where the head is, it stays.
static void standing_moves(Standing* s, float width, float dist, XrTime now, const char* name) {
    D1VrHead h;
    D1VrPose head;
    float dt = s->seen && now > s->seen ? (float)(now - s->seen) * 1e-9f : 0;
    s->seen = now;
    if (!headset_eyes(&h)) return;
    d1_vr_between(&h.eye[0], &h.eye[1], 0.5f, &head);
    if (d1_vr_follow(&s->at, &head, panel_reach(width, dist), dt, !xr.follow) == FOLLOW_COMES && s->came++ < 5)
        d1_log("[xr] the player has turned away from the %s: it comes round", name);
}
static void stand_anew(void) { xr.screen.at.placed = xr.panel.at.placed = 0; }

// The marks, over the picture and at their real distance.
static XrCompositionLayerQuad mark_quad(int kind, const D1VrPose* p, float w, float h) {
    return (XrCompositionLayerQuad){  // (a pixel off the edges: its neighbour's colour must not shine through)
        .type = XR_TYPE_COMPOSITION_LAYER_QUAD, .layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT, .space = xr.space,
        .eyeVisibility = XR_EYE_VISIBILITY_BOTH, .subImage = {.swapchain = xr.mark.sc, .imageRect = {{kind * MARK_PX + 1, 1}, {MARK_PX - 2, MARK_PX - 2}}},
        .pose = {{p->q[0], p->q[1], p->q[2], p->q[3]}, {p->pos[0], p->pos[1], p->pos[2]}}, .size = {w, h}};
}
static u32 mark_layers(XrTime at, XrCompositionLayerQuad q[1 + D1VC_MARKS]) {
    D1VrPose aim, p;
    D1VrHead head;
    float size;
    u32 n = 0;
    if (!xr.mark.shown || !headset_eyes(&head)) return 0;
    if (xr.hints_on) {
        D1VrCarryMark m[D1VC_MARKS];
        for (int i = 0, k = d1_vr_carry_marks(&head, m); i < k; i++) q[n++] = mark_quad(1 + m[i].look, &m[i].at, m[i].w, m[i].h);
    }
    // where the gun points, over the others: with the newest hand, for the moment this frame is shown
    if (xr.mark_on && d1_xrin_points(xr.space, at, &aim) && d1_vr_mark(&aim, &head, &p, &size)) q[n++] = mark_quad(0, &p, size, size);
    return n;
}

// 0: the session is over for good.
static int pump_events(void) {
    XrEventDataBuffer ev = {.type = XR_TYPE_EVENT_DATA_BUFFER};
    int alive = 1;
    while (xrPollEvent(xr.inst, &ev) == XR_SUCCESS) {
        if (ev.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) alive = 0;
        if (ev.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {  // the headset's own recentre
            xr.moved = 1;
            xr.moved_at = ((const XrEventDataReferenceSpaceChangePending*)&ev)->changeTime;
            d1_vr_recenter();
            d1_vr_carry_recentred();
        }
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            XrSessionState st = ((const XrEventDataSessionStateChanged*)&ev)->state;
            if (st == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo bi = {.type = XR_TYPE_SESSION_BEGIN_INFO, .primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
                if (xr_ok(xrBeginSession(xr.session, &bi), "xrBeginSession")) {
                    atomic_store(&xr.running, 1);
                    stand_anew();  // put on again, perhaps elsewhere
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

// The player asked for it with the controllers: the screen comes to where they face now, and leaning starts from here.
static void recenter(void) {
    D1VrHead h;
    D1VrPose at;
    if (!headset_eyes(&h)) return;
    d1_vr_recenter_at(&h, &at);
    stand_anew();
}

// One headset frame. 0: the session is lost.
static int headset_frame(void) {
    XrFrameWaitInfo wi = {.type = XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState fs = {.type = XR_TYPE_FRAME_STATE};
    XrResult r = xrWaitFrame(xr.session, &wi, &fs);  // sleeps until the headset wants a frame: no lock held
    if (XR_FAILED(r)) return xr_ok(r, "xrWaitFrame");
    u64 period = fs.predictedDisplayPeriod > 0 ? (u64)fs.predictedDisplayPeriod : 0;
    XrTime seen = head_publish(fs.predictedDisplayTime, period);
    D1VrHead head;
    if (d1_xrin_frame(xr.session, xr.space, seen, period, headset_eyes(&head) ? &head : NULL)) recenter();
    XrFrameBeginInfo bi = {.type = XR_TYPE_FRAME_BEGIN_INFO};
    int locked = queue_enter();
    r = xrBeginFrame(xr.session, &bi);
    queue_leave(locked);
    if (XR_FAILED(r)) return xr_ok(r, "a headset frame");
    screen_hand_over(&xr.flat);
    screen_hand_over(&xr.eyes);
    screen_hand_over(&xr.hud);
    if (!xr.mark.shown) screen_hand_over(&xr.mark);
    pthread_mutex_lock(d1vk_lock());
    int stereo = xr.stereo && xr.eyes.shown, any = stereo || xr.flat.shown, hud = stereo && xr.hud_on && xr.hud.shown;
    float width = xr.hud_width, dist = xr.hud_dist;
    pthread_mutex_unlock(d1vk_lock());
    if (xr.moved && fs.predictedDisplayTime >= xr.moved_at) { xr.moved = 0; stand_anew(); }  // from here on the poses are the moved room's
    Panel screen, panel;
    XrCompositionLayerProjectionView views[2];
    XrCompositionLayerProjection world = {.type = XR_TYPE_COMPOSITION_LAYER_PROJECTION, .space = xr.space, .viewCount = 2, .views = views};
    if (stereo) eye_views(views);
    else if (any) {
        standing_moves(&xr.screen, xr.width, xr.dist, fs.predictedDisplayTime, "screen");
        screen = panel_layer(&xr.screen, &xr.flat, xr.width, xr.dist, 0, 0);
    }
    if (hud) {  // a little down: that is where eyes rest
        standing_moves(&xr.panel, width, dist, fs.predictedDisplayTime, "interface");
        panel = panel_layer(&xr.panel, &xr.hud, width, dist, 8 * VRF_DEG, XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT);
    }
    if (xr.follow) (stereo ? &xr.screen : &xr.panel)->at.placed = 0;  // when it comes up again, it is where the player faces then
    XrCompositionLayerQuad mark[1 + D1VC_MARKS];
    u32 marks = stereo ? mark_layers(fs.predictedDisplayTime, mark) : 0;
    const XrCompositionLayerBaseHeader* layers[3 + D1VC_MARKS] = {stereo ? (const XrCompositionLayerBaseHeader*)&world : &screen.base};
    u32 n = 1;
    if (hud) layers[n++] = &panel.base;
    for (u32 i = 0; i < marks; i++) layers[n++] = (const XrCompositionLayerBaseHeader*)&mark[i];
    XrFrameEndInfo ei = {.type = XR_TYPE_FRAME_END_INFO, .displayTime = fs.predictedDisplayTime, .environmentBlendMode = xr.blend,
                         .layerCount = fs.shouldRender && any && d1_vr_blink(&xr.blink, stereo, xr_now()) ? n : 0, .layers = layers};
    screen_next(&xr.flat);  // before the wait: the pictures that come during it have to go somewhere
    screen_next(&xr.eyes);
    screen_next(&xr.hud);
    locked = queue_enter();
    r = xrEndFrame(xr.session, &ei);  // some runtimes wait for the headset in here
    queue_leave(locked);
    if (XR_FAILED(r)) return xr_ok(r, "a headset frame");
    screen_make(&xr.flat, 1);
    screen_make(&xr.eyes, 2);
    screen_make(&xr.hud, 1);
    if (xr.mark_on || xr.hints_on) screen_make(&xr.mark, 1);
    screen_next(&xr.flat);
    screen_next(&xr.eyes);
    screen_next(&xr.hud);
    if (!xr.mark.shown) screen_next(&xr.mark);
    return 1;
}

#ifdef _WIN32
void d1w_prof_add(const char* name);  // win32.c
#endif
static void* headset_thread(void* arg) {
    (void)arg;
    pthread_setname_np(pthread_self(), "d1 headset");  // for the log's [cpu] line
#ifdef _WIN32
    d1w_prof_add("headset");
#endif
    while (pump_events()) {
        if (!atomic_load(&xr.running)) usleep(20000);
        else if (!headset_frame()) break;
    }
    d1_xrin_stop();
    atomic_store(&xr.running, 0);
    screen_free(&xr.flat);
    screen_free(&xr.eyes);
    screen_free(&xr.hud);
    screen_free(&xr.mark);
    int locked = queue_enter();
    xrDestroySession(xr.session);
    queue_leave(locked);
    pthread_mutex_lock(d1vk_lock());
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
    const char *dot = getenv("D1_VR_DOT"), *follow = getenv("D1_VR_FOLLOW");
    xr.follow = !(follow && !strcmp(follow, "0"));
    xr.mark_on = !(dot && !strcmp(dot, "0"));
    const char* hints = getenv("D1_VR_HINTS");
    xr.hints_on = !(hints && !strcmp(hints, "0"));
    return pick_format();
}

void d1_xr_start(VkInstance inst, VkPhysicalDevice pd, VkDevice dev, u32 qfam) {
    if (!xr.on) return;
    xr.width = d1_vr_env("D1_VR_SCREEN_WIDTH", 3.0f, 0.5f, 20.0f);
    xr.dist = d1_vr_env("D1_VR_SCREEN_DISTANCE", 2.5f, 0.5f, 20.0f);
    const char* e = getenv("D1_VR_WINDOW");
    xr.window = e && !strcmp(e, "full") ? WIN_FULL : e && !strcmp(e, "eyes") ? WIN_EYES : e && (!strcmp(e, "pair") || !strcmp(e, "both")) ? WIN_PAIR : WIN_LEFT;
    int locked = queue_enter();
    int ok = session_make(inst, pd, dev, qfam);
    if (!ok && xr.session) { xrDestroySession(xr.session); xr.session = XR_NULL_HANDLE; }
    queue_leave(locked);
    if (ok) d1_xrin_attach(xr.inst, xr.session);  // without the controllers the game is in the headset all the same
    pthread_t t;
    if (!ok) { d1_xr_off("the session could not be made"); return; }
    if (pthread_create(&t, NULL, headset_thread, NULL)) { d1_xr_off("no thread for the headset"); return; }
    pthread_detach(t);
    d1_vr_source(headset_eyes);
    d1_vr_hand_source(d1_xrin_hands);
    d1_log("[xr] VR session ready: a %s screen %.1f m wide, %.1f m away, that %s", xr.curve ? "curved" : "flat", xr.width, xr.dist,
           xr.follow ? "comes along when you turn away" : "stays where it is until you recentre (D1_VR_FOLLOW=0)");
}

#endif

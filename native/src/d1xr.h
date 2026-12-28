// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the game in a PC VR headset, through OpenXR (d1xr.c). Off unless D1_VR=1 (its window on a virtual screen) or
// D1_VR=2 (in stereo, where d1vr.c can; on the screen otherwise).
// Every call here is safe with VR off, without a headset and in a build without the OpenXR headers:
// it then answers 0 and the caller goes on as it always did.
#pragma once
#include "vk_int.h"

// Vulkan startup (vk.c, dev_init). OpenXR has to make the instance and the device, and names the graphics card.
// 1: made. 0: the caller makes its own.
int d1_xr_create_instance(PFN_vkGetInstanceProcAddr gipa, const VkInstanceCreateInfo* ci, VkInstance* out);
VkPhysicalDevice d1_xr_physical(VkInstance inst);  // the card the headset is on, or VK_NULL_HANDLE
int d1_xr_create_device(PFN_vkGetInstanceProcAddr gipa, VkPhysicalDevice pd, const VkDeviceCreateInfo* ci, VkDevice* out);
void d1_xr_off(const char* why);                   // before d1_xr_start: no VR this run

// Once the window exists: the session, and the thread that keeps the headset's own frame rate.
void d1_xr_start(VkInstance inst, VkPhysicalDevice pd, VkDevice dev, u32 qfam);

// What a present has to show. win: the finished window picture, in TRANSFER_DST_OPTIMAL before and after. pic: the game's own
// picture without the window's extras, in layout (one a blit can read), at x, y, w, h; it may be win itself. tag: d1vr.h.
typedef struct {
    VkImage win;
    VkExtent2D win_size;
    VkImage pic;
    VkImageLayout layout;
    s32 x, y;
    u32 w, h;
    u32 tag;
    int eyes;     // pic has a picture for each eye, as its layers 0 and 1 (D1_VR=3)
    int plain;  // the window has nothing the game's picture hasn't: no panel, no overlay
    VkImage hud;  // the interface's own, in TRANSFER_SRC_OPTIMAL: light, times how much of it covers. Or none
    u32 hud_w, hud_h;
    float hud_width, hud_dist;  // metres: how it hangs before the player
} D1XrPicture;
// At each present, with d1vk_lock() held from the first call to the second. Never waits for the headset.
// 1: call d1_xr_submitted() once cb is submitted.
int d1_xr_record(VkCommandBuffer cb, const D1XrPicture* p);
void d1_xr_submitted(void);

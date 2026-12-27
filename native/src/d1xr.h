// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the game on a virtual screen in a PC VR headset, through OpenXR (d1xr.c). Off unless D1_VR=1.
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

// At each present, with d1vk_lock() held from the first call to the second. Never waits for the headset.
// win: the finished window picture, in TRANSFER_DST_OPTIMAL before and after. 1: call d1_xr_submitted()
// once cb is submitted.
int d1_xr_record(VkCommandBuffer cb, VkImage win, VkExtent2D size);
void d1_xr_submitted(void);

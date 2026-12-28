// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the headset's two controllers, for D1_VR=1 and 2 (d1xrinput.c). They play the game's own pad (d1vrpad.h has the
// layout), beside a real one, the keyboard and the mouse. Every call is safe with VR off and in a build without the OpenXR
// headers.
#pragma once
#include "d1.h"
#include "d1vr.h"

// Any thread; the last headset frame's. 1: a controller is on, and they are ours.
int d1_xrin_get(PadState* out);              // what they press, as the game's pad
int d1_xrin_hands(D1VrHands* out);           // where the hands are when a picture begun now is seen, as the head: for everything done by a motion
void d1_xrin_rumble(u8 large, u8 small);     // the game's vibration, until the next call

// What the player presses for one of the game's pad buttons (D1VP_* in d1vrpad.h, or a whole stick), as the name of its picture
// (d1vrart.h): "X", or "RS_+X" for X with the right stick's click held. Any thread, also before there is a headset. Several ways of
// the d-pad at once are one picture. 0: nothing on these controllers does it.
enum { D1_XRIN_LSTICK = 0x200000, D1_XRIN_RSTICK = 0x400000, D1_XRIN_NAME = 12 };
enum { D1_XRIN_AUTO, D1_XRIN_TOUCH, D1_XRIN_INDEX, D1_XRIN_ON_FOOT = 8 };  // whose buttons: the controllers' in the hands, or always these;
// | ON_FOOT: as they are for a Guardian on foot, whatever is on the screen now (else as they are now: menus and vehicles have another layout)
int d1_xrin_shows(u32 button, int whose, char name[D1_XRIN_NAME]);

#if defined(__has_include)
#if __has_include(<openxr/openxr.h>)
#ifndef XR_NO_PROTOTYPES
#define XR_NO_PROTOTYPES
#endif
#include <openxr/openxr.h>
// For d1xr.c, the session's owner.
// Before xrCreateInstance: puts the extensions the controllers want and the runtime has into ext, and returns how many (0 or 1).
u32 d1_xrin_extensions(PFN_xrGetInstanceProcAddr get, const char** ext);
void d1_xrin_attach(XrInstance inst, XrSession session);  // once, before the first headset frame, without d1vk_lock()
// Each headset frame, on its thread; space, time and period: what the hands are to be located in, for when, and how long until the
// next frame (ns); head: the eyes at that moment, NULL if they aren't known. 1: the player asks for a recentre.
int d1_xrin_frame(XrSession session, XrSpace space, XrTime time, u64 period, const D1VrHead* head);
int d1_xrin_points(XrSpace space, XrTime time, D1VrPose* aim);  // the headset's thread's: where the gun's hand points at that moment. 1: known
void d1_xrin_stop(void);                                  // before the session goes
#endif
#endif

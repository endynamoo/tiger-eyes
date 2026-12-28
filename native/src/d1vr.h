// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: head tracking and stereo (D1_VR=2), between the game's camera (d1interp.c, d1mouse.c, d1rate.c) and
// the headset (d1xr.c). See d1vr.c for how the two eyes are made.
//
// OpenXR's axes: x right, y up, -z ahead, metres. The game's: z up, right-handed, x ahead at yaw 0.
#pragma once
#include "d1.h"
#include "eyes.h"

typedef struct { float pos[3], q[4]; } D1VrPose;                    // OpenXR's axes; q is xyzw
typedef struct { D1VrPose eye[2]; float tan[2][4]; } D1VrHead;       // left, right; tan: left, right, up, down (left and down negative)
void d1_vr_between(const D1VrPose* a, const D1VrPose* b, float t, D1VrPose* out);  // t: 0 a, 1 b, a little beyond too
typedef struct { float pos[3], fwd[3], up[3], fov, fp_fov; } D1VrCam;  // the game's axes and its own unit of angle

// Both hands at one moment (d1_xrin_hands, d1xrinput.h), in the space the head's poses are in and predicted as far ahead.
enum { D1VR_EMPTY, D1VR_GUN, D1VR_GUN_TOO, D1VR_MAGAZINE };  // what a hand holds: GUN_TOO: the second hand on the gun
typedef struct {
    D1VrPose grip, aim;      // where the hand is; where it points: -z along the ray, y up
    D1VrPose shown;          // where the hand is to be drawn: as grip, but on the gun or with the magazine it holds (d1carry.c)
    int holds;
    float squeeze, trigger;  // 0 to 1, as they are: the game's pad has its own (d1vrpad.h)
    int placed, seen;        // both poses are good; the headset's cameras see the hand (else the place is a guess)
} D1VrHand;
typedef struct {
    D1VrHand hand[2];  // left, right
    int gun;           // the one that has the gun: 1, or 0 with D1_VR_HAND=left; the weapon logic (d1vrcarry.h) may hand it over
    float kick;        // how much of the weapon's kick is seen, 1: the game's own
    s64 time;          // what the poses are for, on the headset's clock (XrTime)
} D1VrHands;

// The headset (d1xr.c). 1: it is on and tracked; where its eyes will be when a frame begun now is seen.
typedef int (*D1VrSource)(D1VrHead* out);
void d1_vr_source(D1VrSource head);
typedef int (*D1VrHandSource)(D1VrHands* out);  // 1: a controller is on; both hands at that same moment (d1_xrin_hands)
void d1_vr_hand_source(D1VrHandSource hands);

int d1_vr_wanted(void);        // D1_VR=2 or 3
// D1_VR=3: both eyes from each frame. The game draws from the middle of the head and the renderer makes the two pictures
// (eyes.h, draw.c). The renderer says once, before the first frame, whether it can; if not, the eyes take turns as with D1_VR=2.
int d1_vr_both_wanted(void);
void d1_vr_both_eyes(int can, const char* why);
int d1_vr_both(void);
// How much of what the frames need is still being made (draw.c: pipelines, whose draws are left out meanwhile). When the
// player arrives somewhere the headset stays on the flat screen until little is missing: d1_vr_settling.
void d1_vr_waits_for(int (*missing)(void));
int d1_vr_settling(void);
// The newest frames' cameras for the renderer, newest first: how many. Only with d1_vr_both().
int d1_vr_cams(EyeCams* out, int max);
int d1_vr_eye_size(u32* w, u32* h);  // D1_VR_EYE: the size of an eye's picture, for the game to draw at. 0: none asked for
void d1_vr_ready(int clock);   // the hooks are in; clock: time can be held between the eyes
int d1_vr_on(void);            // wanted, and the hooks are in

// The view build of one frame (d1interp.c), after interpolation. game: the camera the game would draw; late_yaw: look the
// simulation has taken or will take that isn't in it yet; ref_yaw: the head's yaw the aim has followed so far (d1mouse.c).
// Turns *game into one eye's camera. *aim: where the head faces, for the weapon; shift: what moves the weapon, stored
// relative to the eye, from the middle of the head to this eye.
// The frame's tag, or 0: not a stereo frame, and nothing is changed.
u32 d1_vr_view(D1VrCam* game, float late_yaw, float ref_yaw, int first_person, D1VrCam* aim, float shift[3]);
// After a first-person view is built with this field of view: its projection matrix. Nothing is drawn in stereo
// until one has made sense.
void d1_vr_projection(u32 tag, float fov, const float m[16]);
// A stereo view's projection matrix, once the game has built it and before anything reads it: gives it the edges the
// headset needs instead of the game's 16:9 shape, so that less is drawn that no eye sees. 0: left as it is.
// weapon: it is the weapon's own.
int d1_vr_frustum(u32 tag, float m[16], int weapon);
void d1_vr_recenter(void);     // the player recentred in the headset's own menu
void d1_vr_recenter_at(const D1VrHead* h, D1VrPose* at);  // ... or by our own controls, with the head here. at: its place and the way it faces, upright

// The frame's elapsed seconds (d1rate.c): held still between the eyes of a pair, and given back after it.
float d1_vr_clock(float dt);

// Which frame a flip shows. packet: at the view build, and when the world is flipped; record: the flip's own.
void d1_vr_packet(u64 packet, u32 tag);
void d1_vr_record(u64 record, u64 packet);
u32 d1_vr_flip(u64 record);
int d1_vr_packet_stereo(u64 packet);  // that frame is one of a pair
u32 d1_vr_packet_tag(u64 packet);     // its tag, or 0
int d1_vr_gun_held(void);             // the hand aims, not the head
int d1_vr_showing(void);              // the view built last was
// How far that frame's eye is from the middle of the head, as a part of the picture's half width a metre ahead: what a thing
// drawn flat has to be moved by to stand at a distance (divide by it). To the right for the left eye. 0: not a stereo frame.
// packet 0: the view built last
float d1_vr_packet_apart(u64 packet);
void d1_vr_effects_boot(void);        // d1vrfx.c: the game's picture effects and camera shake, left out of stereo frames

// Aim follows the head (d1mouse.c), once a look pass: what to add to the look angles, radians, left and up positive.
// ref_yaw: as above, the caller's to keep: head is what it moves by. turn: the stick's. 0: no headset, nothing to add.
// steer: what brings the game's look back to where the player really looks, after something else has turned it.
typedef struct { float head, turn, pitch, steer; } D1VrLook;  // (turn: smooth, or D1_VR_SNAP degrees at once)
typedef struct {
    int have_ref, turns;   // ref_yaw is one; the game takes turns now (a cutscene, a stun: it doesn't, and then the player doesn't turn either)
    int have_yaw, rides;   // yaw is known; a vehicle turns the player
    float yaw, pitch;      // the game's look before this pass, pitch with what is on its way to it; up positive
    float mouse;           // what the mouse adds in this pass
} D1VrGameLook;
int d1_vr_look(const D1VrGameLook* game, float* ref_yaw, float dt, float stick_x, D1VrLook* out);
// The way the player's body faces: the room's own yaw in the game. It is kept here and only the player turns it: with the stick, the mouse, or
// by being put somewhere else. What the game adds to its look by itself (a kick, a flinch, a pull) never gets here. otherwise: the answer
// while no stereo picture is being drawn.
float d1_vr_facing(float otherwise);
void d1_vr_note_facing(float mouse);  // for the next view, with the yaw d1_mouse_vr_angles gives, in one moment; mouse: counts not taken yet, radians
void d1_vr_aiming(int aiming);  // the aim button is held: the weapon comes from between the eyes to the one that aims
void d1_vr_set_pitch(float pitch);  // of the latest simulated camera
float d1_vr_head_pitch(void);       // the head's, as d1_vr_look took it last; up positive

// The gun in the hand (d1vrgun.c), beside the head's view.
int d1_vr_first_person(void);       // stereo pairs are being drawn: the player sees through the Guardian's eyes
typedef struct { float up, left; } D1VrKick;  // of a shot, or of being hit; radians
// Where the gun is held now, for a body turned by base: the muzzle, from the game's own camera, and the way the barrel points,
// moved by kick, or as much of it as the hands let through. Game axes and units. 0: no controller to aim with.
typedef struct { float muzzle[3], dir[3]; D1VrKick kick; } D1VrBarrel;
int d1_vr_barrel(float base, D1VrKick kick, D1VrBarrel* out);
float d1_vr_scale(void);            // game units in a metre
// Once a simulation tick: is the gun in the hand, how far has it been kicked, and how far along the barrel (metres) is what a shot
// would hit; 0: the gun isn't what aims now.
void d1_vr_gun(int in_hand, D1VrKick kick, float far);
// The headset's thread's: a mark at that place. aim: where the gun's hand points at the moment shown; head: where it is seen from.
// size: its edge, metres. 0: none now.
int d1_vr_mark(const D1VrPose* aim, const D1VrHead* head, D1VrPose* at, float* size);
// A part of the first-person model, as the game has it: its root and its first bone, from the eye, camera axes (x ahead, y left, z up);
// ahead: the way that bone's x axis points. The weapon is the part whose first bone is somewhere before the player: that bone goes into the
// hand. (The arms' root and first bone are at the feet.) 1: the first time this part is seen.
int d1_vr_gun_part(u32 slot, u32 nodes, const float root[3], const float bone[3], const float ahead[3]);
float d1_vr_game_pitch(void);

// The player in a frame's world, for the body under the headset (d1body.c). Game axes and units, places in the world.
typedef struct {
    float base, scale;                  // the body's yaw (the head's own turning is not in it); game units in a metre
    float eye[3], ahead[3], up[3];      // the middle of the head
    int gun, armed;                     // the hand that has the gun, and whether the first-person model lies in it
    // left, right. at: where the hand is to be seen, on the gun or with the magazine it holds; ahead, up: where the controller points.
    // holds: 1 the gun, 0 not; -1: nobody knows (D1_VR_CARRY=0)
    struct { int placed, holds; float at[3], ahead[3], up[3], squeeze, trigger; } hand[2];
} D1VrBody;
int d1_vr_body(u32 tag, D1VrBody* out);  // the frame with this tag. 0: not a stereo frame, or too old

static inline int d1_vr_eye(u32 tag) { return (int)(tag & 1u); }       // 0 left, 1 right
static inline u32 d1_vr_pair(u32 tag) { return tag >> 1; }             // from 1
// The poses and each picture's edges (tangents, as in D1VrHead) a pair was drawn with, and when its head pose was taken
// (CLOCK_MONOTONIC). 0: too old, or never complete.
int d1_vr_drawn(u32 pair, D1VrPose eye[2], float tan[2][4], u64* ns);
int d1_vr_edges(u32 tag, float tan[4]);  // one eye's edges as drawn, before its pair is whole. 0: not known
float d1_vr_env(const char* name, float def, float lo, float hi);  // a number from the environment, checked

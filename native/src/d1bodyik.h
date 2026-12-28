// SPDX-License-Identifier: GPL-2.0-or-later
// The player's body under the headset (D1_VR_BODY): the pose alone, without the game, without a headset. d1body.c wires it in.
//
// In: the game's own pose of the Guardian for this frame, where the player's eyes are, where both hands are. Out: every bone.
//   - head: the headset. Neck and spine hang from it, so what is under the eyes stays there while the player looks around;
//   - chest: turns after head and hands. A glance is free, more than that takes it along;
//   - pelvis: under the chest. A lean bends the body over the feet, a lower head bends the knees;
//   - legs: the game's walk. The feet stay where the game has them, moved along when the body leaves them;
//   - arms: two bones to each hand, the elbow where an elbow would be. The hand is exact: what doesn't reach gives way in the
//     collarbone first and in the arm's length last.
// Two things are never done: a jump back to the game's own arms (what can't be known is kept as it was), and a hand that is not
// where the player's is.
//
// Ideas from the author's own VR bodies (RubiconVR's VrikMath.h and VrikFrame.h, Genko's NativeArms.h, both MIT): the elbow's
// place carried along with the reach from one good one, an arm eased towards straight, a chest with slack for a glance.
// Written anew.
//
// Axes: the game's. x ahead, y left, z up, right-handed; its units (very nearly metres).
#pragma once
#include <stdint.h>

typedef struct { float q[4], p[3], s; } BodyXf;  // a bone as the game keeps it: turn (xyzw), place, size

enum { BODY_BONES = 128 };  // room; the game's has 72
enum { LEFT, RIGHT };
enum BodyBone {
    B_PEDESTAL, B_PELVIS, B_SPINE1, B_SPINE2, B_SPINE3, B_NECK1, B_NECK2, B_HEAD,
    // left, right:
    B_EYE, B_THIGH = B_EYE + 2, B_CALF = B_THIGH + 2, B_FOOT = B_CALF + 2, B_TOE = B_FOOT + 2,
    B_CLAV = B_TOE + 2, B_UPPER = B_CLAV + 2, B_SHOULDER_TWIST = B_UPPER + 2, B_FORE = B_SHOULDER_TWIST + 2,
    B_WRIST_TWIST = B_FORE + 2, B_HAND = B_WRIST_TWIST + 2, B_GRIP = B_HAND + 2,
    B_FINGER = B_GRIP + 2,  // thumb, index, middle, ring, pinky, three joints each: left's fifteen, then right's
    B_NAMED = B_FINGER + 30
};

typedef struct {
    int count;
    int16_t parent[BODY_BONES];  // before its children, -1: none
    int16_t at[B_NAMED];         // where each of the named ones is
    BodyXf rest[BODY_BONES];     // in the body's own space, standing at its origin
    // measured from the rest pose:
    float upper, fore, thigh, calf, back;  // back: from the pelvis to the neck
    float eye[3];                          // the middle of the eyes, from the head bone
    float eye_height;
} BodySkeleton;

// Bones by their names' hashes, as the game's skeleton has them (FNV-1), then body_measure. 0: not a body this can pose; why says so.
int body_skeleton(BodySkeleton* s, int count, const uint32_t* name, const int16_t* parent, const BodyXf* rest, const char** why);
int body_measure(BodySkeleton* s, const char** why);  // the lengths, from rest, parent and at
uint32_t body_name(int bone);                         // a named bone's hash

typedef struct {
    int seen;                                     // the controller is tracked
    float at[3], ahead[3], up[3];                 // the grip's place; where the controller points, and its top
    float squeeze, trigger;                       // 0 to 1
} BodyHand;

enum {
    HOLDS_NOT, HOLDS,  // no; yes, wherever that is
    HOLDS_THERE,       // yes, unless the game's hand has gone somewhere else
    HOLDS_NEAR         // when the player's hand is close to it
};
typedef struct {
    float dt;                                     // since the last frame, seconds
    float eye[3], ahead[3], up[3];                // the middle of the head. All places: from the body's origin, world axes
    float base;                                   // the player's own turning (the stick's): the chest's lag doesn't count it
    float turn[4];                                // the game's body: how it is turned, how large it is, how fast it walks
    float size, speed;
    float set_back;                               // how far the body stands behind its place under the eyes, and half as far below
    const BodyXf* game;                           // its pose, in its own space (body_ik_step), or none: the rest pose
    BodyHand hand[2];
    // The bones of a hand as the game's first-person model holds something, world axes; NULL: it isn't known. A hand takes them
    // over while it holds that thing too (holds: one of HOLDS).
    const BodyXf* held[2];
    int holds[2];
} BodyIn;

typedef struct {
    int live;
    float stand;            // how high the player's neck is when they stand (or sit) at ease, of the skeleton's own
    float chest;            // its yaw, from base
    float glance;           // for the log: how far the head is turned out of it
    float clav[2][3];       // for the log: how far each shoulder went
    float hold[2];          // 0 the player's hand alone, 1 the game's hold of the weapon
    float roll[2];          // how far the elbow is turned out of its place for the wrist's sake
    float feet[2];          // how far the feet were moved along
    float lost[2];          // seconds without that hand
    int had[2];
    BodyHand last[2];       // from the eye, world axes turned back by base: kept while a controller is lost
    float swing[2];         // for the log: the wrist's twist
    float stretch[2];
} BodyState;

// One frame. out: count bones, world axes, from the body's origin; size as the game's. 0: numbers that are no numbers, nothing done.
int body_ik_step(BodyState* st, const BodySkeleton* s, const BodyIn* in, BodyXf* out);
// The arms again for the same frame, with a better idea of what the first-person model holds: nothing moves on in time.
void body_ik_arms(BodyState* st, const BodySkeleton* s, const BodyIn* in, BodyXf* out);
// As its own player sees it: no head, and a collar that doesn't come up when they look down.
void body_ik_headless(const BodySkeleton* s, const BodyXf* in, BodyXf* out);

// The hands of a first-person model that holds a gun, each on the other side of it: for a gun in the left hand. bones as in BodyIn's held:
// those of hands, grips and fingers.
void body_ik_swap_hands(const BodySkeleton* s, BodyXf* bones);

// a after b: b's space into the one a stands in. inv: back
void body_mul(const BodyXf* a, const BodyXf* b, BodyXf* out);
void body_inv(const BodyXf* a, BodyXf* out);
int body_sane(const BodyXf* x);

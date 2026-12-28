// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the player's own Guardian under the headset (D1_VR_BODY), build 56578.
//
// What the game does. The Guardian is one body with two poses: the one in the world, and one for the first-person model, "twin" in
// d1interp.c, which has the same bones and stands at the camera. In first person two views show the world, and a third its shadows:
//   - "first-person player view" (type 2, 3 with the sights up): the gun and the gloves, with the second pose. It is drawn first and
//     marks the stencil, so nothing of the world is ever in front of it;
//   - "first-person environment view" (type 5): everything else, with the first pose;
//   - shadow maps (type 6), with the first pose.
// Whether a piece of armour is drawn is asked for each of its parts, by a flag of the part (0x8957F0, called for each model and view):
// 1 in the player view, 2 in the environment view, 4 with the sights up. Gloves have 1 and 4, leg armour has 2, a chest, a helmet and
// a mark have none. So the legs are there when one looks down, and between them and the gloves is nothing.
// All models of the player's own unit are in the player view's list already (0x5B6E10, 0x8F1FDE), with the parts filtered out.
//
// What this does.
//   - In the player view (types 2 to 4) the player's own body keeps every part but the legs (the environment view has them) and what is
//     worn on the head. So chest, gloves and gun are at one depth and hide each other as they should.
//     That these models are in the player view's list is read in the code, not seen: one that hasn't come up there after a second is drawn in
//     the environment view instead, behind the gloves then.
//   - Both poses are made from where the player's head and hands are (d1bodyik.c), after the game's own were interpolated and before
//     the skinning reads them. The first pose, whole: legs, shadow. The second, without a head: chest and arms.
//   - The gun stays the first-person model's, and so do hand and fingers around it: only the arm above that wrist is made new.
//
//   - The gun has two poses as well, and the one in the world is in the game's hand: it is moved to where the other one is seen, so that the
//     shadow holds it as the player does.
//
// Not covered: what else hangs on the body with a pose of its own, guns on its back and cloth: those move with the game's body.
#include "d1body.h"

#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "d1vr.h"

#ifndef EB
#define EB 0x400000ull
#endif
enum {
    VA_PAGES = 0x1A238A0,      // -> -> the pages all handles lead to (0x895846)
    VA_CAMERA = 0x273C3E0, CAM_UNIT = 0x668,  // the unit seen from inside: written at 0x8F1EF7, compared with at 0x89591F
    VA_VIEW_BACK = 0x26F1474,  // how far the first-person model is drawn from where it is, along the view (0x80F7F8): for the log
    // a model's record while a frame is made (0x893720 fills it; rdi at 0x897170)
    ACC_MODEL = 0x00, ACC_UNIT = 0x04, ACC_REST = 0x18, ACC_REST_AT = 0x20, ACC_BONES = 0x60,
    // a pose's (0x8961E0 fills it; rdx at 0x897170)
    REC_COUNT = 0x18, REC_NODES = 0x20, REC_ROOT = 0x30, REC_FIRST = 0x70,
    // 0x8957F0, at 0x895992: r13 the model (its handle +0, its unit +0x2C), rbx its meshes, r12 the view, r14d the view's type
    MODEL_SELF = 0x24, MODEL_UNIT = 0x2C, VIEW_UNIT = 0x154, BITS = -0x30,
    MESHES = 0x10, MESH_LIST = 0x18, ALL_PARTS = 0x30, MESH_SIZE = 0xA0, MESH_BALL = 0x10, MESH_PARTS = 0x48, PART_LIST = 0x50, PART_SIZE = 0x24, PART_BIT = 0x1A, PART_FLAGS = 0x1C,
    IN_PLAYER_VIEW = 1, IN_WORLD_VIEW = 2,
    // the list blocks of a skeleton in the content (tag 0x80AD27B2 is the Guardian's): how many, and what of
    BONE_NAMES = (int)0x808004F4, BONE_PLACES = (int)0x808001B0,
    FRAMES = 16, MODELS = 32, LEAVE_OUT = 8, PATIENCE = 90, GUNS = 8
};
// A gun on its way over the shoulder passes the eyes: it shrinks into its hand while its line comes as near to them as this (metres), and only
// if it points this far from where the player looks (cosines): one that is aimed is near, too.
static const float k_seen = 0.28f, k_gone_at = 0.2f, k_aimed = 0.82f, k_aside = 0.57f, k_gone_time = 0.05f;

typedef struct {
    u64 packet, ns;
    u32 unit;
    int solved;
    float cam[3], at[3];         // the camera; the body's origin
    D1VrBody you;
    BodyIn in;
    BodyXf pose[BODY_BONES];     // world axes, from the body's origin
} Frame;

static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static struct {
    int arms_only, head_aims;    // D1_VR_BODY=arms, D1_VR_AIM=head
    float wrist;                 // D1_VR_BODY_WRIST: how far a hand is bent up on the controller, radians
    float set_back;              // D1_VR_BODY_BACK, metres
    u32 out[LEAVE_OUT];          // D1_VR_BODY_HIDE: models by their tags
    int nout;
    Frame frame[FRAMES];
    u32 nframes;
    BodySkeleton bones;
    u64 bones_of;                // whose rest pose that is; 0: none yet
    u32 bad[4];                  // rest poses of something else
    BodyState st;
    u64 last_ns;
    float last_at[3], speed;
    struct { u32 tag; u8 player_view, said; u32 since; } model[MODELS];
    int nmodels;
    struct { u32 model; float ball[4]; u64 ns; } gun[GUNS];  // guns' models: the ball around each, in its own space
    u32 nguns, guns_said;
    float shrink, size_seen;     // 1: the gun is seen as it is; the largest of its parts this frame
    u64 shrink_ns;
    u32 all_posed;               // frames, ever
    // for the log
    u64 log_ns, spent;
    u32 posed, first, kept, refused, guns, hidden;
    int said_none, said_first;
} B = {.shrink = 1};             // under g_m
static atomic_int g_on;
static _Atomic u64 g_live;       // when a pose was last made
static _Atomic float g_neck = 1.58f;  // over a head's bones start: until the skeleton is read, the content's

static u32 at32(u64 a) { u32 v; memcpy(&v, (const void*)a, 4); return v; }
static u64 at64(u64 a) { u64 v; memcpy(&v, (const void*)a, 8); return v; }
static u64 body_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec + 1;
}
int d1_body_on(void) { return atomic_load_explicit(&g_on, memory_order_relaxed); }

// ---- which parts are seen ----
static void gun_seen(u32 model, u64 ball) {
    float b[4];
    memcpy(b, (const void*)ball, sizeof b);
    if (!isfinite(b[0] + b[1] + b[2] + b[3]) || !(b[3] > 0.01f && b[3] < 2)) return;
    pthread_mutex_lock(&g_m);
    u32 i = 0, n = B.nguns < GUNS ? B.nguns : GUNS;
    while (i < n && B.gun[i].model != model) i++;
    if (i == n) i = B.nguns++ % GUNS;
    int say = B.gun[i].model != model && B.guns_said++ < 40;
    B.gun[i].model = model;
    memcpy(B.gun[i].ball, b, sizeof b);
    B.gun[i].ns = body_ns();
    pthread_mutex_unlock(&g_m);
    if (say) d1_log("[body] a gun's model 0x%08x: around %.2f %.2f %.2f, %.2f wide", model, b[0], b[1], b[2], b[3]);
}
// 0x895992: the model is one of the player's own; its parts' bits have been copied to the answer, and the loop that takes some of them
// away is about to begin. For a view of type 4 that loop takes none.
static void on_parts(u64* r, float* x) {
    (void)x;
    u32 type = (u32)r[2];
    if (type < 2 || type > 5) return;
    u64 acc = r[3], view = r[4], model = r[12], bits = at64(r[11] + (u64)(s64)BITS);
    u32 unit = at32(view + VIEW_UNIT);
    if (unit == 0xFFFFFFFFu || !d1_vr_showing()) return;
    if (at32(acc + MODEL_UNIT) != unit) {  // a gun is a unit of its own
        if (type != 5 && at64(model + MESHES)) gun_seen(at32(acc + MODEL_SELF), model + MESH_LIST + at64(model + MESH_LIST) + 0x10 + MESH_BALL);
        return;
    }
    if (body_ns() - atomic_load_explicit(&g_live, memory_order_relaxed) > 1000000000ull) return;
    float neck = atomic_load_explicit(&g_neck, memory_order_relaxed);
    u32 tag = at32(acc), all = at32(model + ALL_PARTS), kept = 0, gone = 0, legs = 0, own = 0;
    int out = 0, i = 0, far = type == 5, say = 0;
    float ball[4] = {0};
    for (int k = 0; k < B.nout; k++) out |= B.out[k] == tag;
    pthread_mutex_lock(&g_m);
    while (i < B.nmodels && B.model[i].tag != tag) i++;
    if (i == B.nmodels) {
        if (i == MODELS) i = B.nmodels = 0;  // armour changed many times
        memset(&B.model[i], 0, sizeof B.model[i]);
        B.model[i].tag = tag;
        B.model[i].since = B.all_posed;
        B.nmodels++;
    }
    if (!far) B.model[i].player_view = 1;
    int missing = far && !B.model[i].player_view && B.all_posed - B.model[i].since > PATIENCE;
    if (!far || missing) { say = !B.model[i].said; B.model[i].said = 1; }
    pthread_mutex_unlock(&g_m);
    if (far && (!missing || B.arms_only)) return;  // the game's answer
    u64 n = at64(model + MESHES), first = model + MESH_LIST + at64(model + MESH_LIST) + 0x10;
    for (u64 m = 0; m < n && m < 64; m++) {
        u64 mesh = first + m * MESH_SIZE, list = mesh + PART_LIST, part = list + at64(list) + 0x10, parts = at64(mesh + MESH_PARTS);
        memcpy(ball, (const void*)(mesh + MESH_BALL), sizeof ball);
        int head = ball[2] > neck;  // (at rest, standing at its origin)
        for (u64 k = 0; k < parts && k < 4096; k++, part += PART_SIZE) {
            u16 bit;
            memcpy(&bit, (const void*)(part + PART_BIT), 2);
            u8 flags = *(const u8*)(part + PART_FLAGS);
            int see = !head && !out && (far ? !(flags & IN_PLAYER_VIEW) : !(flags & IN_WORLD_VIEW) && (!B.arms_only || (flags & IN_PLAYER_VIEW)));
            legs += (flags & IN_WORLD_VIEW) != 0;
            own += (flags & IN_PLAYER_VIEW) != 0;
            kept += (u32)see;
            gone += (u32)!see;
            if (!see && bit < all) *(u32*)(bits + 4 * (bit >> 5)) &= ~(1u << (bit & 31));
        }
    }
    r[2] = 4;
    pthread_mutex_lock(&g_m);
    B.kept += kept;
    pthread_mutex_unlock(&g_m);
    if (say) d1_log("[body] model 0x%08x, %s: %u parts seen, %u left out%s (gloves %u, legs %u), around %.2f %.2f %.2f, %.2f wide", tag, far ? "not in the player view" : "in the player view", kept, gone,
                    out ? " by D1_VR_BODY_HIDE" : ball[2] > neck ? ": worn on the head" : legs && !kept ? ": the world's view has them" : "", own, legs, ball[0], ball[1], ball[2], ball[3]);
}

// ---- the skeleton ----
static u64 resolve(u32 handle) {  // as 0x895829 to 0x8958B6
    u64 pages = at64(EB + VA_PAGES);
    if (!pages || !(pages = at64(pages))) return 0;
    s32 up = (s32)handle >> 13;
    u64 page = pages + (u64)((((u32)up >> 18) | 0x3FFu) & (u32)up) * 64;
    if (!d1_mem_valid(page, 64)) return 0;
    u64 p = at64(page + 0x10) + (u64)((handle & 0x1FFFu) * at32(page + 0x30));
    if (!d1_mem_valid(p, 16)) return 0;
    return p - ((u64)(s64)(s32)at32(page + 0x34) & at64(p + 8));
}
// The skinning takes a bone's place at rest out again with its inverse, a list in the skeleton. Before it, in the same tag, stand the bones'
// names and parents: {u32 name, s32 parent, s32, s32, u32}, 16 bytes each.
static int read_skeleton(u64 acc, u32 count) {  // under g_m
    u64 list = resolve(at32(acc + ACC_REST));
    if (!list) return 0;
    list += at64(acc + ACC_REST_AT);
    if (list == B.bones_of) return 1;
    for (int i = 0; i < 4; i++) if (B.bad[i] == (u32)list) return 0;
    const char* why = "it can't be read";
    BodyXf rest[BODY_BONES];
    u32 name[BODY_BONES];
    s16 parent[BODY_BONES];
    BodySkeleton* s = &B.bones;
    u64 before = (u64)count * (2 * sizeof(BodyXf)) + (u64)count * 16 + 0x400, names = 0;
    int ok = 0;
    if (count <= BODY_BONES && d1_mem_valid(list - before, before + count * sizeof(BodyXf))) {
        why = "no names stand before it";
        for (u64 a = list - 0x20; a >= list - before + 0x10 && !names; a -= 8)
            if (at32(a) == count && at32(a + 4) == 0 && at32(a + 8) == (u32)BONE_NAMES) names = a + 0x10;
        for (u32 i = 0; i < count; i++) {
            BodyXf back;
            memcpy(&back, (const void*)(list + i * sizeof back), sizeof back);
            body_inv(&back, &rest[i]);
            if (names) { name[i] = at32(names + 16 * i); parent[i] = (s16)(s32)at32(names + 16 * i + 4); }
        }
        BodySkeleton fresh;
        ok = names && body_skeleton(&fresh, (int)count, name, parent, rest, &why);
        if (ok) *s = fresh;
    }
    if (!ok) {
        memmove(B.bad + 1, B.bad, sizeof B.bad - 4);
        B.bad[0] = (u32)list;
        if (B.said_none++ < 4) d1_log("[body] %u bones of the player's own aren't a body: %s", count, why);
        return 0;
    }
    B.bones_of = list;
    atomic_store(&g_neck, s->rest[s->at[B_NECK1]].p[2]);
    d1_log("[body] the Guardian's skeleton: %u bones, eyes %.2f up, arms %.2f + %.2f, legs %.2f + %.2f", count, s->eye_height, s->upper, s->fore, s->thigh, s->calf);
    return 1;
}

// ---- the poses ----
void d1_body_view(u64 packet, u32 tag, const float cam[3]) {
    if (!d1_body_on()) return;
    D1VrBody you;
    int stereo = tag && d1_vr_body(tag, &you);
    pthread_mutex_lock(&g_m);
    Frame* f = &B.frame[B.nframes++ % FRAMES];
    for (int i = 0; i < FRAMES; i++) if (B.frame[i].packet == packet) B.frame[i].packet = 0;  // it is used again
    f->packet = 0;
    f->solved = 0;
    if (stereo) {
        u64 camera = at64(EB + VA_CAMERA);
        f->packet = packet;
        f->ns = body_ns();
        f->you = you;
        f->unit = camera ? at32(camera + CAM_UNIT) : 0xFFFFFFFFu;
        memcpy(f->cam, cam, sizeof f->cam);
    }
    pthread_mutex_unlock(&g_m);
}
static Frame* frame_of(u64 packet) {  // under g_m
    for (int i = 0; packet && i < FRAMES; i++) if (B.frame[i].packet == packet) return &B.frame[i];
    return NULL;
}
int d1_body_mine(u64 packet, u64 acc, u64 rec) {
    if (!d1_body_on() || !acc || !rec) return 0;
    u32 unit = at32(acc + ACC_UNIT), count = at32(rec + REC_COUNT);
    if (unit == 0xFFFFFFFFu || count < B_NAMED || count > BODY_BONES) return 0;
    pthread_mutex_lock(&g_m);
    const Frame* f = frame_of(packet);
    int mine = f && f->unit == unit;
    pthread_mutex_unlock(&g_m);
    return mine;
}
static void hand_in(const Frame* f, int n, BodyHand* h) {  // under g_m
    h->seen = f->you.hand[n].placed;
    for (int i = 0; i < 3; i++) h->at[i] = f->you.hand[n].at[i] - f->at[i];
    float c = cosf(B.wrist), s = sinf(B.wrist);
    for (int i = 0; i < 3; i++) {
        h->ahead[i] = f->you.hand[n].ahead[i] * c + f->you.hand[n].up[i] * s;
        h->up[i] = f->you.hand[n].up[i] * c - f->you.hand[n].ahead[i] * s;
    }
    h->squeeze = f->you.hand[n].squeeze;
    h->trigger = f->you.hand[n].trigger;
}
// Bones in the space of a root to world axes from the body's origin, and back
static int spread(const BodyXf* root, const BodyXf* nodes, int count, BodyXf* out) {
    if (!body_sane(root)) return 0;
    for (int i = 0; i < count; i++) {
        if (!body_sane(&nodes[i])) return 0;
        body_mul(root, &nodes[i], &out[i]);
    }
    return 1;
}
static void gather(const BodyXf* root, const BodyXf* pose, int count, BodyXf* nodes) {
    BodyXf back;
    body_inv(root, &back);
    for (int i = 0; i < count; i++) body_mul(&back, &pose[i], &nodes[i]);
}
static void status(const Frame* f, u64 now) {  // under g_m
    if (now - B.log_ns < 10000000000ull) return;
    if (B.log_ns && B.posed) {
        const BodyState* s = &B.st;
        float back;
        const char* how[2];
        memcpy(&back, (const void*)(EB + VA_VIEW_BACK), 4);
        for (int i = 0; i < 2; i++) how[i] = s->lost[i] > 0.25f || !s->had[i] ? "no controller" : s->hold[i] > 0.5f ? "on the gun" : "the player's";
        d1_log("[body] %u frames, %.0f us each, %u without a pose, %u with the first-person model; eyes %.2f up (its own %.2f), chest %.0f degrees out of the play space, the head %.0f more, %.2f of its size, feet moved %.2f %.2f; "
               "left hand %s, right hand %s, wrists %.0f %.0f, elbows %.0f %.0f, arms %.0f%% %.0f%%; %u parts a frame; the gun's view %.3f back, its shadow moved %u times, before the eyes %u",
               B.posed, (double)B.spent / 1000 / B.posed, B.refused, B.first, f->in.eye[2] / f->in.size, B.bones.eye_height, s->chest * 57.29578f, s->glance * 57.29578f, B.st.live ? f->pose[B.bones.at[B_SPINE3]].s / f->in.size : 1, s->feet[0], s->feet[1], how[0], how[1], s->swing[0] * 57.29578f,
               s->swing[1] * 57.29578f, s->roll[0] * 57.29578f, s->roll[1] * 57.29578f, s->stretch[0] * 100, s->stretch[1] * 100, B.kept / B.posed, back, B.guns, B.hidden);
    }
    B.log_ns = now;
    B.spent = 0;
    B.posed = B.first = B.kept = B.refused = B.guns = B.hidden = 0;
}

void d1_body_third(u64 packet, u64 acc, u64 rec, const BodyXf* first, const BodyXf* first_nodes) {
    u64 begun = body_ns(), at = at64(rec + REC_NODES);
    int count = (int)at32(rec + REC_COUNT);
    BodyXf root, hold[BODY_BONES], game[BODY_BONES];
    memcpy(&root, (const void*)(rec + REC_ROOT), sizeof root);
    if (!at || !d1_mem_valid(at, (u64)count * sizeof(BodyXf)) || !body_sane(&root)) return;
    memcpy(game, (const void*)at, (size_t)count * sizeof *game);
    pthread_mutex_lock(&g_m);
    Frame* f = frame_of(packet);
    if (!f || !read_skeleton(acc, (u32)count)) { pthread_mutex_unlock(&g_m); return; }
    const BodySkeleton* s = &B.bones;
    memcpy(f->at, root.p, sizeof f->at);
    float dt = B.last_ns && f->ns > B.last_ns ? (float)(f->ns - B.last_ns) * 1e-9f : 0, gone[2] = {root.p[0] - B.last_at[0], root.p[1] - B.last_at[1]};
    if (!B.last_ns || dt > 1 || hypotf(gone[0], gone[1]) > 5) { memset(&B.st, 0, sizeof B.st); B.speed = 0; }  // back from a menu, a death, another place
    else if (dt > 1e-4f) B.speed += (hypotf(gone[0], gone[1]) / dt - B.speed) * (1 - expf(-dt / 0.1f));
    if (f->ns > B.last_ns) B.last_ns = f->ns;
    memcpy(B.last_at, root.p, sizeof B.last_at);

    BodyIn* in = &f->in;
    memset(in, 0, sizeof *in);
    in->dt = fminf(dt, 0.1f);
    in->base = f->you.base;
    in->size = root.s;
    in->speed = B.speed;
    in->set_back = B.set_back * f->you.scale;
    in->game = game;
    memcpy(in->turn, root.q, sizeof in->turn);
    for (int i = 0; i < 3; i++) in->eye[i] = f->you.eye[i] - root.p[i];
    memcpy(in->ahead, f->you.ahead, sizeof in->ahead);
    memcpy(in->up, f->you.up, sizeof in->up);
    // The weapon's hands, as the first-person model has them. Its fingers aren't there yet (0x896D40 fetches them later): at rest until then.
    int held = 0;
    if (first && first_nodes && body_sane(first)) {
        BodyXf from = *first;
        for (int i = 0; i < 3; i++) from.p[i] += f->cam[i] - root.p[i];
        held = 1;
        for (int n = 0; n < 2; n++) {
            int h = s->at[B_HAND + n];
            if (!body_sane(&first_nodes[h])) { held = 0; break; }
            BodyXf back;
            body_mul(&from, &first_nodes[h], &hold[h]);
            int g = s->at[B_GRIP + n];
            body_mul(&from, &first_nodes[g], &hold[g]);
            body_inv(&s->rest[h], &back);
            for (int k = 0; k < 15; k++) {
                int b = s->at[B_FINGER + 15 * n + k];
                BodyXf rel;
                body_mul(&back, &s->rest[b], &rel);
                body_mul(&hold[h], &rel, &hold[b]);
            }
        }
    }
    if (held && f->you.gun == LEFT) body_ik_swap_hands(s, hold);
    for (int n = 0; n < 2; n++) {
        hand_in(f, n, &in->hand[n]);
        in->held[n] = held ? hold : NULL;
        // The gun's hand has it, and the other one when the weapon logic says so (d1carry.c), as long as the game's own is there: while a
        // weapon is drawn or loaded that goes about its own ways, and the player's stays where it is. (Aimed with the head, the gun isn't in
        // the player's hand: both are where the first-person model has them.)
        int gun = n == f->you.gun || f->you.hand[n].holds > 0;
        in->holds[n] = B.head_aims ? HOLDS : !f->you.armed ? HOLDS_NOT : gun ? HOLDS_THERE : f->you.hand[n].holds < 0 ? HOLDS_NEAR : HOLDS_NOT;
    }
    BodyXf pose[BODY_BONES];
    int ok = body_ik_step(&B.st, s, in, pose);
    if (ok) memcpy(f->pose, pose, sizeof pose);
    else {  // numbers that are none: as it was a moment ago
        B.refused++;
        for (u32 k = 2; k <= FRAMES && !ok; k++) {
            const Frame* was = &B.frame[(B.nframes - k) % FRAMES];
            if (was != f && was->solved) { memcpy(f->pose, was->pose, sizeof f->pose); ok = 1; }
        }
    }
    in->game = NULL;
    in->held[0] = in->held[1] = NULL;
    f->solved = ok;
    if (ok) {
        BodyXf own = root, *nodes = (BodyXf*)at;
        memset(own.p, 0, sizeof own.p);
        gather(&own, f->pose, count, nodes);
        B.posed++;
        B.all_posed++;
        atomic_store_explicit(&g_live, body_ns(), memory_order_relaxed);
    }
    u64 now = body_ns();
    B.spent += now - begun;
    status(f, now);
    pthread_mutex_unlock(&g_m);
}

void d1_body_first(u64 packet, u64 rec) {
    u64 begun = body_ns(), at = at64(rec + REC_NODES);
    int count = (int)at32(rec + REC_COUNT);
    BodyXf root, held[BODY_BONES], own[BODY_BONES];
    memcpy(&root, (const void*)(rec + REC_ROOT), sizeof root);
    if (!at || !d1_mem_valid(at, (u64)count * sizeof(BodyXf)) || !body_sane(&root)) return;
    pthread_mutex_lock(&g_m);
    Frame* f = frame_of(packet);
    if (f && f->solved && count == B.bones.count) {
        for (int i = 0; i < 3; i++) root.p[i] += f->cam[i] - f->at[i];
        BodyIn in = f->in;
        if (spread(&root, (const BodyXf*)at, count, held)) {
            in.held[0] = in.held[1] = held;
            if (f->you.gun == LEFT) body_ik_swap_hands(&B.bones, held);
        }
        memcpy(own, f->pose, sizeof own);
        if (in.held[0]) body_ik_arms(&B.st, &B.bones, &in, own);
        body_ik_headless(&B.bones, own, own);
        gather(&root, own, count, (BodyXf*)at);
        B.first++;
        if (!B.said_first++) d1_log("[body] the player's own body is under the headset");
        B.spent += body_ns() - begun;
    }
    pthread_mutex_unlock(&g_m);
}

// ---- the gun ----
static float smooth_step(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }
// How much of the gun is to be seen, by a part of it that is this large, around here, and points there. Places from the eye, world axes.
static float near_eyes(const Frame* f, const float around[3], float wide, const float along[3]) {
    float t = around[0] * along[0] + around[1] * along[1] + around[2] * along[2], far = 0;
    t = t > wide ? t - wide : t < -wide ? t + wide : 0;  // the nearest point of its line, which is as long as its ball is wide
    for (int i = 0; i < 3; i++) {
        float mid = around[i] - along[i] * (around[0] * along[0] + around[1] * along[1] + around[2] * along[2]), d = mid + along[i] * t;
        far += d * d;
    }
    far = sqrtf(far) / f->you.scale;
    float aim = along[0] * f->you.ahead[0] + along[1] * f->you.ahead[1] + along[2] * f->you.ahead[2];
    float near = 1 - smooth_step((far - k_gone_at) / (k_seen - k_gone_at)), aside = smooth_step((k_aimed - aim) / (k_aimed - k_aside));
    return 1 - near * aside;
}
void d1_body_gun_third(u64 packet, u64 acc, u64 rec, const BodyXf* first, const BodyXf* first_nodes) {
    BodyXf root, node, there, to, back;
    u64 at = at64(rec + REC_NODES);
    if (!d1_body_on() || !first || !first_nodes || !at || !d1_mem_valid(at, sizeof node) || (s32)at32(rec + REC_COUNT) < 1) return;
    memcpy(&root, (const void*)(rec + REC_ROOT), sizeof root);
    memcpy(&node, (const void*)at, sizeof node);
    if (!body_sane(first) || !body_sane(first_nodes) || !body_sane(&root) || !body_sane(&node)) return;
    pthread_mutex_lock(&g_m);
    const Frame* f = frame_of(packet);
    if (f) {
        // Its first bone goes to where that is seen, and the rest of it along: how the two poses' other bones stand to the first is the same
        body_mul(first, first_nodes, &there);
        float from_eye[3];
        for (int i = 0; i < 3; i++) from_eye[i] = there.p[i] + f->cam[i] - f->you.eye[i];
        for (u32 i = 0; i < GUNS; i++) {
            if (B.gun[i].model != at32(acc + ACC_MODEL) || !B.gun[i].ns || f->ns > B.gun[i].ns + 1000000000ull) continue;
            // Where the ball around it is: its model stands around the first bone's place at rest
            u64 list = resolve(at32(acc + ACC_REST)), rest = list + at64(acc + ACC_REST_AT);
            BodyXf inverse, ball = {.q = {0, 0, 0, 1}, .s = 1}, x = {.q = {0, 0, 0, 1}, .p = {1, 0, 0}, .s = 1}, o = {.q = {0, 0, 0, 1}, .s = 1};
            if (!list || !d1_mem_valid(rest, sizeof inverse)) break;
            memcpy(&inverse, (const void*)rest, sizeof inverse);
            if (!body_sane(&inverse)) break;
            memcpy(ball.p, B.gun[i].ball, sizeof ball.p);
            body_mul(&inverse, &ball, &ball);
            body_mul(&there, &ball, &ball);
            body_mul(&there, &o, &o);
            body_mul(&there, &x, &x);
            float along[3], around[3];
            for (int k = 0; k < 3; k++) { along[k] = (x.p[k] - o.p[k]) / there.s; around[k] = from_eye[k] + ball.p[k] - o.p[k]; }
            float wide = B.gun[i].ball[3] * there.s;
            if (f->ns != B.shrink_ns) {  // the largest part of the last frame is the gun; what hangs on it goes along
                B.size_seen *= 0.9f;
            }
            if (wide >= B.size_seen) {
                float dt = f->ns > B.shrink_ns ? (float)(f->ns - B.shrink_ns) * 1e-9f : 0, want = near_eyes(f, around, wide, along);
                B.shrink = dt > 0.5f ? want : B.shrink + (want - B.shrink) * (1 - expf(-dt / k_gone_time));
                B.size_seen = wide;
                B.shrink_ns = f->ns;
            }
            break;
        }
        for (int i = 0; i < 3; i++) there.p[i] += f->cam[i];
        body_inv(&node, &back);
        body_mul(&there, &back, &to);
        memcpy((void*)(rec + REC_ROOT), &to, sizeof to);
        B.guns++;
    }
    pthread_mutex_unlock(&g_m);
}
void d1_body_gun_first(u64 packet, u64 rec) {
    u64 at = at64(rec + REC_NODES);
    u32 count = at32(rec + REC_COUNT);
    if (!d1_body_on() || !at || !count || count > 512 || !d1_mem_valid(at, count * sizeof(BodyXf))) return;
    pthread_mutex_lock(&g_m);
    const Frame* f = frame_of(packet);
    if (f && f->you.armed && B.shrink < 0.99f && f->you.hand[f->you.gun == LEFT ? LEFT : RIGHT].placed) {
        BodyXf root, hand = {.q = {0, 0, 0, 1}, .s = 1}, *node = (BodyXf*)at;
        memcpy(&root, (const void*)(rec + REC_ROOT), sizeof root);
        if (body_sane(&root)) {
            float size = B.shrink > 0.01f ? B.shrink : 0.01f;
            for (int i = 0; i < 3; i++) hand.p[i] = f->you.hand[f->you.gun == LEFT ? LEFT : RIGHT].at[i] - f->cam[i];
            body_inv(&root, &root);
            body_mul(&root, &hand, &hand);  // in the space its bones are in
            for (u32 i = 0; i < count; i++) {
                for (int k = 0; k < 3; k++) node[i].p[k] = hand.p[k] + (node[i].p[k] - hand.p[k]) * size;
                node[i].s *= size;
            }
            B.hidden++;
        }
    }
    pthread_mutex_unlock(&g_m);
}

void d1_body_install(void) {
    static const u8 s_parts[7] = {0x48, 0x89, 0xD8, 0x48, 0x89, 0x45, 0xB0};  // mov rax,rbx; mov [rbp-50h],rax
    const char *e = getenv("D1_VR_BODY"), *hide = getenv("D1_VR_BODY_HIDE");
    if (!d1_vr_wanted()) return;
    if (e && !strcmp(e, "0")) { d1_log("[body] D1_VR_BODY=0: the game's own arms"); return; }
    B.arms_only = e && !strcmp(e, "arms");
    e = getenv("D1_VR_AIM");
    B.head_aims = e && !strcmp(e, "head");
    B.wrist = d1_vr_env("D1_VR_BODY_WRIST", 0, -90, 90) / 57.29578f;
    B.set_back = d1_vr_env("D1_VR_BODY_BACK", 0, -0.1f, 0.3f);
    for (char* end; hide && *hide && B.nout < LEAVE_OUT; hide = *end ? end + 1 : end) {
        u32 tag = (u32)strtoul(hide, &end, 16);
        if (end == hide) break;
        B.out[B.nout++] = tag;
    }
    if (!d1_detour(0x895992, s_parts, sizeof s_parts, on_parts)) {
        d1_log("[body] the game's own arms: this isn't the game's code for what is seen of the player");
        return;
    }
    atomic_store(&g_on, 1);
    d1_log("[body] the player's own body in stereo%s%s", B.arms_only ? ", arms only (D1_VR_BODY=arms)" : "", B.nout ? ", some models left out (D1_VR_BODY_HIDE)" : "");
}

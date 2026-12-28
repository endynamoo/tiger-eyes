// SPDX-License-Identifier: GPL-2.0-or-later
// The player's own body in the game's frames (src/d1body.c): which parts are seen, and that both of its poses are one body, hands and gun
// where they belong. On a made-up skeleton and made-up models; with D1_EBOOT the game's own filter (0x8957F0) and skinning (0x897170) run on them.
#include "../src/d1.h"
static u64 g_game;
#define EB g_game  // the game's addresses: a piece of our own memory, or, with D1_EBOOT, where the game has them
#include "../src/d1bodyik.c"
#include "../src/d1body.c"
#include <stdarg.h>
#include "game_code.h"
#include "body_made_up.h"

static char g_said[8192];
void d1_log(const char* fmt, ...) {
    size_t n = strlen(g_said);
    if (n > sizeof g_said - 600) n = 0;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_said + n, sizeof g_said - n, fmt, ap);
    va_end(ap);
}
static int g_have_code, g_wanted = 1, g_showing = 1, g_tag_ok = 1;
static D1VrBody g_you;
Module* d1_module_by_addr(u64 a) { static Module m; (void)a; return g_have_code ? &m : NULL; }
int d1_mem_valid(u64 a, u64 n) { return a > 0x10000 && n < 1u << 24; }
int d1_vr_wanted(void) { return g_wanted; }
int d1_vr_showing(void) { return g_showing; }
float d1_vr_env(const char* name, float def, float lo, float hi) { (void)name, (void)lo, (void)hi; return def; }
int d1_vr_body(u32 tag, D1VrBody* out) { *out = g_you; return tag && g_tag_ok; }

// ---- the game's memory, made up ----
enum { UNIT = 0x1234, GUN_UNIT = 0x2345, REST_AT = 0x100, MODEL_AT = 0x40, OBJ = 0x1000 };
static _Alignas(64) u8 g_pages[64 * 0x400], g_block[64 * OBJ], g_units[0x100 * 0x4000];
static u64 g_pages_at;
static u32 g_objects;
// A handle whose object is this many bytes from a block of our own, by the game's own arithmetic: page 0, objects of a fixed size
static u32 object(u8** at) {
    u32 n = g_objects++;
    assert(n < sizeof g_block / OBJ);
    *at = g_block + n * OBJ;
    return n;
}
static void game_memory(void) {
    memset(g_block, 0, sizeof g_block);
    g_objects = 0;
    u8* page = g_pages;  // (handle >> 13 is 0: its page is the first)
    u64 base = (u64)g_block;
    s32 none = 0, size = OBJ;
    memcpy(page + 0x10, &base, 8);
    memcpy(page + 0x30, &size, 4);
    memcpy(page + 0x34, &none, 4);
    static u64 pages;
    pages = (u64)g_pages;
    g_pages_at = (u64)&pages;
    memcpy((void*)(EB + VA_PAGES), &g_pages_at, 8);
}

// The skeleton as the content has it: lists behind headers {u64 how many, u32 of what, 0}
static u32 g_rest_handle;
static u8 g_tag[0x4000];
static u64 content_skeleton(void) {
    u8* p = g_tag + 0x600;
    u64 n = (u64)g_count;
    u32 kind = (u32)BONE_NAMES;
    memcpy(p, &n, 8);
    memcpy(p + 8, &kind, 4);
    p += 16;
    for (int i = 0; i < g_count; i++, p += 16) {
        s32 rec[4] = {(s32)g_name[i], g_parent[i], -1, -1};
        memcpy(p, rec, 16);
    }
    kind = (u32)BONE_PLACES;
    for (int list = 0; list < 2; list++) {
        p = (u8*)(((u64)p + 31) & ~15ull);
        memcpy(p, &n, 8);
        memcpy(p + 8, &kind, 4);
        p += 16;
        if (list) return (u64)p;
        memcpy(p, g_rest, (size_t)g_count * sizeof *g_rest);
        p += (size_t)g_count * sizeof *g_rest;
    }
    return 0;
}

// What the skinning is given for the body: a record, and two poses
static _Alignas(16) u8 g_acc[0x100], g_rec[0x80], g_twin[0x80];
static _Alignas(16) BodyXf g_world_bones[BODY_BONES], g_first_bones[BODY_BONES];
static BodySkeleton S;
static void put64(u8* at, u64 v) { memcpy(at, &v, 8); }
static void put32(u8* at, u32 v) { memcpy(at, &v, 4); }
static float gap(const float a[3], const float b[3]) {
    float d[3];
    sub(a, b, d);
    return len(d);
}
static float turned(const float a[4], const float b[4]) {
    float i[4], r[4];
    qinv(a, i);
    qmul(i, b, r);
    return 2 * atan2f(sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]), fabsf(r[3])) / k_deg;
}

static BodyXf g_root, g_gun_root;
static void a_frame(int n) {  // the Guardian walks about somewhere in the world, the player looks around and moves both hands
    float t = (float)n / 90, yaw = 2 + 0.3f * sinf(t), q[4];
    yaw_turn(yaw, q);
    g_root = (BodyXf){.p = {100 + t, 50, 10 + 0.2f * sinf(t)}, .s = 1};
    memcpy(g_root.q, q, 16);
    memcpy(g_world_bones, g_rest, sizeof g_world_bones);
    memcpy(g_first_bones, g_rest, sizeof g_first_bones);
    g_you = (D1VrBody){.base = yaw - 0.2f, .scale = 1, .gun = RIGHT, .armed = 1, .ahead = {cosf(yaw), sinf(yaw), 0}, .up = {0, 0, 1}};
    for (int i = 0; i < 3; i++) g_you.eye[i] = g_root.p[i] + (i == 2 ? 1.66f : 0.1f * g_you.ahead[i]);
    for (int side = 0; side < 2; side++) {
        float v[3] = {0.4f, side ? -0.2f : 0.25f, 1.3f + 0.1f * sinf(t * 2 + (float)side)};
        rot(q, v, v);
        g_you.hand[side].placed = 1;
        g_you.hand[side].holds = side == RIGHT;
        for (int i = 0; i < 3; i++) g_you.hand[side].at[i] = g_root.p[i] + v[i];
        memcpy(g_you.hand[side].ahead, g_you.ahead, 12);
        memcpy(g_you.hand[side].up, g_you.up, 12);
    }
    // The first-person model: the same bones, from the camera; turned with the gun, and so that its right grip is in the player's hand
    float tilt[4], p[3];
    about((float[3]){0, 1, 0}, 0.4f * sinf(t), tilt);
    qmul(q, tilt, g_gun_root.q);
    g_gun_root.s = 1;
    rot(g_gun_root.q, rest_of(&S, B_GRIP + RIGHT)->p, p);
    for (int i = 0; i < 3; i++) g_gun_root.p[i] = g_you.hand[RIGHT].at[i] - p[i] - g_you.eye[i];
    for (int k = 0; k < 15; k++) g_first_bones[S.at[B_FINGER + 15 + k]].p[2] += 0.01f;  // its fingers are bent some way of its own
    put32(g_acc + ACC_UNIT, UNIT);
    put32(g_acc + ACC_REST, g_rest_handle);
    put64(g_acc + ACC_REST_AT, REST_AT);
    put32(g_rec + REC_COUNT, (u32)g_count);
    put64(g_rec + REC_NODES, (u64)g_world_bones);
    memcpy(g_rec + REC_ROOT, &g_root, sizeof g_root);
    put64(g_rec + REC_FIRST, (u64)g_twin);
    put32(g_twin + REC_COUNT, (u32)g_count);
    put64(g_twin + REC_NODES, (u64)g_first_bones);
    memcpy(g_twin + REC_ROOT, &g_gun_root, sizeof g_gun_root);
}
static void next_frame(u64 packet) {  // a view is built, a ninetieth of a second after the last
    static u64 t;
    if (!t) t = body_ns() + 3600000000000ull;  // later than any view that wasn't made here
    d1_body_view(packet, 1, g_you.eye);
    B.frame[(B.nframes - 1) % FRAMES].ns = t += 1000000000ull / 90;
}
static void skin(u64 packet) {  // as d1interp.c calls it
    if (d1_body_mine(packet, (u64)g_acc, (u64)g_rec)) d1_body_third(packet, (u64)g_acc, (u64)g_rec, &g_gun_root, g_first_bones);
    if (d1_body_mine(packet, (u64)g_acc, (u64)g_twin)) d1_body_first(packet, (u64)g_twin);
}
// The two poses as the graphics card will have them: in the world
static void in_the_world(BodyXf* world, BodyXf* first) {
    for (int i = 0; i < g_count; i++) {
        body_mul(&g_root, &g_world_bones[i], &world[i]);
        body_mul(&g_gun_root, &g_first_bones[i], &first[i]);
        for (int k = 0; k < 3; k++) first[i].p[k] += g_you.eye[k];
    }
}
typedef PS4_SYSV_ABI u8 (*Skinning)(u64 acc, const u32* what, u64 rec, u64 heap, u32 extra, u64 at);

static void test_one_body(int by_the_game) {
    BodyXf world[BODY_BONES], first[BODY_BONES], gun[BODY_BONES];
    u8* rest;
    memset(&B.st, 0, sizeof B.st);
    B.last_ns = 0;
    g_rest_handle = object(&rest);
    // The rest pose stands wherever the handle and its place lead: the made-up tag is copied so that its last list is there
    u64 list = content_skeleton(), size = (u64)g_count * sizeof(BodyXf), before = list - (u64)g_tag;
    static _Alignas(64) u8 far[0x5000];
    memcpy(far + REST_AT, g_tag, (size_t)before);
    BodyXf* inverse = (BodyXf*)(far + REST_AT + before);
    for (int i = 0; i < g_count; i++) body_inv(&g_rest[i], &inverse[i]);
    (void)size;
    u64 to = (u64)inverse - (u64)rest;
    for (int n = 0; n < 300; n++) {
        u64 packet = 0x10000 + (u64)(n % 5) * 0x1000;
        a_frame(n);
        put64(g_acc + ACC_REST_AT, to);
        for (int i = 0; i < g_count; i++) {
            body_mul(&g_gun_root, &g_first_bones[i], &gun[i]);
            for (int k = 0; k < 3; k++) gun[i].p[k] += g_you.eye[k];
        }
        next_frame(packet);
        skin(packet);
        if (by_the_game) {  // its own multiplication of root and bones, which stands where the bones were
            u32 none = 0;
            Skinning make = (Skinning)(uintptr_t)(EB + 0x897170);
            BodyXf was[BODY_BONES], too[BODY_BONES];
            memcpy(was, g_world_bones, sizeof was);
            memcpy(too, g_first_bones, sizeof too);
            make((u64)g_acc, &none, (u64)g_rec, 0, 0xFFFFFFFFu, 0);
            make((u64)g_acc, &none, (u64)g_twin, 0, 0xFFFFFFFFu, 0);
            memcpy(world, g_world_bones, sizeof world);
            memcpy(first, g_first_bones, sizeof first);
            for (int i = 0; i < g_count; i++) for (int k = 0; k < 3; k++) first[i].p[k] += g_you.eye[k];
            memcpy(g_world_bones, was, sizeof was);
            memcpy(g_first_bones, too, sizeof too);
            BodyXf ours[BODY_BONES], ours_first[BODY_BONES];
            in_the_world(ours, ours_first);
            for (int i = 0; i < g_count; i++) assert(gap(ours[i].p, world[i].p) < 1e-3f && gap(ours_first[i].p, first[i].p) < 1e-3f && turned(ours[i].q, world[i].q) < 0.2f);
        } else in_the_world(world, first);
        assert(B.frame[(B.nframes - 1) % FRAMES].solved);
        // The gun's hand and its fingers are exactly the first-person model's: what it holds stays in it
        int h = S.at[B_HAND + RIGHT];
        assert(gap(first[h].p, gun[h].p) < 1e-3f && turned(first[h].q, gun[h].q) < 0.1f);
        for (int k = 0; k < 15; k++) assert(gap(first[S.at[B_FINGER + 15 + k]].p, gun[S.at[B_FINGER + 15 + k]].p) < 1e-3f);
        // The other one is the player's
        assert(gap(first[S.at[B_GRIP]].p, g_you.hand[LEFT].at) < 1e-3f);
        // Both poses are one body: legs and chest at the same place in the world, and nothing torn between chest and arm
        static const int same[] = {B_PELVIS, B_SPINE1, B_SPINE2, B_SPINE3, B_CLAV, B_CLAV + 1, B_UPPER, B_UPPER + 1, B_FORE, B_HAND, B_HAND + 1, B_THIGH, B_CALF + 1, B_FOOT};
        for (unsigned i = 0; i < sizeof same / sizeof *same; i++) assert(gap(world[S.at[same[i]]].p, first[S.at[same[i]]].p) < 2e-3f);
        // Head on the shadow, none before the player's eyes
        assert(world[S.at[B_HEAD]].s > 0.99f && first[S.at[B_HEAD]].s < 0.01f);
        float eyes[3];
        mix(world[S.at[B_EYE]].p, world[S.at[B_EYE + 1]].p, 0.5f, eyes);
        assert(gap(eyes, g_you.eye) < 1e-3f);
    }
    assert(strstr(g_said, "the Guardian's skeleton") && strstr(g_said, "is under the headset") && !strstr(g_said, "aren't a body"));
}

static void test_what_is_not_the_players(void) {
    BodyXf before[BODY_BONES];
    a_frame(0);
    memcpy(before, g_world_bones, sizeof before);
    d1_body_view(0x50000, 0, g_you.eye);  // a flat frame
    assert(!d1_body_mine(0x50000, (u64)g_acc, (u64)g_rec));
    g_tag_ok = 0;
    d1_body_view(0x50000, 1, g_you.eye);  // too old
    assert(!d1_body_mine(0x50000, (u64)g_acc, (u64)g_rec));
    g_tag_ok = 1;
    d1_body_view(0x50000, 1, g_you.eye);
    assert(d1_body_mine(0x50000, (u64)g_acc, (u64)g_rec) && !d1_body_mine(0x51000, (u64)g_acc, (u64)g_rec));
    put32(g_acc + ACC_UNIT, UNIT + 1);    // somebody else
    assert(!d1_body_mine(0x50000, (u64)g_acc, (u64)g_rec));
    put32(g_acc + ACC_UNIT, UNIT);
    put32(g_rec + REC_COUNT, 8);          // a gun's bones
    assert(!d1_body_mine(0x50000, (u64)g_acc, (u64)g_rec));
    put32(g_rec + REC_COUNT, (u32)g_count);
    d1_body_view(0x50000, 0, g_you.eye);  // the same packet, flat this time
    assert(!d1_body_mine(0x50000, (u64)g_acc, (u64)g_rec));
    skin(0x50000);
    assert(!memcmp(before, g_world_bones, sizeof before));
    // Numbers that are none: the last good pose, not the game's
    BodyXf good[BODY_BONES], now[BODY_BONES], first[BODY_BONES];
    u64 rest_at = (u64)B.bones_of - (g_block + (u64)g_rest_handle * OBJ - (u8*)0);
    for (int n = 0; n < 3; n++) {
        a_frame(n);
        put64(g_acc + ACC_REST_AT, rest_at);
        next_frame(0x60000 + (u64)n);
        if (n == 2) for (int i = 0; i < FRAMES; i++) if (B.frame[i].packet == 0x60002) B.frame[i].you.ahead[0] = NAN;
        skin(0x60000 + (u64)n);
        in_the_world(now, first);
        if (n == 2) assert(gap(now[S.at[B_HAND]].p, good[S.at[B_HAND]].p) < 0.05f && B.refused == 1);
        memcpy(good, now, sizeof good);
    }
    // A weapon is drawn: the first-person model's arms come from below the picture. The player's hand is where it is, and its arm hangs on the shoulder
    float most = 0;
    for (int n = 0; n < 90; n++) {
        a_frame(n);
        put64(g_acc + ACC_REST_AT, rest_at);
        g_gun_root.p[2] -= 0.6f * sinf((float)n / 90 * k_pi);
        memcpy(g_twin + REC_ROOT, &g_gun_root, sizeof g_gun_root);
        next_frame(0x80000 + (u64)(n & 7));
        skin(0x80000 + (u64)(n & 7));
        in_the_world(now, first);
        if (n) most = fmaxf(most, gap(first[S.at[B_HAND + RIGHT]].p, good[S.at[B_HAND + RIGHT]].p));
        assert(gap(first[S.at[B_GRIP + RIGHT]].p, g_you.hand[RIGHT].at) < (n > 45 && n < 60 ? 0.001f : k_gone + 0.1f));
        assert(gap(first[S.at[B_UPPER + RIGHT]].p, first[S.at[B_SPINE3]].p) < 0.35f);
        memcpy(good, first, sizeof good);
    }
    assert(most < 0.09f);  // and goes to the gun and back without a jump
    // Bones that hang on nothing: said once, left alone
    g_said[0] = 0;
    a_frame(0);
    static u8 other[0x4000];
    put64(g_acc + ACC_REST_AT, (u64)(other + 0x3000) - (u64)(g_block + (u64)g_rest_handle * OBJ));
    memcpy(before, g_world_bones, sizeof before);
    for (int n = 0; n < 3; n++) { next_frame(0x70000); skin(0x70000); }
    assert(!memcmp(before, g_world_bones, sizeof before) && strstr(g_said, "aren't a body") && !strstr(strstr(g_said, "aren't a body") + 5, "aren't a body"));
}

// A gun in the left hand (D1_VR_HAND=left, or handed over): the first-person model's right hand is around its grip, and the left takes that place
static void test_the_other_hand(void) {
    BodyXf world[BODY_BONES], first[BODY_BONES];
    u64 rest_at = B.bones_of - (u64)(g_block + (u64)g_rest_handle * OBJ);
    memset(&B.st, 0, sizeof B.st);
    for (int n = 0; n < 60; n++) {
        a_frame(n);
        put64(g_acc + ACC_REST_AT, rest_at);
        g_you.gun = LEFT;
        g_you.hand[LEFT].holds = 1;
        g_you.hand[RIGHT].holds = 0;
        for (int i = 0; i < 3; i++) g_gun_root.p[i] += g_you.hand[LEFT].at[i] - g_you.hand[RIGHT].at[i];
        memcpy(g_twin + REC_ROOT, &g_gun_root, sizeof g_gun_root);
        BodyXf grip, tip;
        body_mul(&g_gun_root, &g_first_bones[S.at[B_GRIP + RIGHT]], &grip);
        body_mul(&g_gun_root, &g_first_bones[S.at[B_FINGER + 15 + 5]], &tip);
        next_frame(0x90000 + (u64)(n & 7));
        skin(0x90000 + (u64)(n & 7));
        in_the_world(world, first);
        assert(gap(first[S.at[B_GRIP]].p, g_you.hand[LEFT].at) < 1e-3f && turned(first[S.at[B_GRIP]].q, grip.q) < 0.2f);  // the grip lies in it as in the other
        assert(gap(first[S.at[B_GRIP + RIGHT]].p, g_you.hand[RIGHT].at) < 1e-3f && B.st.stretch[LEFT] < 1.1f);
        // and its forefinger's tip is as far from the gun's middle, on the other side
        float a[3], b[3], back[4];
        qinv(grip.q, back);
        for (int k = 0; k < 3; k++) { a[k] = tip.p[k] - grip.p[k]; b[k] = first[S.at[B_FINGER + 5]].p[k] - g_you.eye[k] - grip.p[k]; }
        rot(back, a, a);
        rot(back, b, b);
        assert(fabsf(a[0] - b[0]) < 1e-3f && fabsf(a[1] + b[1]) < 1e-3f && fabsf(a[2] - b[2]) < 1e-3f);
    }
}

// The gun itself: two poses of four bones, one in the game's hand and one before the player's eyes
static void test_the_gun(void) {
    enum { N = 4, GUN = 0x77 };
    static _Alignas(16) u8 acc[0x100], rec[0x80], twin[0x80];
    static _Alignas(16) BodyXf game[N], first[N], was[N];
    static u8 rest[0x100];
    u8* tag;
    u32 h = object(&tag);
    BodyXf none = {.q = {0, 0, 0, 1}, .s = 1};
    for (int i = 0; i < N; i++) memcpy(rest + 32 * i, &none, 32);
    put32(acc + ACC_MODEL, GUN);
    put32(acc + ACC_UNIT, GUN_UNIT);
    put32(acc + ACC_REST, h);
    put64(acc + ACC_REST_AT, (u64)rest - (u64)tag);
    float ball[4] = {0.1f, 0, 0.05f, 0.45f};
    gun_seen(GUN, (u64)ball);
    B.shrink = 1;
    for (int how = 0; how < 3; how++) {  // held out ahead; aimed, close to the eye; on its way over the shoulder, past the face
        for (int n = 0; n < 60; n++) {
            u64 packet = 0xA0000 + (u64)(n & 7);
            a_frame(n);
            BodyXf root = g_root, hand = {.p = {0.2f, -0.3f, 1.1f}, .s = 1}, there;
            yaw_turn(0.7f, hand.q);
            for (int i = 0; i < N; i++) {
                BodyXf bone = {.p = {0.08f * (float)i, 0.01f * (float)i, 0.03f}, .s = 1};
                about((float[3]){0, 1, 0}, 0.2f * (float)i, bone.q);
                body_mul(&hand, &bone, &game[i]);
                was[i] = first[i] = bone;
            }
            float left[3], tilt[4];
            cross(g_you.up, g_you.ahead, left);
            axes(g_you.ahead, left, g_you.up, there.q);
            about((float[3]){0, 1, 0}, how == 2 ? -1.4f : 0, tilt);  // pointing up
            qmul(there.q, tilt, there.q);
            there.s = 1;
            float at[3][3] = {{0.45f, -0.15f, -0.25f}, {0.2f, 0, -0.1f}, {0.15f, -0.05f, -0.3f}};
            for (int k = 0; k < 3; k++) there.p[k] = g_you.ahead[k] * at[how][0] + left[k] * at[how][1] + g_you.up[k] * at[how][2];
            for (int k = 0; k < 3; k++) g_you.hand[RIGHT].at[k] = g_you.eye[k] + there.p[k];
            put32(rec + REC_COUNT, N);
            put64(rec + REC_NODES, (u64)game);
            memcpy(rec + REC_ROOT, &root, sizeof root);
            put32(twin + REC_COUNT, N);
            put64(twin + REC_NODES, (u64)first);
            memcpy(twin + REC_ROOT, &there, sizeof there);
            next_frame(packet);
            for (int i = 0; i < GUNS; i++) if (B.gun[i].model == GUN) B.gun[i].ns = B.last_ns = B.frame[(B.nframes - 1) % FRAMES].ns;  // seen just now
            d1_body_gun_third(packet, (u64)acc, (u64)rec, &there, first);
            memcpy(&root, rec + REC_ROOT, sizeof root);
            BodyXf shadow[N], seen[N], old[N];
            for (int i = 0; i < N; i++) {
                body_mul(&root, &game[i], &shadow[i]);
                body_mul(&there, &was[i], &seen[i]);
                for (int k = 0; k < 3; k++) seen[i].p[k] += g_you.eye[k];
                assert(gap(shadow[i].p, seen[i].p) < 1e-3f && turned(shadow[i].q, seen[i].q) < 0.1f);  // the shadow has the gun where the player does
            }
            if (g_have_code) {
                // 0x896D40 makes the bones of the pose before the eyes from those of the one in the world, as they are after the skinning: moving that changes nothing
                typedef PS4_SYSV_ABI void (*Derive)(u64 lists, u64 rec, u64 twin);
                u32 nothing = 0;
                ((Skinning)(uintptr_t)(EB + 0x897170))((u64)acc, &nothing, (u64)rec, 0, 0xFFFFFFFFu, 0);
                rec[0x79] = 1;
                for (int i = 1; i < N; i++) first[i] = none;
                ((Derive)(uintptr_t)(EB + 0x896D40))(0, (u64)rec, (u64)twin);
                for (int i = 0; i < N; i++) assert(gap(first[i].p, was[i].p) < 1e-3f && turned(first[i].q, was[i].q) < 0.2f);
                memcpy(first, was, sizeof first);
            }
            d1_body_gun_first(packet, (u64)twin);
            for (int i = 0; i < N; i++) body_mul(&there, &first[i], &old[i]);
            if (n == 59 && how < 2) assert(B.shrink > 0.99f && !memcmp(first, was, sizeof first));
            if (n == 59 && how == 2) {
                assert(B.shrink < 0.05f);
                for (int i = 0; i < N; i++) assert(first[i].s < 0.06f && gap(old[i].p, there.p) < 0.02f);  // it has gone into the hand
            }
        }
    }
    B.shrink = 1;
    // Something of a flat frame, or without a pose before the eyes: left alone
    BodyXf root = g_root, now;
    memcpy(rec + REC_ROOT, &root, sizeof root);
    d1_body_gun_third(0xB0000, (u64)acc, (u64)rec, &g_gun_root, first);
    d1_body_gun_third(0xA0000, (u64)acc, (u64)rec, NULL, NULL);
    memcpy(&now, rec + REC_ROOT, sizeof now);
    assert(!memcmp(&now, &root, sizeof now));
}

// ---- which parts are seen ----
// A model of one mesh: a ball where it is worn, and parts with these flags
static void a_model(u8* acc, u32 unit, float high, const u8* flags, unsigned n, u32* definition) {
    u8 *def, *model;
    u32 d = object(&def), m = object(&model);
    *definition = d;
    memset(acc, 0, 0x200);
    put32(acc, d);
    put64(acc + 8, MODEL_AT);
    put32(acc + MODEL_UNIT, unit);
    put32(acc + 0x24, d);  // its own handle, for the view's list
    put32(def + MODEL_AT + 0x15C, m);
    put32(model + ALL_PARTS, n);
    put64(model + MESHES, 1);
    put64(model + MESH_LIST, 0x40);
    u8 *mesh = model + MESH_LIST + 0x40 + 0x10, *part;
    float ball[4] = {0, 0, high, 0.3f};
    memcpy(mesh + MESH_BALL, ball, 16);
    put64(mesh + MESH_PARTS, n);
    put64(mesh + PART_LIST, 0x100);
    part = mesh + PART_LIST + 0x100 + 0x10;
    u16 to = (u16)n;
    memcpy(mesh + 0x5A, &to, 2);  // where each of nineteen stages begins and ends: all in the first
    for (int i = 2; i < 20; i++) memcpy(mesh + 0x58 + 2 * i, &to, 2);
    for (unsigned i = 0; i < n; i++) {
        u16 bit = (u16)(n - 1 - i);
        memcpy(part + i * PART_SIZE + PART_BIT, &bit, 2);
        part[i * PART_SIZE + PART_FLAGS] = flags[i];
    }
    put64(acc + 0x170, 8);  // the parts it has now: all, 0x18 further on
    put32(acc + 0x170 + 8 + 0x10, (1u << n) - 1);
}
typedef PS4_SYSV_ABI u8 (*Filter)(u64 acc, u32 type, u64 view, u32 parts, u32* bits);
static u32 seen(u8* acc, u32 type, int listed) {  // which of the parts, first part: bit 0
    static u8 view[0x300];
    u32 bits[4] = {0}, n, out = 0, def = at32((u64)acc);
    put32(view + VIEW_UNIT, UNIT);
    put32(view + 0x188, (u32)listed);
    put32(view + 0x18C, def);
    u64 model = resolve(at32(resolve(def) + at64((u64)acc + 8) + 0x15C));
    n = at32(model + ALL_PARTS);
    if (g_have_code) {
        assert(((Filter)(uintptr_t)(EB + 0x8957F0))((u64)acc, type, (u64)view, n, bits));
    } else {  // our half of it, and then the loop as it is read there
        u8 stack[0x100];
        u32 all = (1u << n) - 1;
        bits[0] = all;
        put64(stack + 0x80 + BITS, (u64)bits);
        u64 r[16] = {[2] = type, [3] = (u64)acc, [4] = (u64)view, [11] = (u64)stack + 0x80, [12] = model};
        if ((type >= 2 && type <= 4 && listed) || (type == 5 && at32((u64)acc + MODEL_UNIT) == UNIT)) {
            on_parts(r, NULL);
            u64 mesh = model + MESH_LIST + 0x50, part = mesh + PART_LIST + 0x110;
            for (u32 i = 0; i < n; i++) {
                u8 f = *(u8*)(part + i * PART_SIZE + PART_FLAGS);
                int see = r[2] == 2 ? f & 1 : r[2] == 3 ? f & 4 : r[2] == 5 ? f & 2 : 1;
                if (!see) bits[0] &= ~(1u << (n - 1 - i));
            }
        }
    }
    for (u32 i = 0; i < n; i++) out |= (bits[0] >> (n - 1 - i) & 1) << i;
    return out;
}
static void test_parts(void) {
    static _Alignas(16) u8 gloves[0x200], legs[0x200], chest[0x200], helmet[0x200], gun[0x200], robe[0x200];
    u32 tag[6];
    a_model(gloves, UNIT, 1.3f, (u8[]){0x25, 0x25, 0x20}, 3, &tag[0]);
    a_model(legs, UNIT, 0.6f, (u8[]){0x22, 0x22}, 2, &tag[1]);
    a_model(chest, UNIT, 1.35f, (u8[]){0x20, 0x00, 0x40}, 3, &tag[2]);
    a_model(helmet, UNIT, 1.72f, (u8[]){0x20, 0x00}, 2, &tag[3]);
    a_model(gun, GUN_UNIT, 0.1f, (u8[]){0x05, 0x00}, 2, &tag[4]);
    a_model(robe, UNIT, 0.9f, (u8[]){0x00, 0x02, 0x01}, 3, &tag[5]);
    for (int alive = 0; alive < 2; alive++) {
        atomic_store(&g_live, alive ? body_ns() : 0);
        for (u32 type = 2; type < 5; type++) {
            u32 sights = type == 3, any = type == 4;
            // As the game has it, until there is a pose; and then: all but legs and head
            assert(seen(gloves, type, 1) == (alive ? 7u : any ? 7u : 3u));
            assert(seen(legs, type, 1) == (alive ? 0u : any ? 3u : 0u));
            assert(seen(chest, type, 1) == (alive ? 7u : any ? 7u : 0u));
            assert(seen(helmet, type, 1) == (alive ? 0u : any ? 3u : 0u));
            assert(seen(robe, type, 1) == (alive ? 5u : any ? 7u : sights ? 0u : 4u));
            assert(seen(gun, type, 1) == (any ? 3u : 1u));  // the gun is nobody's body
        }
        // The world's view has the legs, as ever
        assert(seen(legs, 5, 0) == 3 && seen(chest, 5, 0) == 0 && seen(gloves, 5, 0) == 0 && seen(helmet, 5, 0) == 0 && seen(robe, 5, 0) == 2);
        // (shadows and third person aren't asked about: 0x106E03E has everything for them)
    }
    // A chest that never comes up in the player view: after a while the world's view has it. Gloves and helmet never are there.
    static _Alignas(16) u8 lonely[0x200], hood[0x200];
    u32 other[2];
    a_model(lonely, UNIT, 1.35f, (u8[]){0x20, 0x01, 0x02}, 3, &other[0]);
    a_model(hood, UNIT, 1.75f, (u8[]){0x20, 0x00}, 2, &other[1]);
    assert(seen(lonely, 5, 0) == 4 && seen(hood, 5, 0) == 0);
    B.all_posed += PATIENCE + 1;
    atomic_store(&g_live, body_ns());
    assert(seen(lonely, 5, 0) == 5 && seen(hood, 5, 0) == 0 && seen(chest, 5, 0) == 0 && seen(legs, 5, 0) == 3);
    B.all_posed -= PATIENCE + 1;
    g_showing = 0;  // a flat frame
    assert(seen(chest, 2, 1) == 0 && seen(gloves, 2, 1) == 3);
    g_showing = 1;
    B.arms_only = 1;
    assert(seen(chest, 2, 1) == 0 && seen(gloves, 2, 1) == 3 && seen(gloves, 3, 1) == 3 && seen(legs, 2, 1) == 0);
    B.arms_only = 0;
    B.out[0] = tag[2];
    B.nout = 1;
    assert(seen(chest, 2, 1) == 0 && seen(gloves, 2, 1) == 7);
    B.nout = 0;
}

static int game_test(const char* path) {
    static const u32 pieces[] = {0x94630, 0x1610B00, 0x295A874, 0x8957F0, 0x897170, 0x897D00, 0x1666F00, 0x1667020, VA_PAGES, 0x1A1F100, 0x1AC62B0, 0x2692220, VA_CAMERA};
    (void)g_stack, (void)put_code;
    u64 was = g_game;
    g_game = 0x400000;
    if (!load_code(path, pieces, sizeof pieces / sizeof *pieces)) { g_game = was; return 0; }
    static u64 cookie = 0x1234567890ull, *cookie_at = &cookie;
    memcpy((void*)(EB + 0x1A1F100), &cookie_at, 8);
    typedef PS4_SYSV_ABI void (*Init)(void);
    ((Init)(uintptr_t)(EB + 0x94630))();  // the constants its sums use, which it makes when it starts
    u64 units = (u64)g_units;
    u32 size = 0x100, nobody = 0xFFFFFFFFu;
    memcpy((void*)(EB + 0x2692220 + 8), &units, 8);
    memcpy((void*)(EB + 0x2692220 + 0x10), &size, 4);
    for (u32 i = 0; i < sizeof g_units / size; i++) put32(g_units + i * size + 0x44, nobody);  // what a unit hangs on: nothing
    game_memory();
    static u8 camera[0x1000];
    put32(camera + CAM_UNIT, UNIT);
    put64((u8*)(EB + VA_CAMERA), (u64)camera);
    g_have_code = 1;
    atomic_store(&g_on, 0);
    g_said[0] = 0;
    B.nmodels = 0;
    d1_body_install();
    assert(d1_body_on() && strstr(g_said, "own body in stereo") && !d1_detour_seal());
    test_parts();
    g_said[0] = 0;
    B.said_first = 0;
    B.bones_of = 0;
    test_one_body(1);
    test_the_gun();
    puts("body_test: the game's own filter and skinning agree");
    return 1;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
#ifdef _WIN32
    _putenv("D1_VR_BODY=");
#else
    unsetenv("D1_VR_BODY");
#endif
    static u8 camera[0x1000];
    g_game = (u64)calloc(1, VA_CAMERA + 0x100);
    assert(g_game);
    put32(camera + CAM_UNIT, UNIT);
    put64((u8*)(EB + VA_CAMERA), (u64)camera);
    game_memory();
    const char* why;
    made_up_body(1);
    assert(body_skeleton(&S, g_count, g_name, g_parent, g_rest, &why));
    // Not asked for, or not the game's code: nothing
    g_wanted = 0;
    d1_body_install();
    assert(!d1_body_on() && !g_said[0]);
    g_wanted = 1;
    d1_body_install();
    assert(!d1_body_on() && strstr(g_said, "isn't the game's code"));
    d1_body_view(1, 1, g_you.eye);
    assert(!d1_body_mine(1, (u64)g_acc, (u64)g_rec));
    atomic_store(&g_on, 1);
    test_one_body(0);
    test_what_is_not_the_players();
    test_the_other_hand();
    test_the_gun();
    test_parts();
    const char* path = getenv("D1_EBOOT");
    if (!path || !*path) puts("body_test: the game's own code SKIPPED (D1_EBOOT not set)");
    else if (!game_test(path)) puts("body_test: the game's own code SKIPPED (its addresses are taken in this process)");
    puts("body_test: ok");
    return 0;
}

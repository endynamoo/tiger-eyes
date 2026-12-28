// SPDX-License-Identifier: GPL-2.0-or-later
// Head tracking and stereo (src/d1vr.c) with a made-up headset and a made-up game: no headset, GPU or game needed.
// The main check: a point in the world lands in the same place in each eye whether it is seen the headset's way (its
// pose and angles) or the game's (the camera and projection we give it).
#include "../src/d1vr.c"
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

static char g_said[4096];
void d1_log(const char* fmt, ...) {
    size_t n = strlen(g_said);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_said + n, sizeof g_said - n, fmt, ap);
    va_end(ap);
}
static D1VrHead g_head;
static int g_tracked = 1;
static int headset_eyes(D1VrHead* out) {
    if (g_tracked) *out = g_head;
    return g_tracked;
}
static void env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

static float rnd(float lo, float hi) {
    static unsigned s = 12345;
    s = s * 1103515245u + 12345u;
    return lo + (hi - lo) * (float)((s >> 8) & 0xFFFF) / 65535.0f;
}
static void qmul(const float a[4], const float b[4], float o[4]) {
    float r[4] = {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                  a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    memcpy(o, r, sizeof r);
}
// A head in OpenXR's axes: yaw to the left, pitch up, roll to the left ear; eyes 64 mm apart, each turned out by cant
static void head(float yaw, float pitch, float roll, float x, float y, float z, float cant) {
    float qy[4] = {0, sinf(yaw / 2), 0, cosf(yaw / 2)}, qp[4] = {sinf(pitch / 2), 0, 0, cosf(pitch / 2)}, qr[4] = {0, 0, sinf(roll / 2), cosf(roll / 2)}, q[4];
    qmul(qy, qp, q);
    qmul(q, qr, q);
    for (int e = 0; e < 2; e++) {
        float side[3] = {e ? 0.032f : -0.032f, 0, 0}, off[3], a = e ? -cant : cant, qc[4] = {0, sinf(a / 2), 0, cosf(a / 2)};
        turn(q, side, off);
        g_head.eye[e].pos[0] = x + off[0]; g_head.eye[e].pos[1] = y + off[1]; g_head.eye[e].pos[2] = z + off[2];
        qmul(q, qc, g_head.eye[e].q);
    }
    static const float t[2][4] = {{-1.376f, 0.839f, 0.966f, -1.28f}, {-0.839f, 1.376f, 0.966f, -1.28f}};  // wide outwards, as headsets are
    memcpy(g_head.tan, t, sizeof t);
}
static D1VrCam camera(float yaw, float pitch) {
    return (D1VrCam){{100, -50, 20}, {cosf(yaw) * cosf(pitch), sinf(yaw) * cosf(pitch), sinf(pitch)},
                     {-cosf(yaw) * sinf(pitch), -sinf(yaw) * sinf(pitch), cosf(pitch)}, 1.2f, 0.9f};
}
// the game's projection for a field of view across, 16:9
static void projection(float fov, float m[16]) {
    memset(m, 0, 64);
    m[0] = 1 / tanf(fov / 2);
    m[5] = m[0] * 16 / 9;
    m[10] = -1.0001f; m[11] = -1; m[14] = -0.1f;
}
static void learn(void) {
    D1VrCam c = camera(0, 0), aim;
    float sh[3], m[16];
    assert(!d1_vr_view(&c, 0, 0, 1, &aim, sh) && c.fov == 1.2f);  // the first one is the game's own
    projection(1.2f, m);
    d1_vr_projection(0, 1.2f, m);
    V.body.have = 0;  // each test puts the player somewhere of its own
}
static void fresh(void) {
    memset(&V, 0, sizeof V);
    g_said[0] = 0;
    atomic_store(&g_ready, 0); atomic_store(&g_hold, 0);
    g_carry = 0; g_have_look = 0; g_tracked = 1;
    env("D1_VR", "2");
    env("D1_VR_FRUSTUM", "");
    d1_vr_ready(1);
}
static float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void test_geometry(void) {
    for (int n = 0; n < 6000; n++) {
        int cut = n % 3;  // the game's own shape, one as narrow as both eyes allow, each eye's own
        fresh();
        env("D1_VR_FRUSTUM", cut == 2 ? "eye" : "");
        head(0, 0, 0, 0, 0, 0, 0);
        learn();
        float hy = rnd(-3, 3), hp = rnd(-1.4f, 1.4f), hr = rnd(-0.7f, 0.7f), gy = rnd(-3, 3), late = rnd(-0.2f, 0.2f), ref = rnd(-3, 3);
        float x = rnd(-0.16f, 0.16f), y = rnd(-0.16f, 0.16f), z = rnd(-0.16f, 0.16f);
        float base = gy + late - ref, seen[2][4], m[2][16];
        D1VrCam eye[2], aim[2], game = camera(gy, rnd(-1, 1));
        float shift[2][3];
        u32 tag[2];
        eye[0] = game;  // the first picture has the head at the room's middle, and that is where the game's camera is from then on
        assert(d1_vr_view(&eye[0], late, ref, 1, &aim[0], shift[0]) && dot(V.org, V.org) == 0);
        V.right_next = 0;
        head(hy, hp, hr, x, y, z, n & 1 ? 0.09f : 0);
        for (int e = 0; e < 2; e++) {
            eye[e] = game;
            tag[e] = d1_vr_view(&eye[e], late, ref, 1, &aim[e], shift[e]);
            assert(tag[e] && d1_vr_eye(tag[e]) == e);
            projection(eye[e].fov, m[e]);
            if (cut) {
                float was = m[e][0];
                assert(d1_vr_frustum(tag[e], m[e], 0) && m[e][0] > was && m[e][10] == -1.0001f && m[e][11] == -1 && m[e][14] == -0.1f);
            }
            d1_vr_projection(tag[e], eye[e].fov, m[e]);
        }
        assert(fabsf(V.k - 1) < 1e-4f && fabsf(V.aspect - 16.0f / 9) < 1e-4f);  // our own shape is not taken for the game's
        assert(d1_vr_pair(tag[0]) == d1_vr_pair(tag[1]));
        D1VrPose drawn[2];
        u64 ns;
        assert(d1_vr_drawn(d1_vr_pair(tag[0]), drawn, seen, &ns) && !memcmp(drawn, g_head.eye, sizeof drawn));
        for (int e = 0; e < 2; e++) {  // the picture covers its eye, and no more than was asked for
            const float *s = seen[e], *t = g_head.tan[e];
            assert(s[0] < t[0] + 1e-3f && s[1] > t[1] - 1e-3f && s[2] > t[2] - 1e-3f && s[3] < t[3] + 1e-3f);
            if (cut == 2) for (int i = 0; i < 4; i++) assert(fabsf(s[i] - t[i]) < 1e-3f);
            else assert(fabsf(s[0] + s[1]) < 1e-4f && fabsf(s[2] + s[3]) < 1e-4f && !memcmp(seen[0], seen[1], sizeof seen[0]));  // straight ahead in the middle
            if (cut == 1) assert(fabsf(s[1] - 1.376f) < 1e-3f && fabsf(s[2] - 1.28f) < 1e-3f);
        }
        // a point ahead of the player, where it is in the room and in the game
        for (int k = 0; k < 8; k++) {
            float room[3] = {rnd(-4, 4), rnd(-3, 3), rnd(-4, 4)}, world[3];
            to_game(room, base, world);
            for (int i = 0; i < 3; i++) world[i] += game.pos[i];
            for (int e = 0; e < 2; e++) {
                float d[3], inv[4] = {-g_head.eye[e].q[0], -g_head.eye[e].q[1], -g_head.eye[e].q[2], g_head.eye[e].q[3]}, v[3];
                for (int i = 0; i < 3; i++) d[i] = room[i] - g_head.eye[e].pos[i];
                turn(inv, d, v);
                if (v[2] > -0.3f) continue;  // behind the eye
                float hx = v[0] / -v[2], hy2 = v[1] / -v[2];
                float g[3], left[3];
                for (int i = 0; i < 3; i++) g[i] = world[i] - eye[e].pos[i];
                const float *f = eye[e].fwd, *u = eye[e].up;
                left[0] = u[1] * f[2] - u[2] * f[1]; left[1] = u[2] * f[0] - u[0] * f[2]; left[2] = u[0] * f[1] - u[1] * f[0];
                float depth = dot(g, f), gx = -dot(g, left) / depth, gy2 = dot(g, u) / depth;
                if (fabsf(hx) > 3 || fabsf(hy2) > 3) continue;
                assert(depth > 0 && fabsf(gx - hx) < 2e-3f && fabsf(gy2 - hy2) < 2e-3f);
                // and in the picture: where the game's matrix puts it is where the headset looks for that angle
                const float *q = m[e], *s = seen[e];
                float px = gx * q[0] - q[8], py = gy2 * q[5] - q[9];
                assert(fabsf(px - (2 * (hx - s[0]) / (s[1] - s[0]) - 1)) < 5e-3f && fabsf(py - (2 * (hy2 - s[3]) / (s[2] - s[3]) - 1)) < 5e-3f);
            }
        }
        // the eyes: 64 mm apart, the right one on the right; the weapon goes the other way
        float d[3], right[3];
        for (int i = 0; i < 3; i++) d[i] = eye[1].pos[i] - eye[0].pos[i];
        assert(fabsf(sqrtf(dot(d, d)) - 0.064f) < 2e-4f);
        const float *f = aim[0].fwd, *u = aim[0].up;
        right[0] = f[1] * u[2] - f[2] * u[1]; right[1] = f[2] * u[0] - f[0] * u[2]; right[2] = f[0] * u[1] - f[1] * u[0];
        assert(dot(d, right) > 0.0635f && !memcmp(aim[0].fwd, aim[1].fwd, 12));
        assert(dot(shift[0], right) > 0.031f && dot(shift[1], right) < -0.031f);
    }
}

static void test_pairs(void) {
    fresh();
    head(0.3f, 0.1f, 0, 0, 0, 0, 0);
    learn();
    assert(strstr(g_said, "projection understood"));
    D1VrCam a = camera(0.5f, 0), b = camera(0.5f, 0), aim;
    float sh[3], m[16], half[2][4];
    D1VrPose p[2];
    u64 ns;
    u32 l = d1_vr_view(&a, 0, 0, 1, &aim, sh);
    head(1.0f, 0.4f, 0, 0, 0, 0, 0);  // the head goes on turning, and the game moves
    b.pos[0] += 5;
    u32 r = d1_vr_view(&b, 0, 0, 1, &aim, sh);
    assert(r == l + 1 && !memcmp(a.fwd, b.fwd, 12) && fabsf(a.pos[0] - b.pos[0]) < 0.1f);  // both eyes: the left one's instant
    // half a pair, or one whose projection made no sense, isn't shown
    projection(a.fov, m);
    d1_vr_projection(l, a.fov, m);
    assert(!d1_vr_drawn(d1_vr_pair(l), p, half, &ns));
    m[0] = 0;
    d1_vr_projection(r, a.fov, m);
    assert(!d1_vr_drawn(d1_vr_pair(l), p, half, &ns) && strstr(g_said, "makes no sense"));
    // a menu between the eyes: the next pair starts on the left again
    D1VrCam c = camera(0, 0);
    assert(!d1_vr_eye(d1_vr_view(&c, 0, 0, 1, &aim, sh)));
    c = camera(0, 0);
    assert(!d1_vr_view(&c, 0, 0, 0, &aim, sh) && c.fov == 1.2f);
    u32 t = d1_vr_view(&c, 0, 0, 1, &aim, sh);
    assert(t && !d1_vr_eye(t));
    g_tracked = 0;  // taken off
    c = camera(0, 0);
    assert(!d1_vr_view(&c, 0, 0, 1, &aim, sh) && c.fov == 1.2f);
    // degrees work as well as radians
    fresh();
    head(0, 0, 0, 0, 0, 0, 0);
    c = camera(0, 0);
    c.fov = 70;
    assert(!d1_vr_view(&c, 0, 0, 1, &aim, sh));
    projection(70 * k_deg, m);
    d1_vr_projection(0, 70, m);
    assert(d1_vr_view(&c, 0, 0, 1, &aim, sh) && c.fov > 90 && c.fov <= 140.01f);
    // a matrix that is no projection: the game stays as it is
    fresh();
    memset(m, 0, sizeof m);
    c = camera(0, 0);
    d1_vr_projection(0, 1.2f, m);
    assert(!d1_vr_view(&c, 0, 0, 1, &aim, sh) && c.fov == 1.2f);
    // and one laid out in another way than the game's is never given other edges
    fresh();
    learn();
    u32 v = d1_vr_view(&c, 0, 0, 1, &aim, sh);
    float bad[16];
    static const int at[] = {1, 2, 3, 4, 6, 7, 11, 0, 5};
    projection(c.fov, m);
    assert(v && !d1_vr_frustum(0, m, 0) && !d1_vr_frustum(v + 2, m, 0));
    for (unsigned i = 0; i < sizeof at / sizeof *at; i++) {
        memcpy(bad, m, sizeof bad);
        bad[at[i]] = i < 7 ? 0.5f : -1;
        float was[16];
        memcpy(was, bad, sizeof was);
        assert(!d1_vr_frustum(v, bad, 0) && !memcmp(was, bad, sizeof was));
    }
    assert(d1_vr_frustum(v, m, 0) && strstr(g_said, "each eye's picture is 108.0 by 104.0 degrees"));
}

// Every second of real time reaches the game, and none passes between the eyes
static void test_clock(void) {
    fresh();
    head(0, 0, 0, 0, 0, 0, 0);
    learn();
    double real = 0, game = 0;
    for (int f = 0; f < 1000; f++) {
        float dt = rnd(0.004f, 0.012f), got = d1_vr_clock(dt);
        real += dt; game += got;
        D1VrCam c = camera(0, 0), aim;
        float sh[3];
        int eye = d1_vr_eye(d1_vr_view(&c, 0, 0, 1, &aim, sh));
        assert(eye == (f & 1) && got > 0 && (!eye || got <= k_hold_dt));
    }
    assert(fabs(real - game) < 0.03);
    atomic_store(&g_hold, 1);
    assert(d1_vr_clock(0.01f) == k_hold_dt && d1_vr_clock(0.01f) > 0.01f && d1_vr_clock(0.01f) == 0.01f);  // the right eye never came: held once
    atomic_store(&g_hold, 1);
    assert(d1_vr_clock(5.0f) == 5.0f && d1_vr_clock(0.01f) == 0.01f);  // a long stall is the game's own business
    d1_vr_ready(0);
    g_carry = 0;
    D1VrCam c = camera(0, 0), aim;
    float sh[3];
    d1_vr_view(&c, 0, 0, 1, &aim, sh);
    assert(d1_vr_clock(0.01f) == 0.01f);  // no hook in the clock: never asked to hold
}

static void test_flips(void) {
    fresh();
    d1_vr_packet(0x1000, 10);
    d1_vr_packet(0x2000, 11);
    d1_vr_record(0xA0, 0x1000);
    d1_vr_record(0xB0, 0x2000);
    assert(d1_vr_flip(0xB0) == 11 && d1_vr_flip(0xA0) == 10 && !d1_vr_flip(0xA0) && !d1_vr_flip(0xC0));
    d1_vr_packet(0x1000, 0);  // the same packet, for a menu now
    d1_vr_record(0xA0, 0x1000);
    assert(!d1_vr_flip(0xA0));
    d1_vr_record(0xA0, 0x9999);
    assert(!d1_vr_flip(0xA0));
}

// A made-up game that takes look angles a frame late, as the real one does: the picture must stay on the head all the while
static void test_aim(void) {
    fresh();
    head(0.7f, 0.2f, 0, 0, 0, 0, 0);
    learn();
    float game_yaw = 2.0f, game_pitch = -0.5f, ref = 0, flight_yaw = 0, flight_pitch = 0, body = 2.0f - 0.7f;
    int have = 0;
    for (int f = 0; f < 600; f++) {
        float hy = 0.7f + 1.5f * sinf((float)f * 0.05f), hp = 0.2f + 0.8f * sinf((float)f * 0.031f), stick = f > 300 && f < 400 ? 1.0f : 0;
        head(hy, hp, 0.1f, 0, 0, 0, 0);
        game_yaw += flight_yaw; game_pitch += flight_pitch;  // the simulation takes what the last look pass gave
        flight_yaw = flight_pitch = 0;
        D1VrLook l;
        V.turn.ns -= 33333333ull;  // a tick has passed
        if (!have) hy = 0.7f, head(hy, hp, 0.1f, 0, 0, 0, 0);
        assert(d1_vr_look(&(D1VrGameLook){.have_ref = have, .turns = 1, .pitch = game_pitch}, &ref, 1 / 30.0f, stick, &l));
        ref += l.head;
        have = 1;
        flight_yaw = l.head + l.turn; flight_pitch = l.pitch;
        body += l.turn;
        head(hy + 0.02f, hp, 0.1f, 0, 0, 0, 0);  // and the head has moved on when the picture is drawn
        D1VrCam c = camera(wrap(game_yaw), game_pitch), aim;
        float sh[3];
        V.right_next = 0;
        assert(d1_vr_view(&c, flight_yaw, ref, 1, &aim, sh));
        float unshown = d1_vr_turn_left(&V.turn, V.pair[V.id % PAIRS].ns);  // the stick's turn comes in evenly, not all at the tick
        assert(fabsf(wrap(atan2f(aim.fwd[1], aim.fwd[0]) - (body - unshown + hy + 0.02f))) < 0.02f);
        assert(unshown <= 0 && unshown > -120 * k_deg / 30 * 1.6f);  // never much more than a tick of it
        assert(fabsf(asinf(aim.fwd[2]) - hp) < 1e-3f);
        if (f > 60) assert(fabsf(game_pitch + flight_pitch - hp) < 0.03f);  // the aim has settled on the head's pitch
    }
    assert(body < 2.0f - 0.7f - 4.0f);  // the stick to the right turned to the right
    game_pitch += 0.1f;  // recoil: not undone at once
    D1VrLook l;
    d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1, .pitch = game_pitch + flight_pitch}, &ref, 1 / 30.0f, 0, &l);
    assert(l.pitch < 0 && l.pitch > -0.03f);
    g_tracked = 0;
    assert(!d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1, .pitch = 0}, &ref, 1 / 30.0f, 1, &l) && l.turn == 0);
}

// Turning with the stick turns the world around the player, wherever they stand in the room
static void test_room(void) {
    fresh();
    head(0, 0, 0, 0.3f, 0, 0, 0);
    learn();
    D1VrCam c = camera(0, 0), aim, first;
    float sh[3];
    d1_vr_view(&c, 0, 0, 1, &aim, sh);
    first = aim;
    memcpy(first.pos, V.pair[V.id % PAIRS].lean, 12);
    for (int i = 1; i < 50; i++) {
        V.right_next = 0;
        c = camera((float)i * 0.1f, 0);
        d1_vr_view(&c, 0, 0, 1, &aim, sh);
        for (int k = 0; k < 3; k++) assert(fabsf(V.pair[V.id % PAIRS].lean[k] - first.pos[k]) < 1e-3f);
    }
    d1_vr_recenter();
    // wherever the head is then, it is where the game's camera is
    static const struct { float x, lean; } walk[] = {{3, 0}, {3.2f, 0.2f}, {3.4f, 0.4f}, {3.6f, 0.5f}, {3.8f, 0.5f},  // no further from it than allowed
                                                     {3.7f, 0.4f}, {3.5f, 0.2f},  // and back at once, not only after the way that was too far
                                                     {-2.0f, 0.2f}};              // the headset has moved its play space: nobody walked
    for (unsigned i = 0; i < sizeof walk / sizeof *walk; i++) {
        head(0, 0, 0, walk[i].x, 0, 0, 0);
        V.right_next = 0;
        c = camera(0, 0);
        d1_vr_view(&c, 0, 0, 1, &aim, sh);
        const float* lean = V.pair[V.id % PAIRS].lean;
        assert(fabsf(sqrtf(dot(lean, lean)) - walk[i].lean) < 1e-3f);
    }
    V.pair[V.id % PAIRS].ns -= 2 * k_away_ns;  // a menu, and the player has sat down elsewhere
    head(0, 0, 0, -1.8f, 0, 0, 0);
    V.right_next = 0;
    c = camera(0, 0);
    d1_vr_view(&c, 0, 0, 1, &aim, sh);
    assert(dot(V.pair[V.id % PAIRS].lean, V.pair[V.id % PAIRS].lean) < 1e-6f);
    // recentred with the controllers: the game's camera is where the head is now, whichever way the body has been turned
    D1VrPose at;
    head(0.8f, -0.4f, 0.2f, 3, 0.2f, -1, 0);
    d1_vr_recenter_at(&g_head, &at);
    assert(fabsf(at.pos[0] - 3) < 1e-5f && fabsf(at.pos[1] - 0.2f) < 1e-5f && fabsf(at.pos[2] + 1) < 1e-5f);
    assert(fabsf(at.q[1] - sinf(0.4f)) < 1e-4f && fabsf(at.q[3] - cosf(0.4f)) < 1e-4f && !at.q[0] && !at.q[2]);
    for (int i = 0; i < 2; i++) {
        V.right_next = 0;
        c = camera(1.1f * (float)i, 0);
        d1_vr_view(&c, 0, 0, 1, &aim, sh);
        const float* lean = V.pair[V.id % PAIRS].lean;
        assert(sqrtf(dot(lean, lean)) < 1e-4f);
    }
}

// Aiming down sights: the weapon stands as it was made for one eye, and that eye is the player's, not the point between the two
static D1VrHands g_sight_hands;
static int sight_hands(D1VrHands* out) { *out = g_sight_hands; return 1; }
static void test_sight(void) {
    fresh();
    head(0.4f, 0.1f, 0.2f, 0, 0, 0, 0);
    learn();
    D1VrCam c, aim;
    float sh[2][3];
    for (int aiming = 0; aiming < 2; aiming++) {
        d1_vr_aiming(aiming);
        if (aiming) V.pair[V.id % PAIRS].ns -= 2 * k_away_ns;  // long enough for the weapon to be there
        for (int e = 0; e < 2; e++) {
            c = camera(1, 0);
            assert(d1_vr_view(&c, 0, 0, 1, &aim, sh[e]) && V.right_next == !e);
        }
        float apart[3] = {sh[0][0] - sh[1][0], sh[0][1] - sh[1][1], sh[0][2] - sh[1][2]};
        assert(fabsf(sqrtf(dot(apart, apart)) - 0.064f) < 2e-4f);  // its depth stays right
        float right = sqrtf(dot(sh[1], sh[1]));
        assert(fabsf(right - (aiming ? 0.0f : 0.032f)) < 2e-4f);
    }
    // on the way there it moves without a step
    d1_vr_aiming(0);
    float last = 0;
    for (int i = 0; i < 30; i++) {
        V.pair[V.id % PAIRS].ns = vr_now() - 11111111ull;
        V.right_next = 0;
        c = camera(1, 0);
        d1_vr_view(&c, 0, 0, 1, &aim, sh[0]);
        float at = V.pair[V.id % PAIRS].at_eye;
        if (!i) last = at;
        assert(at <= last && last - at < 0.1f);
        last = at;
    }
    assert(last == 0);
    // both eyes from one frame: the renderer moves the weapon to each eye, and what is left to do is to bring it to the one that aims
    env("D1_VR", "3");
    d1_vr_both_eyes(1, "");
    for (int which = 0; which < 3; which++) {
        static const char* const name[3] = {"0", "1", "2"};
        env("D1_VR_SIGHT_EYE", name[which]);
        fresh();
        env("D1_VR", "3");
        learn();
        d1_vr_aiming(1);
        c = camera(1, 0);
        assert(d1_vr_view(&c, 0, 0, 1, &aim, sh[0]));
        V.pair[V.id % PAIRS].ns -= 2 * k_away_ns;
        c = camera(1, 0);
        u32 tag = d1_vr_view(&c, 0, 0, 1, &aim, sh[0]);
        D1VrPose mid;
        float d[3] = {0}, to[3];
        middle(&g_head, &mid);
        for (int i = 0; which && i < 3; i++) d[i] = g_head.eye[which - 1].pos[i] - mid.pos[i];
        to_game(d, 1, to);
        for (int i = 0; i < 3; i++) assert(fabsf(sh[0][i] - to[i]) < 1e-5f);
        assert(tag && fabsf(sqrtf(dot(sh[0], sh[0])) - (which ? 0.032f : 0)) < 1e-5f);
        // and the interface isn't moved apart: it is in one picture that both eyes get
        d1_vr_packet(0x1000, tag);
        assert(d1_vr_packet_stereo(0x1000) && d1_vr_showing() && d1_vr_packet_apart(0x1000) == 0);
    }
    d1_vr_both_eyes(0, "");
    env("D1_VR_SIGHT_EYE", "");
    // with the gun in the hand there is nothing to bring to an eye
    fresh();
    learn();
    D1VrHands two = {.gun = 1};
    two.hand[1].placed = 1;
    two.hand[1].aim.q[3] = 1;
    g_sight_hands = two;
    d1_vr_hand_source(sight_hands);
    d1_vr_gun(1, (D1VrKick){0, 0}, 5);
    c = camera(1, 0);
    assert(d1_vr_view(&c, 0, 0, 1, &aim, sh[0]) && V.pair[V.id % PAIRS].armed);
    d1_vr_aiming(1);
    for (int e = 0; e < 2; e++) {
        V.pair[V.id % PAIRS].ns -= e ? 0 : 2 * k_away_ns;
        V.right_next = e;
        c = camera(1, 0);
        assert(d1_vr_view(&c, 0, 0, 1, &aim, sh[1]));
        if (!e) {
            assert(V.pair[V.id % PAIRS].at_eye == 1);
            for (int i = 0; i < 3; i++) assert(fabsf(sh[0][i] - sh[1][i]) < 1e-5f);
        }
    }
    d1_vr_hand_source(NULL);
}

// Turning in steps: once a push of the stick, all of it in the next picture, and the head stays where it was
static void test_snap(void) {
    D1VrLook l;
    float ref = 0;
    const float step = 0.52359878f;  // 30 degrees
    env("D1_VR_SNAP", "30");
    fresh();
    head(0.2f, 0, 0, 0.3f, 0, 0.1f, 0);
    learn();
    static const struct { float x; int turns; } push[] = {{0, 0}, {0.6f, 0}, {0.75f, -1}, {1, 0}, {0.6f, 0}, {0.9f, 0}, {0.45f, 0}, {1, 0}, {0.3f, 0}, {0.8f, -1}, {-1, 0},
                                                          {0, 0}, {-0.71f, 1}, {-0.72f, 0}, {0.1f, 0}, {-0.69f, 0}};
    for (unsigned i = 0; i < sizeof push / sizeof *push; i++) {
        assert(d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1, .pitch = 0}, &ref, 0.033f, push[i].x, &l));
        assert(fabsf(l.turn - push[i].turns * step) < 1e-6f);  // (to the right is negative)
    }
    assert(d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1, .pitch = 0}, &ref, 0.033f, 0, &l) && d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1, .pitch = 0}, &ref, 0.001f, 1, &l) && fabsf(l.turn + step) < 1e-6f);  // however short the tick
    d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1}, &ref, 0.033f, 0, &l);
    // the next pair is turned whole, before the game's camera has followed and after
    D1VrCam a = camera(0.4f, 0), b = camera(0.4f, 0), c = camera(0.4f - step, 0), aim;
    float sh[3], lean[3];
    d1_vr_view(&a, 0, 0, 1, &aim, sh);
    memcpy(lean, V.pair[V.id % PAIRS].lean, sizeof lean);
    V.right_next = 0;
    d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1}, &ref, 0.033f, 1, &l);
    d1_vr_view(&b, -step, 0, 1, &aim, sh);
    assert(fabsf(wrap(atan2f(b.fwd[1], b.fwd[0]) - atan2f(a.fwd[1], a.fwd[0])) + step) < 1e-4f);
    for (int i = 0; i < 3; i++) assert(fabsf(V.pair[V.id % PAIRS].lean[i] - lean[i]) < 1e-5f);  // the room turns about the head
    V.right_next = 0;
    d1_vr_view(&c, 0, 0, 1, &aim, sh);
    for (int i = 0; i < 3; i++) assert(fabsf(c.fwd[i] - b.fwd[i]) < 1e-5f && fabsf(c.pos[i] - b.pos[i]) < 1e-4f);
    // A look pass between asking for the yaw on its way and building the view: both of the one moment, or the picture jumps for a frame
    d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1}, &ref, 0.033f, 0, &l);
    V.right_next = 0;
    c = camera(0.4f - step, 0);
    d1_vr_note_facing(0);
    d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1}, &ref, 0.033f, 1, &l);
    d1_vr_view(&c, 0, 0, 1, &aim, sh);
    for (int i = 0; i < 3; i++) assert(fabsf(c.fwd[i] - b.fwd[i]) < 1e-5f);
    V.right_next = 0;
    c = camera(0.4f - step, 0);
    d1_vr_note_facing(0);
    d1_vr_view(&c, -step, 0, 1, &aim, sh);
    assert(fabsf(wrap(atan2f(c.fwd[1], c.fwd[0]) - atan2f(b.fwd[1], b.fwd[0])) + step) < 1e-4f);
    static const struct { const char* set; float turn; int said; } bad[] = {{"", 0, 0}, {"0", 0, 0}, {"15", 15, 0}, {"90", 90, 0}, {"10", 0, 1}, {"120", 0, 1}, {"-30", 0, 1}, {"much", 0, 1}};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {  // anything else is smooth turning, at D1_VR_TURN's speed
        env("D1_VR_SNAP", bad[i].set);
        fresh();
        d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1, .pitch = 0}, &ref, 0.1f, 0, &l);
        d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1, .pitch = 0}, &ref, 0.1f, 1, &l);
        assert(fabsf(l.turn + (bad[i].turn > 0 ? bad[i].turn : 12) * k_deg) < 1e-5f && (strstr(g_said, "D1_VR_SNAP") != NULL) == bad[i].said);
    }
    env("D1_VR_SNAP", "");
    d1_vr_look(&(D1VrGameLook){.have_ref = 1, .turns = 1, .pitch = 0}, &ref, 0.1f, 0, &l);
}

// The gun in the hand: the model's grip lies where the hand is and its barrel along the way the hand points, for both eyes
static D1VrHands g_two;
static int g_controllers = 1;
static int two_hands(D1VrHands* out) { *out = g_two; return g_controllers; }
static void test_gun_in_hand(void) {
    d1_vr_hand_source(two_hands);
    for (int n = 0; n < 2000; n++) {
        fresh();
        head(0, 0, 0, 0, 0, 0, 0);
        learn();
        D1VrCam first = camera(0, 0), ahead_of;
        float none[3];
        assert(d1_vr_view(&first, 0, 0, 1, &ahead_of, none));  // the game's camera is here: from now on the head leans away from it
        V.right_next = 0;
        head(rnd(-3, 3), rnd(-1, 1), rnd(-0.4f, 0.4f), rnd(-0.2f, 0.2f), rnd(-0.2f, 0.2f), rnd(-0.2f, 0.2f), 0);
        float hy = rnd(-3, 3), hp = rnd(-1.2f, 1.2f), qy[4] = {0, sinf(hy / 2), 0, cosf(hy / 2)}, qp[4] = {sinf(hp / 2), 0, 0, cosf(hp / 2)}, gy = rnd(-3, 3), ref = rnd(-3, 3);
        g_two = (D1VrHands){.gun = n & 1, .kick = 1};
        D1VrHand* h = &g_two.hand[g_two.gun];
        h->placed = 1;
        qmul(qy, qp, h->aim.q);
        for (int i = 0; i < 3; i++) { h->aim.pos[i] = rnd(-0.6f, 0.6f); h->grip.pos[i] = h->aim.pos[i] + rnd(-0.05f, 0.05f); }
        // the weapon is wherever the game's animation has its first bone; the arms' is at the feet, and says nothing
        float bone[3] = {0.32f, -0.13f, -0.14f}, feet[3] = {0.012f, 0, -1.66f}, x[3] = {1, 0, 0};
        if (n & 2) {
            for (int i = 0; i < 3; i++) bone[i] = i ? rnd(-0.4f, 0.3f) : rnd(0.1f, 0.8f);
            float a = rnd(-0.35f, 0.35f), b = rnd(-0.3f, 0.3f);  // the game holds it a little off straight ahead
            x[0] = cosf(a) * cosf(b); x[1] = sinf(a) * cosf(b); x[2] = sinf(b);
            assert(d1_vr_gun_part(9, 8, feet, bone, x) == 1);
        }
        assert(d1_vr_gun_part(3, 72, feet, feet, x) == 1 && d1_vr_gun_part(3, 72, feet, feet, x) == 0);
        d1_vr_gun(1, (D1VrKick){0, 0}, 5);
        D1VrCam game = camera(gy, 0), eye[2], aim[2];
        float shift[2][3], at[3], points[3], d[3], base = wrap(gy - ref);
        V.body.have = 0;  // (put there)
        for (int e = 0; e < 2; e++) { eye[e] = game; assert(d1_vr_view(&eye[e], 0, ref, 1, &aim[e], shift[e])); }
        const Pair* p = &V.pair[V.id % PAIRS];
        D1VrPose mid;
        middle(&g_head, &mid);
        static const float ahead[3] = {0, 0, -1};
        turn(h->aim.q, ahead, d);
        to_game(d, base, points);
        for (int i = 0; i < 3; i++) d[i] = h->aim.pos[i] - mid.pos[i];
        to_game(d, base, at);
        float palm[3];
        for (int i = 0; i < 3; i++) d[i] = h->grip.pos[i] - mid.pos[i];
        to_game(d, base, palm);
        for (int i = 0; i < 3; i++) { at[i] += game.pos[i] + p->lean[i]; palm[i] += game.pos[i] + p->lean[i]; }  // the hand in the game's world
        for (int e = 0; e < 2; e++) {
            const float *f = aim[e].fwd, *u = aim[e].up;
            float left[3] = {u[1] * f[2] - u[2] * f[1], u[2] * f[0] - u[0] * f[2], u[0] * f[1] - u[1] * f[0]};
            float barrel[3];
            for (int i = 0; i < 3; i++) barrel[i] = f[i] * x[0] + left[i] * x[1] + u[i] * x[2];
            assert(dot(barrel, points) > 0.99999f && fabsf(dot(f, u)) < 1e-4f && fabsf(dot(u, u) - 1) < 1e-3f);
            if (!(n & 2)) assert(dot(f, points) > 0.99999f);
            for (int i = 0; i < 3; i++)  // the game draws the model at the eye, turned by aim, moved by shift
                assert(fabsf(eye[e].pos[i] + shift[e][i] + f[i] * bone[0] + left[i] * bone[1] + u[i] * bone[2] - palm[i]) < 2e-4f);
        }
        // the body under the headset (d1body.c) is told of the same places
        D1VrBody you;
        assert(d1_vr_body(p->id * 2, &you) && you.armed && you.gun == g_two.gun && fabsf(you.base - p->base) < 1e-6f && you.hand[you.gun].holds == -1 && !you.hand[!you.gun].placed);
        assert(dot(you.hand[you.gun].ahead, points) > 0.99999f && fabsf(dot(you.hand[you.gun].up, points)) < 1e-4f && !d1_vr_body(0, &you) && !d1_vr_body((p->id + 1) * 2, &you));
        assert(d1_vr_body(p->id * 2, &you));
        for (int i = 0; i < 3; i++) assert(fabsf(you.hand[you.gun].at[i] - palm[i]) < 2e-4f && fabsf(you.eye[i] - game.pos[i] - p->lean[i]) < 2e-4f);
        h->holds = D1VR_GUN_TOO;  // the weapon logic has the hand on the gun, a little aside of where it is
        h->shown = h->grip;
        h->shown.q[3] = 1;
        h->shown.pos[1] += 0.03f;
        assert(d1_vr_body(p->id * 2, &you) && you.hand[you.gun].holds == 1 && fabsf(you.hand[you.gun].at[2] - palm[2] - 0.03f) < 2e-4f);
        D1VrBarrel b;
        assert(d1_vr_barrel(base, (D1VrKick){0, 0}, &b) && dot(b.dir, points) > 0.99999f);
        for (int i = 0; i < 3; i++) assert(fabsf(game.pos[i] + b.muzzle[i] - (at[i] + points[i] * 0.3f)) < 2e-4f);
        assert(d1_vr_barrel(base, (D1VrKick){0.1f, 0}, &b) && fabsf(dot(b.dir, points) - cosf(0.1f)) < 1e-5f && b.dir[2] > points[2] && b.kick.up == 0.1f);  // a kick raises it
        assert(d1_vr_barrel(base, (D1VrKick){0, 0.1f}, &b) && fabsf(dot(b.dir, points) - cosf(0.1f)) < 1e-5f && b.dir[1] * points[0] - b.dir[0] * points[1] > 0);  // or turns it to the left
        g_two.kick = 0.5f;
        assert(d1_vr_barrel(base, (D1VrKick){0.1f, 0.1f}, &b) && fabsf(dot(b.dir, points) - cosf(0.05f) * cosf(0.05f)) < 1e-5f && b.kick.up == 0.05f && b.kick.left == 0.05f);  // less of it through both hands
    }
    // the animation is followed, but not at once: a kick is seen. Another part of it doesn't take over while the weapon is there
    fresh();
    float bone[3] = {0.4f, -0.1f, -0.2f}, up[3] = {0.4f, 0, 0}, x[3] = {1, 0, 0}, off[3] = {0.98f, -0.19900f, 0}, away[3] = {0.5f, 0, -0.866f};
    d1_vr_gun_part(9, 8, bone, bone, x);
    V.weapon.ns -= 10000000ull;  // 10 ms later
    d1_vr_gun_part(9, 8, up, up, x);
    assert(V.weapon.at[2] < -0.15f && V.weapon.at[2] > -0.199f);
    for (int i = 0; i < 40; i++) {
        V.weapon.ns -= 10000000ull;
        d1_vr_gun_part(9, 8, up, up, x);
        d1_vr_gun_part(10, 20, bone, bone, x);
    }
    assert(fabsf(V.weapon.at[2]) < 0.002f && V.weapon.slot == 9);
    // so is the barrel, but not a reload, which turns the gun over
    d1_vr_gun_part(9, 8, up, up, off);
    for (int i = 0; i < 40; i++) { V.weapon.ns -= 10000000ull; d1_vr_gun_part(9, 8, up, up, off); }
    assert(V.weapon.dir[1] < -0.19f && fabsf(dot(V.weapon.dir, V.weapon.dir) - 1) < 1e-4f);
    for (int i = 0; i < 80; i++) { V.weapon.ns -= 10000000ull; d1_vr_gun_part(9, 8, up, up, away); }
    assert(V.weapon.dir[0] > 0.9999f);
    V.weapon.ns -= 300000000ull;  // put away: the next one is where it is
    d1_vr_gun_part(10, 20, bone, bone, x);
    assert(V.weapon.slot == 10 && V.weapon.at[2] == -0.2f && strstr(g_said, "part 9, 8 bones") && strstr(g_said, "first bone 0.400 -0.100 -0.200"));
    // not in the hand: before the face, as ever. The same when the hand isn't seen, or the simulation hasn't said so for a while
    for (int how = 0; how < 4; how++) {
        fresh();
        head(0.3f, 0.1f, 0, 0, 0, 0, 0);
        learn();
        g_two.hand[g_two.gun].placed = how != 1;
        g_controllers = how != 2;
        d1_vr_gun(how != 0, (D1VrKick){0, 0}, 5);
        if (how == 3) V.gun.ns -= 300000000ull;
        D1VrCam c = camera(0, 0), aim;
        float sh[3], ahead[3] = {cosf(0.3f) * cosf(0.1f), sinf(0.3f) * cosf(0.1f), sinf(0.1f)};
        assert(d1_vr_view(&c, 0, 0, 1, &aim, sh) && dot(aim.fwd, ahead) > 0.99999f && sqrtf(dot(sh, sh)) < 0.0325f);
        D1VrBarrel b;
        assert(d1_vr_barrel(0, (D1VrKick){0, 0}, &b) == (how == 0 || how == 3));
        g_two.hand[g_two.gun].placed = g_controllers = 1;
    }
    d1_vr_hand_source(NULL);
}

// D1_VR=3: the game draws one picture from the middle of the head, and what eyes.h makes of its matrices puts a point
// where the headset's own eyes see it
static void test_both(void) {
    for (int n = 0; n < 3000; n++) {
        fresh();
        env("D1_VR", "3");
        env("D1_VR_FRUSTUM", n & 1 ? "eye" : "");
        d1_vr_both_eyes(1, "");
        assert(d1_vr_both() && d1_vr_wanted());
        head(0, 0, 0, 0, 0, 0, 0);
        learn();
        EyeCams cams[3];
        assert(!d1_vr_cams(cams, 3));
        float gy = rnd(-3, 3), shift[3], m[16], w[16];
        D1VrCam game = camera(gy, 0.3f), cam = game, aim;
        assert(d1_vr_view(&cam, 0, 0, 1, &aim, shift) && dot(V.org, V.org) == 0);  // the game's camera is where the head was first
        cam = game;
        head(rnd(-3, 3), rnd(-1.2f, 1.2f), rnd(-0.6f, 0.6f), rnd(-0.16f, 0.16f), rnd(-0.16f, 0.16f), rnd(-0.16f, 0.16f), n & 2 ? 0.09f : 0);
        u32 tag = d1_vr_view(&cam, 0, 0, 1, &aim, shift);
        assert(tag && !d1_vr_eye(tag) && !memcmp(cam.fwd, aim.fwd, 12) && shift[0] == 0 && shift[1] == 0 && shift[2] == 0);
        assert(d1_vr_clock(0.01f) == 0.01f);  // nothing is held
        projection(cam.fov, m);
        memcpy(w, m, sizeof w);
        assert(d1_vr_frustum(tag, m, 0) && d1_vr_frustum(tag, w, 1) && m[8] == 0 && m[9] == 0);  // one picture for both: straight ahead in its middle
        d1_vr_projection(tag, cam.fov, m);
        D1VrPose drawn[2];
        float seen[2][4];
        u64 ns;
        assert(d1_vr_drawn(d1_vr_pair(tag), drawn, seen, &ns) && !memcmp(drawn, g_head.eye, sizeof drawn));
        assert(d1_vr_cams(cams, 3) == 1 && cams[0].id == d1_vr_pair(tag) && cams[0].depth[0][1] == m[14]);
        // the view's constants, as the game makes them
        float r[8][4] = {{0}}, out[2][8][4], right[3];
        const float *f = cam.fwd, *u = cam.up;
        right[0] = f[1] * u[2] - f[2] * u[1]; right[1] = f[2] * u[0] - f[0] * u[2]; right[2] = f[0] * u[1] - f[1] * u[0];
        for (int i = 0; i < 3; i++) { r[4][i] = right[i]; r[5][i] = u[i]; r[6][i] = -f[i]; r[7][i] = cam.pos[i]; }
        r[7][3] = 1;
        for (int i = 0; i < 4; i++) {
            float c[4] = {0, 0, 0, i == 3};  // row i of world to camera
            for (int k = 0; k < 3; k++) c[k] = i < 3 ? r[4 + k][i] : -dot(cam.pos, r[4 + k]);
            r[i][0] = c[0] * m[0]; r[i][1] = c[1] * m[5]; r[i][2] = c[2] * m[10] + c[3] * m[14]; r[i][3] = -c[2];
        }
        int which;
        double c, d;
        assert(eye_scope((const float (*)[4])r, cams, 1, &which, &c, &d) == 1);
        EyeView v = eye_view_make(&cams[which], c, d);
        memcpy(out[0], r, sizeof r);
        memcpy(out[1], r, sizeof r);
        assert(eye_patch((const float (*)[4])r, 8, &v, 1, 0, 0, 0, out[0], out[1]) == EYE_TO);
        for (int k = 0; k < 8; k++) {
            float room[3] = {rnd(-4, 4), rnd(-3, 3), rnd(-4, 4)}, world[3];
            to_game(room, gy, world);
            for (int i = 0; i < 3; i++) world[i] += game.pos[i];
            for (int e = 0; e < 2; e++) {
                float at[3], inv[4] = {-g_head.eye[e].q[0], -g_head.eye[e].q[1], -g_head.eye[e].q[2], g_head.eye[e].q[3]}, q[3], clip[4];
                for (int i = 0; i < 3; i++) at[i] = room[i] - g_head.eye[e].pos[i];
                turn(inv, at, q);
                if (q[2] > -0.3f) continue;
                for (int j = 0; j < 4; j++) clip[j] = world[0] * out[e][0][j] + world[1] * out[e][1][j] + world[2] * out[e][2][j] + out[e][3][j];
                const float* t = seen[e];
                float hx = 2 * (q[0] / -q[2] - t[0]) / (t[1] - t[0]) - 1, hy = 2 * (q[1] / -q[2] - t[3]) / (t[2] - t[3]) - 1;
                if (fabsf(hx) > 2 || fabsf(hy) > 2) continue;
                assert(clip[3] > 0 && fabsf(clip[0] / clip[3] - hx) < 4e-3f && fabsf(clip[1] / clip[3] - hy) < 4e-3f);
            }
        }
    }
    // the next frame is the next pair; in a menu the renderer is told soon that there is none
    D1VrCam c = camera(0, 0), aim;
    float shift[3], m[16];
    EyeCams cams[2];
    u32 a = d1_vr_view(&c, 0, 0, 1, &aim, shift);
    c = camera(0, 0);
    u32 b = d1_vr_view(&c, 0, 0, 1, &aim, shift);
    projection(c.fov, m);
    assert(d1_vr_pair(b) == d1_vr_pair(a) + 1 && d1_vr_frustum(b, m, 0) && d1_vr_cams(cams, 2) > 0);
    for (int i = 0; i < FLAT_FRAMES; i++) { c = camera(0, 0); assert(!d1_vr_view(&c, 0, 0, 0, &aim, shift)); }
    assert(!d1_vr_cams(cams, 2));
    // a graphics card that can't: the eyes take turns
    fresh();
    env("D1_VR", "3");
    d1_vr_both_eyes(0, "a test");
    head(0, 0, 0, 0, 0, 0, 0);
    learn();
    c = camera(0, 0);
    a = d1_vr_view(&c, 0, 0, 1, &aim, shift);
    c = camera(0, 0);
    b = d1_vr_view(&c, 0, 0, 1, &aim, shift);
    assert(!d1_vr_both() && !d1_vr_eye(a) && b == a + 1 && !d1_vr_cams(cams, 2) && strstr(g_said, "the eyes take turns"));
}

// Arriving somewhere, the headset waits for the world to be whole; after a menu it doesn't
static int g_missing_now;
static int missing_now(void) { return g_missing_now; }
static u32 look(int first_person) {
    D1VrCam c = camera(0, 0), aim;
    float shift[3];
    return d1_vr_view(&c, 0, 0, first_person, &aim, shift);
}
static void test_settling(void) {
    const u64 s = 1000000000ull;
    fresh();
    env("D1_VR", "3");
    d1_vr_both_eyes(1, "");
    d1_vr_waits_for(missing_now);
    head(0, 0, 0, 0, 0, 0, 0);
    learn();
    g_missing_now = 100;
    assert(look(1) && !d1_vr_settling());  // flat for a moment only
    assert(!look(0));
    V.flat_ns -= 6 * s;
    g_missing_now = 0;
    assert(look(1) && d1_vr_settling());  // the first frame has asked for nothing yet
    g_missing_now = 100;
    V.wait_ns -= 2 * s;
    assert(look(1) && d1_vr_settling() && look(1) && d1_vr_settling() && !strstr(g_said, "in stereo now"));
    g_missing_now = 5;
    assert(look(1) && !d1_vr_settling() && strstr(g_said, "in stereo now, 2.0 s after arriving; 5 pipelines"));
    g_missing_now = 500;  // walking on into something new: no going back
    assert(look(1) && !d1_vr_settling());
    assert(!look(0));
    V.flat_ns -= 6 * s;
    assert(look(1) && d1_vr_settling());
    V.wait_ns -= 21 * s;
    assert(look(1) && !d1_vr_settling());  // not for ever
    assert(!look(0));
    V.flat_ns -= 6 * s;
    assert(look(1) && d1_vr_settling() && !look(0) && !d1_vr_settling());  // a menu in between
    d1_vr_both_eyes(0, "a test");
    V.flat_ns -= 6 * s;
    assert(look(1) && !d1_vr_settling());
    d1_vr_waits_for(NULL);
}

static void test_off(void) {
    memset(&V, 0, sizeof V);
    atomic_store(&g_ready, 0);
    env("D1_VR", "1");
    d1_vr_ready(1);
    D1VrCam c = camera(1, 0), was = c, aim;
    float sh[3], ref = 0;
    D1VrLook l;
    assert(!d1_vr_on() && !d1_vr_view(&c, 0.5f, 0, 1, &aim, sh) && !memcmp(&c, &was, sizeof c));
    assert(!d1_vr_look(&(D1VrGameLook){.have_ref = 0, .turns = 1, .pitch = 0}, &ref, 0.01f, 1, &l) && !d1_vr_flip(1));
}

static void test_eye_size(void) {
    static const struct { const char *vr, *eye; u32 w, h; } t[] = {
        {"2", "2688x2880", 2688, 2880}, {"2", "2700x2890", 2688, 2880}, {"2", "", 0, 0}, {"2", "0", 0, 0}, {"2", "2880", 0, 0}, {"2", "2688x2880p", 0, 0},
        {"2", "4096x4096", 0, 0}, {"2", "640x480", 0, 0}, {"1", "2688x2880", 0, 0}, {"0", "2688x2880", 0, 0}};
    const char* was = getenv("D1_VR");
    char keep[8] = "";
    if (was) snprintf(keep, sizeof keep, "%s", was);
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++) {
        u32 w = 0, h = 0;
        env("D1_VR", t[i].vr);
        env("D1_VR_EYE", t[i].eye);
        assert(d1_vr_eye_size(&w, &h) == (t[i].w != 0) && w == t[i].w && h == t[i].h);
    }
    env("D1_VR_EYE", "");
    env("D1_VR", keep);
}

int main(void) {
    d1_vr_source(headset_eyes);
    test_eye_size();
    test_off();
    test_geometry();
    test_pairs();
    test_clock();
    test_flips();
    test_aim();
    test_room();
    test_sight();
    test_snap();
    test_gun_in_hand();
    test_both();
    test_settling();
    puts("vr_stereo_test: ok");
    return 0;
}

// SPDX-License-Identifier: GPL-2.0-or-later
// For the tests of the body under the headset: a skeleton of simple measures with the names the game's has. None of its numbers are the game's.
// Include it after src/d1bodyik.c.
#pragma once
static int g_count;
static uint32_t g_name[BODY_BONES];
static int16_t g_parent[BODY_BONES];
static BodyXf g_rest[BODY_BONES];
static int bone(uint32_t name, int parent, float x, float y, float z) {
    int i = g_count++;
    g_name[i] = name;
    g_parent[i] = (int16_t)parent;
    // Any turn will do for a bone at rest: the solver must not care which way its axes lie
    float q[4] = {sinf(i * 1.7f), cosf(i * 0.9f), sinf(i * 0.4f + 1), 0.3f + cosf(i * 2.3f)};
    qnorm(q);
    g_rest[i] = (BodyXf){.q = {q[0], q[1], q[2], q[3]}, .p = {x, y, z}, .s = 1};
    return i;
}
static void made_up_body(float size) {
    g_count = 0;
    int ped = bone(body_name(B_PEDESTAL), -1, 0, 0, 0), hip = bone(body_name(B_PELVIS), ped, 0, 0, 1.0f);
    bone(12345, ped, 0, 0, 0);  // one nobody knows
    int s1 = bone(body_name(B_SPINE1), hip, 0, 0, 1.06f), s2 = bone(body_name(B_SPINE2), s1, 0, 0, 1.16f), s3 = bone(body_name(B_SPINE3), s2, -0.01f, 0, 1.26f);
    int n1 = bone(body_name(B_NECK1), s3, -0.03f, 0, 1.55f), n2 = bone(body_name(B_NECK2), n1, -0.02f, 0, 1.6f), head = bone(body_name(B_HEAD), n2, 0, 0, 1.65f);
    for (int side = 0; side < 2; side++) {
        float y = side ? -1.0f : 1.0f;
        bone(body_name(B_EYE + side), head, 0.1f, 0.03f * y, 1.7f);
        int thigh = bone(body_name(B_THIGH + side), hip, 0, 0.1f * y, 0.95f), calf = bone(body_name(B_CALF + side), thigh, 0.03f, 0.1f * y, 0.5f);
        int foot = bone(body_name(B_FOOT + side), calf, -0.03f, 0.1f * y, 0.1f);
        bone(body_name(B_TOE + side), foot, 0.1f, 0.1f * y, 0.03f);
        int clav = bone(body_name(B_CLAV + side), s3, 0, 0.05f * y, 1.45f), upper = bone(body_name(B_UPPER + side), clav, 0, 0.2f * y, 1.45f);
        bone(body_name(B_SHOULDER_TWIST + side), upper, 0, 0.2f * y, 1.45f);
        int fore = bone(body_name(B_FORE + side), upper, 0.1f, 0.3f * y, 1.25f);
        bone(body_name(B_WRIST_TWIST + side), fore, 0.3f, 0.35f * y, 1.1f);
        int hand = bone(body_name(B_HAND + side), fore, 0.3f, 0.35f * y, 1.1f);
        // The grip: x the way the fingers point, z to the thumb, on the side of the palm
        float x[3] = {4, y, -3}, z[3] = {3, 0, 4}, l[3], q[4];
        unit(x);
        add(z, x, -dot(z, x), z);
        unit(z);
        cross(z, x, l);
        axes(x, l, z, q);
        float n[3] = {l[0] * -y, l[1] * -y, l[2] * -y}, h[3] = {0.3f, 0.35f * y, 1.1f};
        int grip = bone(body_name(B_GRIP + side), hand, h[0] + 0.1f * x[0] + 0.05f * n[0], h[1] + 0.1f * x[1] + 0.05f * n[1], h[2] + 0.1f * x[2] + 0.05f * n[2]);
        memcpy(g_rest[grip].q, q, 16);
        for (int f = 0; f < 5; f++) {
            float out = f ? 0.03f - 0.02f * (float)(f - 1) : 0.05f, far = f ? 0.1f : 0.04f;
            int up = hand;
            for (int j = 0; j < 3; j++) {
                float d = far + 0.035f * (float)j;
                up = bone(body_name(B_FINGER + 15 * side + 3 * f + j), up, h[0] + d * x[0] + out * z[0], h[1] + d * x[1] + out * z[1], h[2] + d * x[2] + out * z[2]);
            }
        }
    }
    for (int i = 0; i < g_count; i++) for (int k = 0; k < 3; k++) g_rest[i].p[k] *= size;
}

// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the headset's two controllers, through OpenXR's actions. No gamepad driver and no made-up device: what they press goes
// where the game reads its pad (input.c), and what the game's vibration asks for comes back as haptics.
//
// The actions are read once a headset frame, on the headset's thread, right after xrWaitFrame: the runtime has news once a
// frame, and that thread is the session's owner. None of these calls uses the Vulkan queue, so they need no d1vk_lock(). The game's side only
// takes the last answer. It is good for half a second: if the headset's thread gets stuck, no button stays down.
#include "d1xrinput.h"

#ifndef OPENXR_H_
int d1_xrin_get(PadState* out) { (void)out; return 0; }
int d1_xrin_hands(D1VrHands* out) { (void)out; return 0; }
void d1_xrin_rumble(u8 large, u8 small) { (void)large, (void)small; }
int d1_xrin_shows(u32 button, int whose, char name[D1_XRIN_NAME]) { (void)button, (void)whose, (void)name; return 0; }
#else

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "d1vrcarry.h"
#include "d1vrpad.h"

#define XRIN_FUNCS(X)                                                                                                  \
    X(xrStringToPath) X(xrPathToString) X(xrCreateActionSet) X(xrCreateAction) X(xrSuggestInteractionProfileBindings) \
    X(xrAttachSessionActionSets) X(xrGetCurrentInteractionProfile) X(xrSyncActions) X(xrGetActionStateBoolean)        \
    X(xrGetActionStateFloat) X(xrGetActionStateVector2f) X(xrApplyHapticFeedback) X(xrStopHapticFeedback)             \
    X(xrCreateActionSpace) X(xrLocateSpace)

enum { MOVE, LOOK, AIM, FIRE, GRENADE, MELEE, JUMP, CROUCH, RELOAD, SWITCH, SPRINT, HIGHLIGHT, MENU, BUZZ_OTHER, BUZZ_GUN,
       GRIP_LEFT, GRIP_RIGHT, AIM_LEFT, AIM_RIGHT, ACTIONS };
enum { TOUCH, INDEX, SIMPLE, KINDS };
enum { XRIN_STALE_MS = 500, XRIN_BUZZ_MS = 120, XRIN_BUZZ_AGAIN_MS = 60 };
#define LH "/user/hand/left/"
#define RH "/user/hand/right/"
static const struct {
    const char *name, *label;  // the label is what a runtime's own page for changing controls shows
    XrActionType type;
    const char* path[KINDS];   // NULL: this kind has nothing for it
} k_action[ACTIONS] = {
    [MOVE]       = {"move", "Move", XR_ACTION_TYPE_VECTOR2F_INPUT, {LH "input/thumbstick", LH "input/thumbstick"}},
    [LOOK]       = {"look", "Look", XR_ACTION_TYPE_VECTOR2F_INPUT, {RH "input/thumbstick", RH "input/thumbstick"}},
    [AIM]        = {"aim", "Aim (L2)", XR_ACTION_TYPE_FLOAT_INPUT, {LH "input/trigger/value", LH "input/trigger/value"}},
    [FIRE]       = {"fire", "Fire (R2)", XR_ACTION_TYPE_FLOAT_INPUT, {RH "input/trigger/value", RH "input/trigger/value"}},
    // An Index knows a hand that lies on the grip (value) from one that squeezes it (force).
    [GRENADE]    = {"grenade", "Grenade (L1)", XR_ACTION_TYPE_FLOAT_INPUT, {LH "input/squeeze/value", LH "input/squeeze/force"}},
    [MELEE]      = {"melee", "Melee (R1)", XR_ACTION_TYPE_FLOAT_INPUT, {RH "input/squeeze/value", RH "input/squeeze/force"}},
    [JUMP]       = {"jump", "Jump (cross)", XR_ACTION_TYPE_BOOLEAN_INPUT, {RH "input/a/click", RH "input/a/click", RH "input/select/click"}},
    [CROUCH]     = {"crouch", "Crouch (circle)", XR_ACTION_TYPE_BOOLEAN_INPUT, {RH "input/b/click", RH "input/b/click", LH "input/select/click"}},
    [RELOAD]     = {"reload", "Reload and use (square)", XR_ACTION_TYPE_BOOLEAN_INPUT, {LH "input/x/click", LH "input/a/click", RH "input/menu/click"}},
    [SWITCH]     = {"switch_weapon", "Switch weapon (triangle)", XR_ACTION_TYPE_BOOLEAN_INPUT, {LH "input/y/click", LH "input/b/click"}},
    [SPRINT]     = {"sprint", "Sprint (L3)", XR_ACTION_TYPE_BOOLEAN_INPUT, {LH "input/thumbstick/click", LH "input/thumbstick/click"}},
    [HIGHLIGHT]  = {"highlight", "Melee on foot, else highlight player (R3); held: recentre, d-pad, Ghost", XR_ACTION_TYPE_BOOLEAN_INPUT, {RH "input/thumbstick/click", RH "input/thumbstick/click"}},
    // An Index's own menu buttons are the system's: a firm press on its left trackpad.
    [MENU]       = {"menu", "Menu (options)", XR_ACTION_TYPE_BOOLEAN_INPUT, {LH "input/menu/click", LH "input/trackpad/force", LH "input/menu/click"}},
    [BUZZ_OTHER] = {"buzz_other", "Vibration, other hand", XR_ACTION_TYPE_VIBRATION_OUTPUT, {LH "output/haptic", LH "output/haptic", LH "output/haptic"}},
    [BUZZ_GUN]   = {"buzz_gun", "Vibration, gun hand", XR_ACTION_TYPE_VIBRATION_OUTPUT, {RH "output/haptic", RH "output/haptic", RH "output/haptic"}},
    [GRIP_LEFT]  = {"grip_left", "Left hand", XR_ACTION_TYPE_POSE_INPUT, {LH "input/grip/pose", LH "input/grip/pose", LH "input/grip/pose"}},
    [GRIP_RIGHT] = {"grip_right", "Right hand", XR_ACTION_TYPE_POSE_INPUT, {RH "input/grip/pose", RH "input/grip/pose", RH "input/grip/pose"}},
    [AIM_LEFT]   = {"aim_left", "Left hand points", XR_ACTION_TYPE_POSE_INPUT, {LH "input/aim/pose", LH "input/aim/pose", LH "input/aim/pose"}},
    [AIM_RIGHT]  = {"aim_right", "Right hand points", XR_ACTION_TYPE_POSE_INPUT, {RH "input/aim/pose", RH "input/aim/pose", RH "input/aim/pose"}},
};
static const struct { const char *name, *path; int kind, plus; } k_profile[] = {
    {"Oculus Touch", "/interaction_profiles/oculus/touch_controller", TOUCH, 0},
    {"Touch Plus", "/interaction_profiles/meta/touch_controller_plus", TOUCH, 1},
    {"Valve Index", "/interaction_profiles/valve/index_controller", INDEX, 0},
    {"simple controller", "/interaction_profiles/khr/simple_controller", SIMPLE, 0},
};

static struct {  // the headset's thread's, and before that the starting thread's
    PFN_xrGetInstanceProcAddr get;
    int plus;           // the runtime knows a Quest 3's controllers by their own name
#define X(n) PFN_##n n;
    XRIN_FUNCS(X)
#undef X
    XrInstance inst;
    XrActionSet set;
    XrAction act[ACTIONS];
    XrPath hand[2], profile[2];
    XrSpace space[4];   // of GRIP_LEFT and the three after it
    int ok, ours, failed;
    int left;           // the player's gun hand is the left one
    int gun;            // the hand that has it now: 0 left, 1 right
    int turn;           // the kind of controllers whose buttons are looked at next (learn_buttons)
    u64 looked;         // at the profiles, last
    D1VrPad pad;
    float strength;
    u32 buzz;           // sent last, and when
    u64 buzz_at;
    int buzzing[2];
    struct { u64 until; float strength; } own[2];  // by hand, left and right: a buzz of the weapon logic's, which the game's gives way to
} in;
static atomic_uint g_xrin_rumble;  // large << 8 | small
static struct { pthread_mutex_t m; PadState pad; D1VrHands hands[2]; u64 at, at_ns; } now_held = {.m = PTHREAD_MUTEX_INITIALIZER};  // at: ms; 0: nothing to give

static u64 xrin_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64)ts.tv_sec * 1000000000ull + (u64)ts.tv_nsec;
}
static u64 xrin_ms(void) { return xrin_ns() / 1000000 + 1; }
static void hand_over(const PadState* pad, const D1VrHands hands[2], u64 at) {  // hands: for now, and for a headset frame later
    pthread_mutex_lock(&now_held.m);
    if (pad) now_held.pad = *pad;
    if (hands) memcpy(now_held.hands, hands, sizeof now_held.hands);
    now_held.at_ns = xrin_ns();
    now_held.at = at;
    pthread_mutex_unlock(&now_held.m);
}
static int last_held(PadState* pad, D1VrHands hands[2], float* t) {
    pthread_mutex_lock(&now_held.m);
    int ok = now_held.at && xrin_ms() - now_held.at < XRIN_STALE_MS;
    if (ok && pad) *pad = now_held.pad;
    if (ok && hands) {
        memcpy(hands, now_held.hands, sizeof now_held.hands);
        s64 apart = hands[1].time - hands[0].time;
        *t = apart > 0 ? fminf((float)(xrin_ns() - now_held.at_ns) / (float)apart, 2.0f) : 0;
    }
    pthread_mutex_unlock(&now_held.m);
    return ok;
}
int d1_xrin_get(PadState* out) { return last_held(out, NULL, NULL); }
int d1_xrin_hands(D1VrHands* out) {
    D1VrHands h[2];
    float t;
    if (!last_held(NULL, h, &t)) return 0;
    *out = h[0];
    out->time += (s64)((float)(h[1].time - h[0].time) * t);
    for (int i = 0; i < 2; i++) {
        if (!h[0].hand[i].placed || !h[1].hand[i].placed) continue;
        d1_vr_between(&h[0].hand[i].grip, &h[1].hand[i].grip, t, &out->hand[i].grip);
        d1_vr_between(&h[0].hand[i].aim, &h[1].hand[i].aim, t, &out->hand[i].aim);
        d1_vr_between(&h[0].hand[i].shown, &h[1].hand[i].shown, t, &out->hand[i].shown);
    }
    return 1;
}
void d1_xrin_rumble(u8 large, u8 small) { atomic_store(&g_xrin_rumble, (u32)large << 8 | small); }

// ---- setting up ----
u32 d1_xrin_extensions(PFN_xrGetInstanceProcAddr get, const char** ext) {
    const char* off = getenv("D1_VR_INPUT");
    if (off && !strcmp(off, "0")) { d1_log("[xr] D1_VR_INPUT=0: the headset's controllers are not used"); return 0; }
    in.get = get;
    PFN_xrEnumerateInstanceExtensionProperties list = NULL;
    u32 n = 0;
    if (XR_FAILED(get(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", (PFN_xrVoidFunction*)&list)) || !list ||
        XR_FAILED(list(NULL, 0, &n, NULL)) || !n) return 0;
    XrExtensionProperties* have = calloc(n, sizeof *have);
    if (!have) return 0;
    for (u32 i = 0; i < n; i++) have[i].type = XR_TYPE_EXTENSION_PROPERTIES;
    if (XR_SUCCEEDED(list(NULL, n, &n, have)))
        for (u32 i = 0; i < n; i++)
            if (!strcmp(have[i].extensionName, "XR_META_touch_controller_plus")) in.plus = 1;
    free(have);
    if (in.plus) *ext = "XR_META_touch_controller_plus";
    return (u32)in.plus;
}

static int fine(XrResult r, const char* what) {
    if (XR_FAILED(r)) d1_log("[xr] no controllers: %s answered %d", what, (int)r);
    return XR_SUCCEEDED(r);
}
static int gun_left(void) {
    const char* hand = getenv("D1_VR_HAND");
    return hand && !strcmp(hand, "left");
}
// The part's path for a left-handed player: the same part of the other controller. Touch has other letters there, and its only
// menu button is on the left one for everybody.
static const char* for_hand(int a, int kind, int left, char* buf, size_t n) {
    const char* path = k_action[a].path[kind];
    if (!path || !left || a >= GRIP_LEFT || (a == MENU && kind == TOUCH)) return path;
    int right = !strncmp(path, RH, sizeof RH - 1);
    const char* part = path + (right ? sizeof RH : sizeof LH) - 1;
    static const char* const face[][2] = {{"input/a/click", "input/x/click"}, {"input/b/click", "input/y/click"}};
    for (int i = 0; kind == TOUCH && i < 2; i++)
        if (!strcmp(part, face[i][!right])) { part = face[i][right]; break; }
    snprintf(buf, n, "%s%s", right ? LH : RH, part);
    return buf;
}
#undef LH
#undef RH

// ---- the game's buttons, as the player finds them ----
// Which part gives the game a button is asked of the layout itself: every part, and every part with another one held, is pressed in
// d1vp_step() without the game seeing it. So the pictures can't say anything else than what the parts do, whatever the layout.
static void set_control(D1VrControls* h, int a, float x, float y) {  // what an action is to the layout: for real presses, and for these
    switch (a) {
    case MOVE:      h->lx = x; h->ly = y; break;
    case LOOK:      h->rx = x; h->ry = y; break;
    case AIM:       h->l2 = x; break;
    case FIRE:      h->r2 = x; break;
    case GRENADE:   h->l1 = x; break;
    case MELEE:     h->r1 = x; break;
    case JUMP:      h->a = x != 0; break;
    case CROUCH:    h->b = x != 0; break;
    case RELOAD:    h->x = x != 0; break;
    case SWITCH:    h->y = x != 0; break;
    case SPRINT:    h->l3 = x != 0; break;
    case HIGHLIGHT: h->r3 = x != 0; break;
    case MENU:      h->menu = x != 0; break;
    }
}
enum { SHOWN = 23 };  // the bits of PadState.buttons, and the two sticks
static struct { pthread_mutex_t m; int known, kind; char name[2][KINDS][SHOWN][D1_XRIN_NAME]; } shown = {.m = PTHREAD_MUTEX_INITIALIZER};

static u32 gives(D1VrPad* p, const D1VrControls* h, u64 now) {
    PadState s;
    d1vp_step(p, h, now, &s);
    return s.buttons | (s.lx != 0x80 || s.ly != 0x80 ? D1_XRIN_LSTICK : 0) | (s.rx != 0x80 || s.ry != 0x80 ? D1_XRIN_RSTICK : 0);
}
// A part's name; way: '_' for one that is held, and for a stick its direction, or '!' for a click. 0: these controllers don't have it.
static int part_name(int a, int kind, int left, char way, char* out, size_t n) {
    char buf[XR_MAX_PATH_LENGTH];
    const char *path = for_hand(a, kind, left, buf, sizeof buf), *part = path ? strstr(path, "/input/") : NULL;
    static const struct { const char* part; char what; } k_part[] = {{"a/", 'A'}, {"b/", 'B'}, {"x/", 'X'}, {"y/", 'Y'}, {"trigger/", 'T'},
        {"select/", 'T'}, {"squeeze/", 'G'}, {"thumbstick", 'S'}, {"menu/", 'M'}, {"trackpad/", 'P'}};
    if (!part) return 0;
    for (unsigned i = 0; i < sizeof k_part / sizeof *k_part; i++) {
        if (strncmp(part + 7, k_part[i].part, strlen(k_part[i].part))) continue;
        // Touch has its letters once, so they say the hand too
        char hand[2] = {strstr(path, "/right/") ? 'R' : 'L'}, does[2] = {k_part[i].what == 'S' || way == '_' ? way : 0};
        snprintf(out, n, "%s%c%s", kind == TOUCH && i < 4 ? "" : hand, k_part[i].what, does);
        return 1;
    }
    return 0;
}
static void learn_kind(const D1VrPad* like, int hands, int kind, int left, char name[SHOWN][D1_XRIN_NAME]) {
    u32 found = 0;
    // a press that ends, one that lasts, one with another part held: whichever does it first is the easiest
    for (int pass = 0; pass < 3; pass++)
        for (int a = MOVE; a <= MENU; a++) {
            if (!k_action[a].path[kind]) continue;
            int stick = k_action[a].type == XR_ACTION_TYPE_VECTOR2F_INPUT;
            for (int hold = pass == 2 ? AIM : MENU; hold <= MENU; hold++) {
                if (pass == 2 && (hold == a || !k_action[hold].path[kind])) continue;
                for (int w = 0; w < (stick ? 4 : 1); w++) {
                    D1VrPad p = *like;
                    D1VrControls c = {.hands = (u8)hands};
                    d1vp_reset(&p);
                    u64 t = 1000;
                    u32 own = gives(&p, &c, t), got;
                    if (pass == 2) {
                        set_control(&c, hold, 1, 0);
                        gives(&p, &c, t += 10);
                        own |= gives(&p, &c, t += 400);  // long enough for a chord, too short for what a long press does
                    }
                    set_control(&c, a, stick ? (float)(w == 3) - (float)(w == 2) : 1, (float)(w == 0) - (float)(w == 1));
                    got = gives(&p, &c, t += 10);
                    got |= gives(&p, &c, t += pass == 1 ? 1500 : 60);
                    set_control(&c, a, 0, 0);
                    got = (got | gives(&p, &c, t += 10)) & ~own & ~found;
                    for (int bit = 0; bit < SHOWN; bit++) {
                        if (!(got >> bit & 1)) continue;
                        char held[D1_XRIN_NAME] = "", part[D1_XRIN_NAME];
                        int whole = 1u << bit == D1_XRIN_LSTICK || 1u << bit == D1_XRIN_RSTICK;
                        if (pass == 2 && !part_name(hold, kind, left, '_', held, sizeof held)) continue;
                        if (!part_name(a, kind, left, whole ? 0 : stick ? "^v<>"[w] : pass == 1 ? '_' : '!', part, sizeof part)) continue;
                        snprintf(name[bit], D1_XRIN_NAME, "%.5s%s%.5s", held, held[0] ? "+" : "", part);
                        found |= 1u << bit;
                    }
                }
            }
        }
}
static void learn_buttons(const D1VrPad* like, int left, int from, int to) {  // in both layouts
    for (int i = from * 2; i < to * 2 + 2; i++) {
        int k = i / 2, hands = i % 2;
        char name[SHOWN][D1_XRIN_NAME] = {0};
        learn_kind(like, hands, k, left, name);
        pthread_mutex_lock(&shown.m);
        memcpy(shown.name[hands][k], name, sizeof name);
        shown.known |= i == KINDS * 2 - 1;
        pthread_mutex_unlock(&shown.m);
    }
}
int d1_xrin_shows(u32 button, int whose, char name[D1_XRIN_NAME]) {
    pthread_mutex_lock(&shown.m);
    int known = shown.known;
    pthread_mutex_unlock(&shown.m);
    if (!known) learn_buttons(&(D1VrPad){0}, gun_left(), 0, KINDS - 1);  // no headset yet, or none at all
    pthread_mutex_lock(&shown.m);
    int hands = d1_vr_carry_layout(whose & D1_XRIN_ON_FOOT);
    whose &= ~D1_XRIN_ON_FOOT;
    int kind = whose == D1_XRIN_TOUCH ? TOUCH : whose == D1_XRIN_INDEX ? INDEX : shown.kind;
    name[0] = 0;
    for (int bit = 0; bit < SHOWN; bit++) {
        if (!(button >> bit & 1)) continue;
        const char* one = shown.name[hands][kind][bit];
        size_t n = strlen(one);
        if (!n) { name[0] = 0; break; }
        if (!name[0]) { memcpy(name, one, n + 1); continue; }
        // more ways of one stick: up with down, or all of it
        size_t have = strlen(name);
        if (strncmp(name, one, n - 1) || have > n || !strchr("^v<>", one[n - 1])) { name[0] = 0; break; }
        name[n - 1] = button == (D1VP_UP | D1VP_DOWN) ? '|' : 0;
    }
    pthread_mutex_unlock(&shown.m);
    return name[0] != 0;
}

// ---- setting up, with the runtime ----
static int suggest(unsigned p) {
    XrActionSuggestedBinding b[ACTIONS];
    XrInteractionProfileSuggestedBinding s = {.type = XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING, .suggestedBindings = b};
    for (int a = 0; a < ACTIONS; a++) {
        char other[XR_MAX_PATH_LENGTH];
        const char* path = for_hand(a, k_profile[p].kind, in.left, other, sizeof other);
        if (!path) continue;
        b[s.countSuggestedBindings].action = in.act[a];
        if (!fine(in.xrStringToPath(in.inst, path, &b[s.countSuggestedBindings++].binding), path)) return 0;
    }
    XrResult r = in.xrStringToPath(in.inst, k_profile[p].path, &s.interactionProfile);
    if (XR_SUCCEEDED(r)) r = in.xrSuggestInteractionProfileBindings(in.inst, &s);
    if (XR_FAILED(r)) d1_log("[xr] controls: the runtime refused %s (%d)", k_profile[p].name, (int)r);
    return XR_SUCCEEDED(r);
}
void d1_xrin_attach(XrInstance inst, XrSession session) {
    if (!in.get) return;
    in.inst = inst;
#define X(n) if (XR_FAILED(in.get(inst, #n, (PFN_xrVoidFunction*)&in.n)) || !in.n) { d1_log("[xr] no controllers: the runtime has no %s", #n); return; }
    XRIN_FUNCS(X)
#undef X
    XrActionSetCreateInfo sc = {.type = XR_TYPE_ACTION_SET_CREATE_INFO};
    snprintf(sc.actionSetName, sizeof sc.actionSetName, "destiny");
    snprintf(sc.localizedActionSetName, sizeof sc.localizedActionSetName, "Destiny");
    if (!fine(in.xrCreateActionSet(inst, &sc, &in.set), "xrCreateActionSet")) return;
    for (int a = 0; a < ACTIONS; a++) {
        XrActionCreateInfo ac = {.type = XR_TYPE_ACTION_CREATE_INFO, .actionType = k_action[a].type};
        snprintf(ac.actionName, sizeof ac.actionName, "%s", k_action[a].name);
        snprintf(ac.localizedActionName, sizeof ac.localizedActionName, "%s", k_action[a].label);
        if (!fine(in.xrCreateAction(in.set, &ac, &in.act[a]), k_action[a].name)) return;
    }
    const char* hand = getenv("D1_VR_HAND");
    in.left = gun_left();
    if (hand && *hand && !in.left && strcmp(hand, "right")) d1_log("[xr] D1_VR_HAND=%s is neither left nor right: using right", hand);
    char known[128] = "";
    for (unsigned p = 0; p < sizeof k_profile / sizeof *k_profile; p++) {
        if ((k_profile[p].plus && !in.plus) || !suggest(p)) continue;
        size_t n = strlen(known);
        snprintf(known + n, sizeof known - n, "%s%s", n ? ", " : "", k_profile[p].name);
    }
    if (!known[0]) { d1_log("[xr] no controllers: the runtime took none of the layouts"); return; }
    XrSessionActionSetsAttachInfo at = {.type = XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO, .countActionSets = 1, .actionSets = &in.set};
    if (!fine(in.xrAttachSessionActionSets(session, &at), "xrAttachSessionActionSets")) return;
    in.xrStringToPath(inst, "/user/hand/left", &in.hand[0]);
    in.xrStringToPath(inst, "/user/hand/right", &in.hand[1]);
    for (int i = 0; i < 4; i++) {
        XrActionSpaceCreateInfo sp = {.type = XR_TYPE_ACTION_SPACE_CREATE_INFO, .action = in.act[GRIP_LEFT + i], .poseInActionSpace.orientation.w = 1};
        if (XR_FAILED(in.xrCreateActionSpace(session, &sp, &in.space[i]))) in.space[i] = XR_NULL_HANDLE;  // the buttons work without
    }
    in.strength = d1_vr_env("D1_VR_RUMBLE", 1.0f, 0.0f, 4.0f);
    d1vp_reset(&in.pad);
    d1_vr_carry_start(in.left);
    in.gun = !in.left;
    learn_buttons(&in.pad, in.left, 0, KINDS - 1);
    in.ok = 1;
    d1_log("[xr] controls ready: %s%s", known, in.left ? "; the gun is in the left hand" : "");
}

// ---- each headset frame ----
static int button(XrSession s, int a, int* on) {
    XrActionStateGetInfo gi = {.type = XR_TYPE_ACTION_STATE_GET_INFO, .action = in.act[a]};
    XrActionStateBoolean st = {.type = XR_TYPE_ACTION_STATE_BOOLEAN};
    if (XR_FAILED(in.xrGetActionStateBoolean(s, &gi, &st)) || !st.isActive) return 0;
    *on = 1;
    return st.currentState != XR_FALSE;
}
static float amount(XrSession s, int a, int* on) {
    XrActionStateGetInfo gi = {.type = XR_TYPE_ACTION_STATE_GET_INFO, .action = in.act[a]};
    XrActionStateFloat st = {.type = XR_TYPE_ACTION_STATE_FLOAT};
    if (XR_FAILED(in.xrGetActionStateFloat(s, &gi, &st)) || !st.isActive) return 0;
    *on = 1;
    return st.currentState;
}
static void stick(XrSession s, int a, float* x, float* y, int* on) {
    XrActionStateGetInfo gi = {.type = XR_TYPE_ACTION_STATE_GET_INFO, .action = in.act[a]};
    XrActionStateVector2f st = {.type = XR_TYPE_ACTION_STATE_VECTOR2F};
    *x = *y = 0;
    if (XR_FAILED(in.xrGetActionStateVector2f(s, &gi, &st)) || !st.isActive) return;
    *on = 1;
    *x = st.currentState.x;
    *y = st.currentState.y;
}
static int read_controls(XrSession s, D1VrControls* h, u8 hand[2]) {  // 0: neither controller is on; hand: which one, left and right
    int on = 0, other = 0, gun = 0;
    for (int a = MOVE; a <= MENU; a++) {
        float x = 0, y = 0;
        if (k_action[a].type == XR_ACTION_TYPE_VECTOR2F_INPUT) stick(s, a, &x, &y, &on);
        else if (k_action[a].type == XR_ACTION_TYPE_FLOAT_INPUT) x = amount(s, a, a == AIM || a == GRENADE ? &other : a == FIRE || a == MELEE ? &gun : &on);
        else x = (float)button(s, a, &on);
        set_control(h, a, x, y);
    }
    hand[in.left] = (u8)other;
    hand[!in.left] = (u8)gun;
    return on | other | gun;
}

static int locate(XrSpace what, XrSpace space, XrTime time, D1VrPose* out, int* seen) {
    const XrSpaceLocationFlags valid = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    XrSpaceLocation l = {.type = XR_TYPE_SPACE_LOCATION};
    if (!what || XR_FAILED(in.xrLocateSpace(what, space, time, &l)) || (l.locationFlags & valid) != valid) return 0;
    *out = (D1VrPose){{l.pose.position.x, l.pose.position.y, l.pose.position.z}, {l.pose.orientation.x, l.pose.orientation.y, l.pose.orientation.z, l.pose.orientation.w}};
    *seen = (l.locationFlags & XR_SPACE_LOCATION_POSITION_TRACKED_BIT) != 0;
    return 1;
}
static void find_hands(const D1VrControls* c, XrSpace space, XrTime time, D1VrHands* out) {
    *out = (D1VrHands){.gun = !in.left, .kick = 1, .time = time};
    for (int i = 0; i < 2; i++) {
        D1VrHand* h = &out->hand[i];
        int gun = i == out->gun, aim_seen;
        h->squeeze = gun ? c->r1 : c->l1;
        h->trigger = gun ? c->r2 : c->l2;
        h->placed = locate(in.space[i], space, time, &h->grip, &h->seen) && locate(in.space[2 + i], space, time, &h->aim, &aim_seen);
        if (!h->placed) h->seen = 0;
        h->shown = h->grip;
        h->holds = gun ? D1VR_GUN : D1VR_EMPTY;
    }
}

static void which_controllers(XrSession s, u64 now) {
    if (in.looked && now - in.looked < 1000) return;
    in.looked = now;
    for (int i = 0; i < 2; i++) {
        XrInteractionProfileState st = {.type = XR_TYPE_INTERACTION_PROFILE_STATE};
        if (XR_FAILED(in.xrGetCurrentInteractionProfile(s, in.hand[i], &st)) || st.interactionProfile == in.profile[i]) continue;
        in.profile[i] = st.interactionProfile;
        char name[XR_MAX_PATH_LENGTH] = "none";
        u32 n = 0;
        if (st.interactionProfile) in.xrPathToString(in.inst, st.interactionProfile, sizeof name, &n, name);
        d1_log("[xr] the %s controller: %s", i ? "right" : "left", name);
        for (unsigned p = 0; p < sizeof k_profile / sizeof *k_profile; p++) {
            if (strcmp(name, k_profile[p].path)) continue;
            pthread_mutex_lock(&shown.m);
            shown.kind = k_profile[p].kind;
            pthread_mutex_unlock(&shown.m);
        }
    }
    learn_buttons(&in.pad, in.left, in.turn, in.turn);  // a layout may change while the game runs. One kind at a time: 50 us
    in.turn = (in.turn + 1) % KINDS;
}

static void buzz(XrSession s, int hand, float strength, int ms, float hz) {  // hand: 0 left, 1 right; hz 0: as the runtime likes
    XrHapticActionInfo ai = {.type = XR_TYPE_HAPTIC_ACTION_INFO, .action = in.act[hand == !in.left ? BUZZ_GUN : BUZZ_OTHER]};
    if (strength <= 0) {
        if (in.buzzing[hand]) in.xrStopHapticFeedback(s, &ai);
        in.buzzing[hand] = 0;
        return;
    }
    XrHapticVibration v = {.type = XR_TYPE_HAPTIC_VIBRATION, .duration = (XrDuration)ms * 1000000, .frequency = hz > 0 ? hz : XR_FREQUENCY_UNSPECIFIED, .amplitude = strength};
    in.xrApplyHapticFeedback(s, &ai, (const XrHapticBaseHeader*)&v);
    in.buzzing[hand] = 1;
}
// The game says when a motor starts and when it stops. Each buzz is a short one, given again while it lasts: whatever goes wrong,
// it ends by itself.
static void rumble(XrSession s, u64 now) {
    u32 v = atomic_load(&g_xrin_rumble);
    if (v == in.buzz && (!v || now - in.buzz_at < XRIN_BUZZ_AGAIN_MS)) return;
    if (v && !in.buzz_at) d1_log("[xr] first vibration on the controllers (%u, %u)", v >> 8, v & 255);
    in.buzz = v;
    in.buzz_at = now;
    float hand[2];  // the other one, the gun's
    d1vp_rumble((u8)(v >> 8), (u8)v, in.strength, hand);
    for (int i = 0; i < 2; i++) {
        float strength = hand[i == in.gun];
        if (now >= in.own[i].until || strength > in.own[i].strength) buzz(s, i, strength, XRIN_BUZZ_MS, 0);
    }
}
static void own_buzz(XrSession s, u64 now, const D1VrCarried* c) {  // short ones: taken, drawn, loaded
    for (int i = 0; i < 2; i++) {
        float strength = fminf(1, c->buzz[i].strength * in.strength);
        if (!(strength > 0) || !(c->buzz[i].seconds > 0)) continue;
        int ms = (int)lrintf(fminf(c->buzz[i].seconds, 1) * 1000);
        buzz(s, i, strength, ms, c->buzz[i].hz);
        in.own[i].until = now + (u64)ms;
        in.own[i].strength = strength;
    }
}

int d1_xrin_frame(XrSession session, XrSpace space, XrTime time, u64 period, const D1VrHead* head) {
    if (!in.ok) return 0;
    XrActiveActionSet active = {in.set, XR_NULL_PATH};
    XrActionsSyncInfo si = {.type = XR_TYPE_ACTIONS_SYNC_INFO, .countActiveActionSets = 1, .activeActionSets = &active};
    XrResult r = in.xrSyncActions(session, &si);
    if (XR_FAILED(r) && !in.failed++) d1_log("[xr] xrSyncActions failed: %d", (int)r);
    int ours = r == XR_SUCCESS;  // XR_SESSION_NOT_FOCUSED is a success too: the headset's own menu has them
    if (ours != in.ours) d1_log(ours ? "[xr] the controllers are the game's" : "[xr] the controllers are not the game's: the headset's menu has them");
    in.ours = ours;
    u64 now = xrin_ms();
    D1VrControls c = {0};
    u8 on[2];
    if (ours) which_controllers(session, now);
    if (!ours || !read_controls(session, &c, on)) {
        d1_vr_carry_rest();
        d1vp_reset(&in.pad);
        in.buzz = 0;
        hand_over(NULL, NULL, 0);
        return 0;
    }
    PadState pad;
    D1VrHands hands[2];
    D1VrCarried carried;
    find_hands(&c, space, time, &hands[0]);
    find_hands(&c, space, time + (XrTime)period, &hands[1]);
    d1_vr_carry_frame(head, hands, on, &c.l1, &c.r1, &c.l2, &c.r2, &carried);  // whose is a squeeze? What isn't the weapon's is the pad's
    in.gun = hands[0].gun;
    c.hands = (u8)d1_vr_carry_layout(0);
    if (c.hands) c.l2 = on[!in.gun] ? hands[0].hand[!in.gun].trigger : 0;  // (raised sights come back as a press, not as this trigger)
    int recenter = d1vp_step(&in.pad, &c, now, &pad);
    pad.buttons |= carried.press;
    if (carried.press & D1VP_L2) pad.l2 = 255;
    hand_over(&pad, hands, now);
    own_buzz(session, now, &carried);
    rumble(session, now);
    if (recenter) {
        d1_log("[xr] recentred");
        buzz(session, !in.left, 0.6f, 80, 0);
        d1_vr_carry_recentred();
    }
    return recenter;
}

int d1_xrin_points(XrSpace space, XrTime time, D1VrPose* aim) {
    int seen;
    return in.ok && in.ours && (d1_vr_carry_aim(time, aim) || locate(in.space[2 + in.gun], space, time, aim, &seen));
}

void d1_xrin_stop(void) {
    if (in.ok) d1_vr_carry_rest();
    in.ok = 0;
    hand_over(NULL, NULL, 0);
}
#endif

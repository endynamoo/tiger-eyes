// SPDX-License-Identifier: GPL-2.0-or-later
// A made-up OpenXR runtime's actions, for the tests of src/d1xrinput.c: two controllers whose parts are pressed by their
// OpenXR path. As a real runtime does, it refuses a layout that names a part its controller doesn't have (the lists are the
// OpenXR registry's), and gives an action what the layout of the controller in the hand binds it to.
#pragma once
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifndef FAKE_CALL
#define FAKE_CALL() ((void)0)  // checked at each call that takes the session
#endif

#define FAKE_L "/user/hand/left/"
#define FAKE_R "/user/hand/right/"
#define FAKE_TOUCH "/interaction_profiles/oculus/touch_controller"
#define FAKE_PLUS "/interaction_profiles/meta/touch_controller_plus"
#define FAKE_INDEX "/interaction_profiles/valve/index_controller"
#define FAKE_SIMPLE "/interaction_profiles/khr/simple_controller"

static struct {
    int has_plus, has_curve, no_actions, refuse_all;  // what the runtime is like
    const char* refuse;                    // a profile it doesn't take
    const char* holds;                     // the controllers in the hands; NULL: asleep
    int off[2];                            // one of them asleep
    XrResult sync;
    char path[128][96];
    int npath;
    struct { char name[64]; XrActionType type; } act[32];
    int nact, set, attached, syncs;
    struct { char profile[96]; XrActionSuggestedBinding b[32]; u32 n; } layout[8];
    int nlayout;
    struct { char path[96]; float x, y; } down[32];
    int ndown;
    struct { int given, stopped; float strength; XrDuration lasts; } buzz[2];  // left, right
    XrPosef at[2];                         // the hands; all 0: not to be found. The aim is 5 cm ahead of the grip
    int guessed[2], no_spaces;
    float moves;                           // how far they go in a headset frame, x
    XrTime asked;                          // the first moment asked for in this frame
    XrSpace located_in;
    uintptr_t space_of[8];                 // an action
    int nspace;
} K;

static const char* const k_touch_parts[] = {FAKE_L "input/x/click", FAKE_L "input/y/click", FAKE_L "input/menu/click", FAKE_R "input/a/click", FAKE_R "input/b/click",
    "*input/squeeze/value", "*input/trigger/value", "*input/thumbstick", "*input/thumbstick/click", "*input/thumbrest/touch", "*input/grip/pose", "*input/aim/pose", "*output/haptic", NULL};
static const char* const k_index_parts[] = {"*input/a/click", "*input/b/click", "*input/squeeze/value", "*input/squeeze/force", "*input/trigger/value", "*input/trigger/click",
    "*input/thumbstick", "*input/thumbstick/click", "*input/trackpad/force", "*input/trackpad/touch", "*input/grip/pose", "*input/aim/pose", "*output/haptic", NULL};
static const char* const k_simple_parts[] = {"*input/select/click", "*input/menu/click", "*input/grip/pose", "*input/aim/pose", "*output/haptic", NULL};
static int fake_has(const char* profile, const char* path) {
    const char* const* p = !strcmp(profile, FAKE_TOUCH) || (K.has_plus && !strcmp(profile, FAKE_PLUS)) ? k_touch_parts
                         : !strcmp(profile, FAKE_INDEX) ? k_index_parts : !strcmp(profile, FAKE_SIMPLE) ? k_simple_parts : NULL;
    for (; p && *p; p++) {
        if (**p != '*') { if (!strcmp(*p, path)) return 1; }
        else if ((!strncmp(path, FAKE_L, 16) && !strcmp(path + 16, *p + 1)) || (!strncmp(path, FAKE_R, 17) && !strcmp(path + 17, *p + 1))) return 1;
    }
    return 0;
}

static void fake_push(const char* path, float x, float y) {  // 0, 0: let go
    int i = 0;
    while (i < K.ndown && strcmp(K.down[i].path, path)) i++;
    if (i == K.ndown) snprintf(K.down[K.ndown++].path, 96, "%s", path);
    K.down[i].x = x;
    K.down[i].y = y;
}
static void fake_all_up(void) { K.ndown = 0; }

static XrResult XRAPI_CALL k_xrStringToPath(XrInstance i, const char* s, XrPath* out) {
    (void)i;
    int n = 0;
    while (n < K.npath && strcmp(K.path[n], s)) n++;
    if (n == K.npath) snprintf(K.path[K.npath++], 96, "%s", s);
    *out = (XrPath)n + 1;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrPathToString(XrInstance i, XrPath p, uint32_t cap, uint32_t* n, char* out) {
    (void)i;
    *n = (uint32_t)snprintf(out, cap, "%s", K.path[p - 1]) + 1;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrCreateActionSet(XrInstance i, const XrActionSetCreateInfo* c, XrActionSet* out) {
    (void)i;
    assert(c->actionSetName[0] && c->localizedActionSetName[0]);
    K.set = 1;
    *out = (XrActionSet)(uintptr_t)0x5E7;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrCreateAction(XrActionSet s, const XrActionCreateInfo* c, XrAction* out) {
    assert(s == (XrActionSet)(uintptr_t)0x5E7 && !K.attached && c->localizedActionName[0]);
    assert(strspn(c->actionName, "abcdefghijklmnopqrstuvwxyz0123456789-_.") == strlen(c->actionName) && c->actionName[0]);
    for (int a = 0; a < K.nact; a++) assert(strcmp(K.act[a].name, c->actionName));
    snprintf(K.act[K.nact].name, 64, "%s", c->actionName);
    K.act[K.nact].type = c->actionType;
    *out = (XrAction)(uintptr_t)++K.nact;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrSuggestInteractionProfileBindings(XrInstance i, const XrInteractionProfileSuggestedBinding* s) {
    (void)i;
    const char* profile = K.path[s->interactionProfile - 1];
    assert(!K.attached && s->countSuggestedBindings && s->countSuggestedBindings <= 32);
    if (K.refuse_all || (K.refuse && !strcmp(K.refuse, profile)) || (!strcmp(profile, FAKE_PLUS) && !K.has_plus)) return XR_ERROR_PATH_UNSUPPORTED;
    for (u32 b = 0; b < s->countSuggestedBindings; b++) {
        const char* path = K.path[s->suggestedBindings[b].binding - 1];
        XrActionType t = K.act[(uintptr_t)s->suggestedBindings[b].action - 1].type;
        assert(fake_has(profile, path));
        assert((t == XR_ACTION_TYPE_VIBRATION_OUTPUT) == (strstr(path, "/output/") != NULL) && (t == XR_ACTION_TYPE_POSE_INPUT) == (strstr(path, "/pose") != NULL) && (t == XR_ACTION_TYPE_VECTOR2F_INPUT) == (strstr(path, "thumbstick") && !strstr(path, "click")));
    }
    memcpy(K.layout[K.nlayout].profile, profile, sizeof *K.path);
    memcpy(K.layout[K.nlayout].b, s->suggestedBindings, s->countSuggestedBindings * sizeof *s->suggestedBindings);
    K.layout[K.nlayout++].n = s->countSuggestedBindings;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrAttachSessionActionSets(XrSession s, const XrSessionActionSetsAttachInfo* a) {
    (void)s;
    FAKE_CALL();
    assert(!K.attached && a->countActionSets == 1 && a->actionSets[0] == (XrActionSet)(uintptr_t)0x5E7);
    K.attached = 1;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrSyncActions(XrSession s, const XrActionsSyncInfo* i) {
    (void)s;
    FAKE_CALL();
    assert(K.attached && i->countActiveActionSets == 1);
    K.syncs++;
    return K.sync;
}
static XrResult XRAPI_CALL k_xrGetCurrentInteractionProfile(XrSession s, XrPath hand, XrInteractionProfileState* st) {
    int right = !strcmp(K.path[hand - 1], "/user/hand/right");
    FAKE_CALL();
    assert(right || !strcmp(K.path[hand - 1], "/user/hand/left"));
    st->interactionProfile = XR_NULL_PATH;
    if (K.holds && !K.off[right]) k_xrStringToPath(XR_NULL_HANDLE, K.holds, &st->interactionProfile);
    (void)s;
    return XR_SUCCESS;
}
static int fake_bound(const XrActionStateGetInfo* g, XrActionType type, float* x, float* y) {  // 0: not active
    uintptr_t a = (uintptr_t)g->action;
    FAKE_CALL();
    assert(a && K.act[a - 1].type == type && K.sync == XR_SUCCESS);
    int l = 0, active = 0;
    *x = *y = 0;
    while (l < K.nlayout && (!K.holds || strcmp(K.layout[l].profile, K.holds))) l++;
    if (l == K.nlayout) return 0;
    for (u32 b = 0; b < K.layout[l].n; b++) {
        if ((uintptr_t)K.layout[l].b[b].action != a) continue;
        const char* path = K.path[K.layout[l].b[b].binding - 1];
        if (K.off[!strncmp(path, FAKE_R, 17)]) continue;
        active = 1;
        for (int d = 0; d < K.ndown; d++)
            if (!strcmp(K.down[d].path, path)) *x = K.down[d].x, *y = K.down[d].y;
    }
    return active;
}
static XrResult XRAPI_CALL k_xrGetActionStateBoolean(XrSession s, const XrActionStateGetInfo* g, XrActionStateBoolean* st) {
    float x, y;
    (void)s;
    st->isActive = (XrBool32)fake_bound(g, XR_ACTION_TYPE_BOOLEAN_INPUT, &x, &y);
    st->currentState = x >= 0.5f;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrGetActionStateFloat(XrSession s, const XrActionStateGetInfo* g, XrActionStateFloat* st) {
    float y;
    (void)s;
    st->isActive = (XrBool32)fake_bound(g, XR_ACTION_TYPE_FLOAT_INPUT, &st->currentState, &y);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrGetActionStateVector2f(XrSession s, const XrActionStateGetInfo* g, XrActionStateVector2f* st) {
    (void)s;
    st->isActive = (XrBool32)fake_bound(g, XR_ACTION_TYPE_VECTOR2F_INPUT, &st->currentState.x, &st->currentState.y);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrCreateActionSpace(XrSession s, const XrActionSpaceCreateInfo* c, XrSpace* out) {
    (void)s;
    FAKE_CALL();
    uintptr_t a = (uintptr_t)c->action;
    assert(a && K.act[a - 1].type == XR_ACTION_TYPE_POSE_INPUT && c->poseInActionSpace.orientation.w == 1 && K.nspace < 8);
    if (K.no_spaces) return XR_ERROR_RUNTIME_FAILURE;
    K.space_of[K.nspace] = a;
    *out = (XrSpace)(uintptr_t)(0x100 + K.nspace++);
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrLocateSpace(XrSpace what, XrSpace base, XrTime t, XrSpaceLocation* l) {
    FAKE_CALL();
    uintptr_t n = (uintptr_t)what - 0x100;
    assert(n < (uintptr_t)K.nspace && t > 0 && K.sync == XR_SUCCESS);
    K.located_in = base;
    if (!K.asked) K.asked = t;
    l->locationFlags = 0;
    int k = 0;
    while (k < K.nlayout && (!K.holds || strcmp(K.layout[k].profile, K.holds))) k++;
    for (u32 b = 0; k < K.nlayout && b < K.layout[k].n; b++) {
        if ((uintptr_t)K.layout[k].b[b].action != K.space_of[n]) continue;
        const char* path = K.path[K.layout[k].b[b].binding - 1];
        int right = !strncmp(path, FAKE_R, 17);
        if (K.off[right] || K.at[right].orientation.w == 0) continue;
        l->pose = K.at[right];
        if (K.asked && t > K.asked) l->pose.position.x += K.moves;
        if (strstr(path, "aim")) l->pose.position.z -= 0.05f;
        l->locationFlags = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | (K.guessed[right] ? 0 : XR_SPACE_LOCATION_POSITION_TRACKED_BIT);
    }
    return XR_SUCCESS;
}
static int fake_buzz_hand(const XrHapticActionInfo* i) {
    uintptr_t a = (uintptr_t)i->action;
    FAKE_CALL();
    assert(a && K.act[a - 1].type == XR_ACTION_TYPE_VIBRATION_OUTPUT && K.sync == XR_SUCCESS && K.nlayout);
    for (u32 b = 0; b < K.layout[0].n; b++)
        if ((uintptr_t)K.layout[0].b[b].action == a) return !strncmp(K.path[K.layout[0].b[b].binding - 1], FAKE_R, 17);
    assert(!"a vibration that is bound to nothing");
    return 0;
}
static XrResult XRAPI_CALL k_xrApplyHapticFeedback(XrSession s, const XrHapticActionInfo* i, const XrHapticBaseHeader* h) {
    (void)s;
    const XrHapticVibration* v = (const XrHapticVibration*)h;
    int hand = fake_buzz_hand(i);
    assert(v->type == XR_TYPE_HAPTIC_VIBRATION && v->amplitude > 0 && v->amplitude <= 1 && v->duration > 0);
    K.buzz[hand].given++;
    K.buzz[hand].strength = v->amplitude;
    K.buzz[hand].lasts = v->duration;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrStopHapticFeedback(XrSession s, const XrHapticActionInfo* i) {
    (void)s;
    int hand = fake_buzz_hand(i);
    K.buzz[hand].stopped++;
    K.buzz[hand].strength = 0;
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL k_xrEnumerateInstanceExtensionProperties(const char* layer, uint32_t cap, uint32_t* n, XrExtensionProperties* p) {
    assert(!layer);
    u32 have = 1 + (u32)K.has_plus + (u32)K.has_curve;
    *n = have;
    if (!cap) return XR_SUCCESS;
    assert(cap >= have && p[0].type == XR_TYPE_EXTENSION_PROPERTIES);
    snprintf(p[0].extensionName, sizeof p[0].extensionName, "XR_KHR_vulkan_enable2");
    if (K.has_curve) snprintf(p[1].extensionName, sizeof p[1].extensionName, "XR_KHR_composition_layer_cylinder");
    if (K.has_plus) snprintf(p[have - 1].extensionName, sizeof p[1].extensionName, "XR_META_touch_controller_plus");
    return XR_SUCCESS;
}
static XrResult XRAPI_CALL fake_actions(XrInstance i, const char* name, PFN_xrVoidFunction* out) {  // xrGetInstanceProcAddr's part
    (void)i;
    *out = NULL;
    if (!strcmp(name, "xrEnumerateInstanceExtensionProperties")) *out = (PFN_xrVoidFunction)k_xrEnumerateInstanceExtensionProperties;
#define X(n) if (!strcmp(name, #n) && !K.no_actions) *out = (PFN_xrVoidFunction)k_##n;
    XRIN_FUNCS(X)
#undef X
    return *out ? XR_SUCCESS : XR_ERROR_FUNCTION_UNSUPPORTED;
}

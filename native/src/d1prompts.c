// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: what the player really presses in place of the DualShock 4's button icons in the game's prompts
// ("Hold (E) to ..."): the keyboard's keys and the mouse's buttons, from the keys set in F10 > Controls, or the
// buttons of the headset's controllers (D1_VR), from their layout (d1xrinput.c; the pictures: d1vrart.h).
//
// Build 56578's text (layout and icon codes from Project Tiger's findings, d1_kbm_prompts.cpp in its
// shadPS4 fork; the code is our own): a string is a record {s64 offset of its parts, u32 count}, a part
// is 0x20 bytes: +0 s64 offset of its format (0: the default look), +8 s64 offset of its text, +0x10 u32
// hash of the string to put here, +0x14 u16 bytes, +0x16 u16 characters, +0x18 u16 added to every
// character, +0x1A u8, +0x1B u8 flags (bits 0-1: 0 plain text; bit 2: UTF-8). Offsets count from their own
// field's struct. A button icon is a one-character plain part whose character plus the shift is U+E000 and up.
//
// 1. Strings. Nearly every string the game shows comes out of two lookups, which end at eboot+0x8D5212
//    (record in rax) and eboot+0x8D5359 (record in r12). There a record with icons is swapped for a copy of
//    it with our characters, U+EC00 and up, one per picture. The game's own tables are never written, so the
//    keys can change at any time: the screens look their text up again and rebuild it when it differs
//    (eboot+0x94BE40), which also shows a key changed in F10, or the pad's icons again once it is used.
// 2. Prompts in the world (the Ghost's menu, "Hold to pick up") put the button's icon into the string
//    from the game's code, not from a string. Two functions build those texts as a list of runs; when the
//    list is done (eboot+0xA66A52 and eboot+0x9B6D58) the icons in it are replaced, and lose the pad
//    button's colour. A run is linked at +0x48: +0x18 u32 "has a colour", +0x1C four floats of colour,
//    +0x38 its UTF-16 text, +0x40 u32 length.
//    The button itself is often a texture there: see "button textures" below.
// 3. Glyphs. The game draws text with FreeType's cache. The character lookup (eboot+0x8D75A0) gives a
//    picture's character a glyph number of our own, and the bitmap lookup (eboot+0x8D7920) then returns
//    our bitmap for it, drawn at the text's size. An icon that got this far by another way is replaced
//    here too, in the colour it has.
//
// The icons are the glyphs of the game's own symbol font, whose glyph names say which button each is (56578):
// E000 cross, E001 circle, E002 square, E003 triangle, E004 and E005 touchpad, E006 R2, E007 L2, E008 L1, E009 R1,
// E010 right stick, E011 R3, E012 left stick, E013 L3, E014 to E017 d-pad up, right, down, left, E018 and E019
// options. E020 and E021 are the discs drawn behind a face button and behind the touchpad.
#define _GNU_SOURCE
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "d1vrart.h"
#include "d1vrpad.h"
#include "d1xrinput.h"
#include "settings.h"
#include "ui.h"

typedef struct { s64 fmt, text; u32 hash; u16 bytes, chars, shift; u8 style, flags; u32 pad; } Part;
typedef struct { s64 parts; u32 count, pad; } Rec;
_Static_assert(sizeof(Part) == 0x20 && sizeof(Rec) == 0x10, "the game's layout");

#define MAX_PARTS 64
#define LABEL 24
typedef struct {
    Rec r;
    Part p[MAX_PARTS];
    char label[MAX_PARTS][LABEL];
} Copy;

// Copies are used by the game right after the lookup; a ring this long is many frames' worth.
#ifndef NCOPY
#define NCOPY 1024
#endif
#define NSEEN 4096
static Copy* g_copy;
static u32 g_next;
static struct { u64 rec; u32 at; } g_seen[NSEEN];  // the copy last made for a record
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_debug, g_on, g_pics, g_font;  // our glyphs can be shown; there is a font to name keys with
static int g_vr_always;  // D1_PROMPTS_DEBUG=vr: the headset's controllers' pictures, without one
static atomic_ullong g_square_prompt_ms; // last frame a hold-Square world/Ghost prompt texture was drawn
static atomic_ullong g_orbit_prompt_ms;  // last frame Ghost Nav Mode's hold-Triangle Go to Orbit texture was drawn

static u64 prompts_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

int d1_prompts_interact_visible(void) {
    u64 t = atomic_load_explicit(&g_square_prompt_ms, memory_order_relaxed);
    return t && (prompts_ms() - t) < 200;
}

int d1_prompts_orbit_visible(void) {
    u64 t = atomic_load_explicit(&g_orbit_prompt_ms, memory_order_relaxed);
    return t && (prompts_ms() - t) < 200;
}

enum { IC_CROSS, IC_CIRCLE, IC_SQUARE, IC_TRIANGLE, IC_TOUCHPAD2, IC_TOUCHPAD, IC_R2, IC_L2, IC_L1, IC_R1, IC_RSTICK = 0x10, IC_R3, IC_LSTICK, IC_L3,
       IC_UP, IC_RIGHT, IC_DOWN, IC_LEFT, IC_OPTIONS, IC_OPTIONS2, IC_DISC = 0x20, IC_DISC_TOUCHPAD,
       IC_DPAD = 0x30, IC_UP_DOWN };  // these two are textures only
// actions in settings.c
enum { A_FWD = D1_KEY_FWD, A_BACK = D1_KEY_BACK, A_LEFT = D1_KEY_LEFT, A_RIGHT = D1_KEY_RIGHT,
       A_JUMP = D1_KEY_JUMP, A_CROUCH = D1_KEY_CROUCH, A_RELOAD = D1_KEY_RELOAD, A_USE = D1_KEY_INTERACT,
       A_ORBIT = D1_KEY_ORBIT, A_MELEE = D1_KEY_MELEE, A_GRENADE = D1_KEY_GRENADE,
       A_FIRE = D1_KEY_FIRE, A_AIM = D1_KEY_AIM, A_MENU = D1_KEY_MENU };

// ---- whose buttons ----
enum { BY_KEYS, BY_PAD, BY_VR };
enum { PAD_WAIT_MS = 120 };
static atomic_int g_last = -1, g_controller = -1;  // the device used last, and the controller used last; -1: none yet
static atomic_ullong g_pad_at;                     // since when a gamepad waits to take over from the headset's controllers
static void last_used(u64 now, int* last, int* controller) {
    u64 at = atomic_load(&g_pad_at);
    int in = at && now - at >= PAD_WAIT_MS;
    *last = in ? BY_PAD : atomic_load(&g_last);
    *controller = in ? BY_PAD : atomic_load(&g_controller);
}
// From the window's thread. A gamepad takes over from the headset's controllers a moment later than anything else does, and not if they
// are used in that moment: programs such as Virtual Desktop can make a gamepad out of them, and then each press comes both ways.
void d1_prompts_input(int device) {
    u64 now = prompts_ms();
    int last, controller;
    last_used(now, &last, &controller);
    PadState s;
    if (device == BY_PAD && (controller == BY_VR || (controller < 0 && d1_xrin_get(&s)))) {
        if (!atomic_load(&g_pad_at)) atomic_store(&g_pad_at, now);
        return;
    }
    atomic_store(&g_controller, device == BY_KEYS ? controller : device);
    atomic_store(&g_last, device);
    atomic_store(&g_pad_at, 0);
}

__attribute__((weak)) int d1_mouse_controller_layout_active(void);
__attribute__((weak)) int d1_mouse_vehicle_ctx(void);
__attribute__((weak)) int d1_mouse_in_vehicle(void);
__attribute__((weak)) int d1_mouse_in_sword(void);

static int shown_by(void) {
    if (g_vr_always) return BY_VR;
    int last, controller;
    last_used(prompts_ms(), &last, &controller);
    if (controller < 0) {  // nobody has pressed anything: in a headset they are about to
        PadState s;
        controller = d1_xrin_get(&s) ? BY_VR : BY_PAD;
        if (last < 0) last = controller == BY_VR ? BY_VR : BY_KEYS;
    }
    if (g_debug || g_set.prompts == 1 || (g_set.prompts == 0 && last == BY_KEYS)) return d1_mouse_controller_layout_active && d1_mouse_controller_layout_active() ? BY_PAD : BY_KEYS;
    return controller == BY_VR && g_set.vr_icons == D1_VR_ICONS_GAME ? BY_PAD : controller;
}

// a key's name, short enough for a prompt; "" when unbound (or not plain ASCII)
static void key_label(u16 sc, char* out, size_t n) {
    switch (sc) {
    case 224: case 228: snprintf(out, n, "Ctrl"); return;
    case 225: case 229: snprintf(out, n, "Shift"); return;
    case 226: case 230: snprintf(out, n, "Alt"); return;
    case 57: snprintf(out, n, "Caps"); return;
    case D1_BIND_LMB: snprintf(out, n, "LMB"); return;
    case D1_BIND_RMB: snprintf(out, n, "RMB"); return;
    case D1_BIND_MMB: snprintf(out, n, "MMB"); return;
    case D1_BIND_MB4: snprintf(out, n, "M4"); return;
    case D1_BIND_MB5: snprintf(out, n, "M5"); return;
    case D1_BIND_MWU: snprintf(out, n, "MWU"); return;
    case D1_BIND_MWD: snprintf(out, n, "MWD"); return;
    }
    // (d1_key_name has one static buffer, shared with the panel: the simple keys are named here)
    if (sc >= 4 && sc <= 29) { snprintf(out, n, "%c", 'A' + sc - 4); return; }
    if (sc >= 30 && sc <= 38) { snprintf(out, n, "%c", '1' + sc - 30); return; }
    if (sc >= 58 && sc <= 69) { snprintf(out, n, "F%d", sc - 57); return; }
    if (sc >= 89 && sc <= 97) { snprintf(out, n, "Num %d", sc - 88); return; }
    snprintf(out, n, "%s", sc ? d1_key_name(sc) : "");
}
static void action_label(int a, int second, char* out, size_t n) {
    u16 k0 = g_set.keys[a][0], k1 = g_set.keys[a][1];
    key_label(second ? (k1 ? k1 : k0) : (k0 ? k0 : k1), out, n);
}

// The name for button icon U+E000+ic; "" leaves the icon. lone: the text is this icon alone (L1 and R1: a menu's tab mark).
static void icon_label(u32 ic, int lone, char* out, size_t n) {
    out[0] = 0;
    if (g_debug) { snprintf(out, n, "%04X", 0xE000 + ic); return; }
    int menu = d1_mouse_menu();
    int tabs = lone && g_set.mouse && d1_mouse_ui_mode() == D1_UI_MODE_CURSOR;
    int in_veh = !menu && d1_mouse_in_vehicle && d1_mouse_in_vehicle();
    int in_sword = !menu && !in_veh && d1_mouse_in_sword && d1_mouse_in_sword();
    switch (ic) {
    case IC_CROSS:  // in menus a click selects (or Enter); in play the jump/exit-vehicle key
        if (menu && g_set.mouse) snprintf(out, n, "LMB");
        else action_label(in_veh ? D1_KEY_VEH_EXIT : A_JUMP, menu, out, n);
        break;
    case IC_CIRCLE:
        if (menu) snprintf(out, n, "Esc");
        else action_label(in_veh ? D1_KEY_VEH_HORN : A_CROUCH, 0, out, n);
        break;
    case IC_SQUARE:
        action_label(in_veh ? D1_KEY_VEH_EXIT : A_USE, 0, out, n);
        if (!out[0]) action_label(A_RELOAD, 0, out, n);
        break;
    case IC_TRIANGLE:
        // In menus with the mouse on, Triangle (Details, the results screen's Continue) is the right
        // button; in gameplay (Ghost Nav Mode GO TO ORBIT) it is Return to Orbit (O).
        if (menu && g_set.mouse) snprintf(out, n, "RMB");
        else action_label(A_ORBIT, 0, out, n);
        if (!out[0]) key_label(d1_spare_key(SPARE_TRIANGLE), out, n);
        break;
    case IC_R2: case IC_L2:
        if (menu) { key_label(d1_spare_key(ic == IC_R2 ? SPARE_R2 : SPARE_L2), out, n); break; }
        if (in_veh) {
            int veh_ctx = d1_mouse_vehicle_ctx ? d1_mouse_vehicle_ctx() : 0;
            int act = (ic == IC_L2) ? D1_KEY_VEH_BOOST
                                    : ((veh_ctx & D1_VEH_CTX_ARMED) ? D1_KEY_VEH_FIRE : D1_KEY_VEH_BRAKE);
            action_label(act, 0, out, n);
            break;
        }
        if (in_sword) {
            action_label(ic == IC_R2 ? D1_KEY_SWORD_HEAVY : D1_KEY_SWORD_BLOCK, 0, out, n);
            break;
        }
        action_label(ic == IC_R2 ? A_FIRE : A_AIM, 0, out, n);
        if (!out[0] && g_set.mouse) snprintf(out, n, ic == IC_R2 ? "LMB" : "RMB");
        break;
    // With the mouse on, menus change tabs with Left/Right, not with the grenade and melee keys (input.c).
    case IC_L1:
        action_label(tabs ? A_LEFT : in_veh ? D1_KEY_VEH_DODGE_L : A_GRENADE, 0, out, n);
        break;
    case IC_R1:
        action_label(tabs ? A_RIGHT : in_veh ? D1_KEY_VEH_DODGE_R : (in_sword ? D1_KEY_SWORD_LIGHT : A_MELEE), 0, out, n);
        break;
    case IC_OPTIONS: action_label(A_MENU, 0, out, n); break;
    case IC_RSTICK: if (g_set.mouse) snprintf(out, n, "Mouse"); break;
    case IC_LSTICK: {
        char k[4][LABEL];
        static const int a[4] = {A_FWD, A_LEFT, A_BACK, A_RIGHT};
        int single = 1;
        for (int i = 0; i < 4; i++) { action_label(a[i], 0, k[i], LABEL); single &= strlen(k[i]) == 1; }
        if (single) snprintf(out, n, "%s%s%s%s", k[0], k[1], k[2], k[3]);
        else if (!strcmp(k[0], "Up")) snprintf(out, n, "Arrows");
        break;
    }
    }
}

// The same for the headset's controllers: '\1' and the picture's name (d1vrart.h).
static void vr_label(u32 ic, char* out, size_t n) {
    static const u32 pad[64] = {
        [IC_CROSS] = D1VP_CROSS, [IC_CIRCLE] = D1VP_CIRCLE, [IC_SQUARE] = D1VP_SQUARE, [IC_TRIANGLE] = D1VP_TRIANGLE,
        [IC_TOUCHPAD2] = D1VP_TOUCHPAD, [IC_TOUCHPAD] = D1VP_TOUCHPAD, [IC_R2] = D1VP_R2, [IC_L2] = D1VP_L2, [IC_L1] = D1VP_L1, [IC_R1] = D1VP_R1,
        [IC_RSTICK] = D1_XRIN_RSTICK, [IC_R3] = D1VP_R3, [IC_LSTICK] = D1_XRIN_LSTICK, [IC_L3] = D1VP_L3, [IC_UP] = D1VP_UP, [IC_RIGHT] = D1VP_RIGHT,
        [IC_DOWN] = D1VP_DOWN, [IC_LEFT] = D1VP_LEFT, [IC_OPTIONS] = D1VP_OPTIONS, [IC_OPTIONS2] = D1VP_OPTIONS,
        [IC_DPAD] = D1VP_UP | D1VP_RIGHT | D1VP_DOWN | D1VP_LEFT, [IC_UP_DOWN] = D1VP_UP | D1VP_DOWN};
    char name[D1_XRIN_NAME];
    out[0] = 0;
    // (the page with the pad's drawing is a menu, but tells what the buttons do on foot)
    int page = d1_mouse_controller_layout_active && d1_mouse_controller_layout_active() ? D1_XRIN_ON_FOOT : 0;
    if (ic < 64 && pad[ic] && d1_xrin_shows(pad[ic], g_set.vr_icons | page, name)) snprintf(out, n, "\1%s", name);
}
static int is_vr(const char* l) { return l[0] == 1; }
static void label_by(int by, u32 ic, int lone, char* out, size_t n) {
    if (by == BY_VR) vr_label(ic, out, n);
    else icon_label(ic, lone, out, n);
}

// ---- pictures ----
#define PIC_CHAR 0xEC00   // the character that stands for picture 0
#define PIC_GLYPH 0xF800  // and its glyph number (past any glyph of the game's fonts)
#define MAX_PIC 256
#define MAX_BMP 1024
static char g_pic[MAX_PIC][LABEL];  // what each picture shows; 0 is nothing at all, for the discs behind buttons
static atomic_int g_npic = 1;
static pthread_mutex_t g_pic_m = PTHREAD_MUTEX_INITIALIZER;

static int is_mouse(const char* l) { return !strcmp(l, "LMB") || !strcmp(l, "RMB") || !strcmp(l, "Mouse"); }
// the picture for a label, or -1 (no font to draw a key with, or too many)
static int pic_of(const char* label) {
    if (!is_mouse(label) && !is_vr(label) && !g_font) return -1;
    int n = atomic_load(&g_npic);
    for (int i = 1; i < n; i++) if (!strcmp(g_pic[i], label)) return i;
    pthread_mutex_lock(&g_pic_m);
    n = atomic_load(&g_npic);
    int i = 1;
    while (i < n && strcmp(g_pic[i], label)) i++;
    if (i == n) {
        if (n == MAX_PIC) i = -1;
        else { snprintf(g_pic[n], LABEL, "%s", label); atomic_store(&g_npic, n + 1); }
    }
    pthread_mutex_unlock(&g_pic_m);
    return i;
}

// FreeType's FT_BitmapGlyphRec, as the game's version has it
typedef struct {
    u64 library, clazz;
    u32 format, pad0;
    s64 advance_x, advance_y;  // 16.16 pixels
    s32 left, top;
    s32 rows, width, pitch, pad1;
    u8* buffer;
    s16 num_grays;
    u8 pixel_mode, palette_mode;
    u32 pad2;
    u64 palette;
} BitmapGlyph;
_Static_assert(offsetof(BitmapGlyph, left) == 0x28 && offsetof(BitmapGlyph, buffer) == 0x40 && offsetof(BitmapGlyph, pixel_mode) == 0x4A, "FreeType's layout");

static float rbox(float x, float y, float hw, float hh, float r) {  // signed distance to a rounded box at 0,0
    float dx = fabsf(x) - hw + r, dy = fabsf(y) - hh + r;
    float ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0, in = dx > dy ? dx : dy;
    return sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}
static float cover(float d) { return d <= -0.5f ? 1 : d >= 0.5f ? 0 : 0.5f - d; }

// A mouse W by H around 0,0: its outline, and the button to press filled
static float mouse_cover(const char* l, float px, float py, float W, float H, float* body) {
    float t = H * 0.08f, hw = W / 2, hh = H / 2, split = -hh + H * 0.42f;
    if (t < 1.2f) t = 1.2f;
    float d = rbox(px, py, hw, hh, hw * 0.95f), in = cover(d), a = cover(fabsf(d + t / 2) - t / 2), b = 0, c;
    if (body) *body = in;
    if (l[0] == 'M') {
        c = cover(rbox(px, py - (split - H * 0.10f), t * 0.9f, H * 0.12f, t * 0.9f));
    } else {
        b = cover(fabsf(py - split) - t / 2);
        c = cover(fabsf(px) - t / 2) * cover(py - split);
        float f = cover(l[0] == 'L' ? px : -px) * cover(py - split);
        if (f > b) b = f;
    }
    if (c > b) b = c;
    b *= in;
    return a > b ? a : b;
}

// Draws picture `pic` for text of `size` pixels. In one colour, as all text here: a key is a solid
// cap with its name cut out, the mouse an outline with the button to press filled. A headset's controller's
// button is as high as the game's own icons, and no wider than its touchpad.
static BitmapGlyph* pic_draw(int pic, int size) {
    BitmapGlyph* g = calloc(1, sizeof *g);
    if (!g) return NULL;
    g->format = 0x62697473;  // 'bits'
    g->num_grays = 256;
    g->pixel_mode = 2;  // 8-bit coverage
    if (!pic || size < 4) return g;
    const char* l = g_pic[pic];
    float S = (float)size, H = roundf(S * 0.94f), W, em = 0;
    int mouse = is_mouse(l), vr = is_vr(l);
    if (mouse) W = roundf(S * 0.68f);
    else if (vr) {
        H = S;
        W = (float)d1_vrart_width(l + 1, size);
    } else {
        em = S * (strlen(l) > 1 ? 0.62f : 0.74f);
        W = roundf(d1_ui_label_width(l, em) + S * 0.44f);
        if (W < H) W = H;
    }
    int w = (int)W, h = (int)H;
    g->buffer = calloc((size_t)w * h, 1);
    if (!g->buffer) return g;
    if (vr) d1_vrart_text(l + 1, w, h, g->buffer);
    else if (mouse) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) g->buffer[y * w + x] = (u8)(mouse_cover(l, x + 0.5f - W / 2, y + 0.5f - H / 2, W, H, NULL) * 255 + 0.5f);
    } else {
        u8* text = calloc((size_t)w * h, 1);
        if (text) d1_ui_label_draw(l, em, (W - d1_ui_label_width(l, em)) / 2, H / 2 + em * 0.36f, text, w, h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float a = cover(rbox(x + 0.5f - W / 2, y + 0.5f - H / 2, W / 2, H / 2, S * 0.17f));
                g->buffer[y * w + x] = (u8)(a * (255 - (text ? text[y * w + x] : 0)) + 0.5f);
            }
        free(text);
    }
    g->rows = h; g->width = g->pitch = w;
    int side = (int)(S * (vr ? 0.06f : 0.07f) + 0.5f);
    g->left = side;
    g->top = (int)roundf(S * 0.36f + H / 2);  // centred on the capitals
    g->advance_x = (s64)(w + 2 * side) << 16;
    return g;
}
// Kept for good: the game's glyph worker reads a bitmap some frames after it was looked up.
static BitmapGlyph* pic_glyph(int pic, int size) {
    static struct { int pic, size; BitmapGlyph* g; } c[MAX_BMP];
    static int n;
    pthread_mutex_lock(&g_pic_m);
    BitmapGlyph* g = NULL;
    for (int i = 0; i < n && !g; i++) if (c[i].pic == pic && c[i].size == size) g = c[i].g;
    if (!g && n < MAX_BMP && pic < atomic_load(&g_npic) && (g = pic_draw(pic, size))) { c[n].pic = pic; c[n].size = size; c[n++].g = g; }
    pthread_mutex_unlock(&g_pic_m);
    return g;
}

// The icon a part is (its code less U+E000), or -1.
static int icon_of(const Part* p) {
    if ((p->flags & 3) || p->chars != 1 || !p->bytes || !p->text) return -1;
    const u8* t = (const u8*)p + 8 + p->text;
    u32 c;
    if (!(p->flags & 4)) c = t[0] | t[1] << 8;
    else if (t[0] < 0x80) c = t[0];
    else if ((t[0] & 0xE0) == 0xC0) c = (t[0] & 0x1Fu) << 6 | (t[1] & 0x3F);
    else if ((t[0] & 0xF0) == 0xE0) c = (t[0] & 0xFu) << 12 | (t[1] & 0x3Fu) << 6 | (t[2] & 0x3F);
    else return -1;
    c = (c + p->shift) & 0xFFFF;
    return c >= 0xE000 && c < 0xE040 ? (int)(c - 0xE000) : -1;
}
static int disc_goes(int by, int disc) {  // every button drawn on it has something to show instead
    for (u32 i = disc == IC_DISC ? IC_CROSS : IC_TOUCHPAD; i <= (disc == IC_DISC ? IC_TRIANGLE : IC_TOUCHPAD); i++) {
        char l[LABEL - 2];
        label_by(by, i, 0, l, sizeof l);
        if (!l[0]) return 0;
    }
    return 1;
}
static int is_disc(int ic) { return ic == IC_DISC || ic == IC_DISC_TOUCHPAD; }  // the coloured disc drawn behind a button

static void note_unmapped(int ic) {
    static u64 told;
    if (is_disc(ic) || told >> ic & 1) return;
    told |= 1ull << ic;
    d1_log("[prompts] button icon U+%04X has nothing to show in its place: left as the game's", 0xE000 + ic);
}

// The record to show for rec: itself, or our copy with names for its icons.
static u64 swap(u64 rec) {
    int by = rec ? shown_by() : BY_PAD;
    if (by == BY_PAD) return rec;
    const Rec* r = (const Rec*)rec;
    u32 n = r->count;
    if (!n || n > MAX_PARTS || !r->parts) return rec;
    const Part* p = (const Part*)(rec + r->parts);
    u32 i = 0;
    while (i < n && icon_of(&p[i]) < 0) i++;
    if (i == n) return rec;  // no icons: nearly every string

    // built here first (offsets as addresses), then written to a ring entry unless that one is the same already
    struct { Part p[MAX_PARTS]; char label[MAX_PARTS][LABEL]; } b;
    u32 out = 0;
    int named = 0;
    for (i = 0; i < n; i++) {
        int ic = icon_of(&p[i]);
        char name[LABEL - 2] = "";
        if (ic >= 0) {
            if (is_disc(ic) && !g_debug && i + 1 < n) {  // goes with its button's icon
                int nx = icon_of(&p[i + 1]);
                char nn[LABEL - 2] = "";
                if (nx >= 0 && !is_disc(nx)) label_by(by, (u32)nx, 0, nn, sizeof nn);
                if (nn[0]) continue;
            } else label_by(by, (u32)ic, n == 1, name, sizeof name);
            if (!name[0]) note_unmapped(ic);
        }
        Part* q = &b.p[out];
        memset(b.label[out], 0, LABEL);
        *q = p[i];
        if (name[0]) {
            // as text without a font of ours. L1 and R1 alone are the marks beside the menus' tabs, one
            // icon wide: no brackets there
            int bare = n == 1 && (ic == IC_L1 || ic == IC_R1) && !g_debug, pic = g_pics && !g_debug ? pic_of(name) : -1, l;
            q->fmt = 0;  // the default look (the icon's own is for the symbol font's size and colour)
            if (pic > 0) {
                u32 c = PIC_CHAR + (u32)pic;
                l = snprintf(b.label[out], LABEL, "%c%c%c", 0xE0 | c >> 12, 0x80 | (c >> 6 & 0x3F), 0x80 | (c & 0x3F));
                q->chars = 1;
            } else q->chars = (u16)(l = snprintf(b.label[out], LABEL, bare ? "%s" : "[%s]", name + is_vr(name)));
            q->bytes = (u16)l;
            q->shift = 0;
            q->flags |= 4;
            named++;
        } else {
            q->fmt = p[i].fmt ? (s64)&p[i] + p[i].fmt : 0;
            q->text = p[i].text ? (s64)&p[i] + 8 + p[i].text : 0;
        }
        out++;
    }
    if (!named) return rec;

    pthread_mutex_lock(&g_lock);
    u32 h = (u32)((rec * 0x9E3779B97F4A7C15ull) >> 52);
    Copy* c = g_seen[h].rec == rec ? &g_copy[g_seen[h].at] : NULL;
    for (int again = c == NULL; ; again = 1) {
        if (again) { g_seen[h].rec = rec; g_seen[h].at = g_next; c = &g_copy[g_next]; g_next = (g_next + 1) % NCOPY; }
        // offsets for this place
        static Part t[MAX_PARTS];
        for (i = 0; i < out; i++) {
            t[i] = b.p[i];
            if (t[i].fmt) t[i].fmt -= (s64)&c->p[i];
            if (b.label[i][0]) t[i].text = (s64)c->label[i];
            if (t[i].text) t[i].text -= (s64)&c->p[i] + 8;
        }
        if (!again) {
            if (c->r.count == out && !memcmp(c->p, t, out * sizeof *t) && !memcmp(c->label, b.label, out * LABEL)) break;
            continue;  // changed (or reused since): a fresh entry, as another thread may be reading this one
        }
        c->r.parts = (s64)((u64)c->p - (u64)c);
        c->r.count = out;
        memcpy(c->p, t, out * sizeof *t);
        memcpy(c->label, b.label, out * LABEL);
        break;
    }
    pthread_mutex_unlock(&g_lock);
    return (u64)c;
}

static void on_rax(u64* r, float* x) { (void)x; r[15] = swap(r[15]); }
static void on_r12(u64* r, float* x) { (void)x; r[4] = swap(r[4]); }

// ---- glyphs ----
// The picture for an icon that isn't from a swapped string; 0 is the blank one, -1 leaves the icon.
static int loose_icon(u32 ch, const char* where) {
    if (ch < 0xE000 || ch >= 0xE040 || g_debug) return -1;
    int ic = (int)(ch - 0xE000), by = shown_by();
    if (by == BY_PAD) return -1;
    if (is_disc(ic)) return disc_goes(by, ic) ? 0 : -1;
    char name[LABEL - 2];
    label_by(by, (u32)ic, 0, name, sizeof name);
    if (!name[0]) { note_unmapped(ic); return -1; }
    static atomic_ullong told;
    if (!(atomic_fetch_or(&told, 1ull << ic) >> ic & 1)) d1_log("[prompts] button icon U+%04X in %s: shown as %s", ch, where, name + is_vr(name));
    return pic_of(name);
}

static atomic_ullong g_drawn[4];  // symbols U+E000 to U+E0FF drawn as text so far
// With a frame capture: which button icons are text. One on screen that isn't listed is a texture.
void d1_prompts_report(void) {
    char s[1400] = "";
    size_t n = 0;
    for (u32 i = 0; i < 256; i++)
        if (atomic_load(&g_drawn[i / 64]) >> (i % 64) & 1) n += (size_t)snprintf(s + n, sizeof s - n, " %04X", 0xE000 + i);
    d1_log("[prompts] symbols drawn as text so far:%s", n ? s : " none");
}

static __thread int t_char, t_glyph, t_size;  // the picture being looked up on this thread, plus 1

// 0x8D75FF: edx = the character, about to be looked up in the text's fonts
static void on_char(u64* r, float* x) {
    (void)x;
    u32 ch = (u32)r[13] & 0xFFFF;
    if (ch >= 0xE000 && ch < 0xE100) atomic_fetch_or(&g_drawn[(ch & 0xFF) / 64], 1ull << (ch & 63));
    int pic = ch >= PIC_CHAR && ch < PIC_CHAR + MAX_PIC ? (int)(ch - PIC_CHAR) : loose_icon(ch, "text built by the game's code");
    t_char = pic + 1;
    if (pic >= 0) r[13] = 'M';  // any letter: gives the text's own font, for the line's height
}
// 0x8D7617: found; [rbp-0x3C] = its glyph number
static void on_char_found(u64* r, float* x) {
    (void)x;
    if (t_char) *(u32*)(r[11] - 0x3C) = PIC_GLYPH + (u32)t_char - 1;
    t_char = 0;
}
// 0x8D7920: rsi = {u16 font, u16 size}, edx = glyph number
static void on_glyph(u64* r, float* x) {
    (void)x;
    u32 g = (u32)r[13];
    t_glyph = 0;
    if (g < PIC_GLYPH || g >= PIC_GLYPH + MAX_PIC) return;
    t_glyph = (int)(g - PIC_GLYPH) + 1;
    t_size = ((const u16*)r[10])[1];
    r[13] = 0;  // a glyph every font has: what the cache counts and the game releases later
}
// 0x8D7983: al = looked up, [rbp-0x38] = the FT_Glyph
static void on_glyph_found(u64* r, float* x) {
    (void)x;
    if (t_glyph && (r[15] & 0xFF)) {
        BitmapGlyph* g = pic_glyph(t_glyph - 1, t_size);
        if (g) *(u64*)(r[11] - 0x38) = (u64)g;
    }
    t_glyph = 0;
}

// a finished list of runs: `head` is its {first, ...}
static void fix_runs(u64 head) {
    if (!head) return;
    int left = 256;
    for (u64 l = *(u64*)head; l && l != head && left--; l = *(u64*)l) {
        u64 run = l - 0x48;
        u16* t = *(u16**)(run + 0x38);
        u32 n = *(u32*)(run + 0x40);
        if (!t || n > 1024) continue;
        for (u32 i = 0; i < n && t[i]; i++) {
            // World/Ghost text prompts built in code (0xA66A52 / 0x9B6D58) also expose Square
            // (Interact) and Triangle (Go to Orbit) visibility even when not drawn as textures.
            if (t[i] == 0xE002u)
                atomic_store_explicit(&g_square_prompt_ms, prompts_ms(), memory_order_relaxed);
            else if (t[i] == 0xE003u)
                atomic_store_explicit(&g_orbit_prompt_ms, prompts_ms(), memory_order_relaxed);
            int pic = loose_icon(t[i], "a prompt in the world");
            if (pic < 0) continue;
            t[i] = (u16)(PIC_CHAR + pic);
            if (!pic) continue;
            *(u32*)(run + 0x18) = 1;
            for (int k = 0; k < 4; k++) ((float*)(run + 0x1C))[k] = 1.0f;
        }
    }
}
static void on_runs_a(u64* r, float* x) { (void)x; fix_runs(*(u64*)(r[11] - 0x50)); }
static void on_runs_b(u64* r, float* x) { (void)x; fix_runs(*(u64*)(r[11] - 0x858)); }

// ---- button textures (draw.c) ----
// The prompts one can hold (the Ghost's menu, "Approach") draw the button as a texture: a grey disc
// with the shape on it in the button's colour. Which button an RGBA8 picture of n*n shows: IC_CROSS
// to IC_TRIANGLE, or -1. Told by its shape and colour: an outline in the middle, with nothing coloured
// around it (a grey disc or empty).
// Square and triangle have two more pictures, the shape cut out of a white disc (PRESSED) and of a grey one (OFF: it does
// nothing now); and Nav Mode shows the d-pad, white, with the ways that count filled.
enum { TEX_PRESSED = 0x40, TEX_OFF = 0x80, TEX_ICON = 0x3F };
static int spread(const u8* p) {  // how coloured a pixel is
    int hi = p[0] > p[1] ? p[0] : p[1], lo = p[0] < p[1] ? p[0] : p[1];
    return (p[2] > hi ? p[2] : hi) - (p[2] < lo ? p[2] : lo);
}
// Where a colour is on the colour circle, in degrees (red 0, green 120, blue 240), or -1 for a pale or grey one
static int hue_of(int r, int g, int b) {
    int hi = r > g ? r : g, lo = r < g ? r : g;
    if (b > hi) hi = b;
    if (b < lo) lo = b;
    int d = hi - lo;
    if (d * 3 < hi) return -1;
    int h = hi == r ? 60 * (g - b) / d : hi == g ? 120 + 60 * (b - r) / d : 240 + 60 * (r - g) / d;
    return h < 0 ? h + 360 : h;
}
// Each picture is logged once, up to a point: the game loads the same ones again and again (one thread at a time gets here).
static int first_time(u64 it) {
    static u64 said[64];
    static int n;
    for (int i = 0; i < n; i++) if (said[i] == it) return 0;
    if (n == 64) return 0;
    said[n++] = it;
    return 1;
}
// A disc of one grey, opaque but for what is cut out of it: TEX_PRESSED or TEX_OFF, and `hole` says where it is cut; or 0.
static int cut_disc(const u8* p, int n, u8* hole) {
    const u8* mid = p + (n / 2 * n + n / 2) * 4;
    int grey = mid[0], kind = grey >= 230 ? TEX_PRESSED : grey >= 48 && grey <= 104 ? TEX_OFF : 0;
    if (!kind || mid[3] < 250 || p[3] > 8) return 0;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const u8* q = p + (y * n + x) * 4;
            float r = hypotf((float)x + 0.5f - (float)n / 2, (float)y + 0.5f - (float)n / 2), edge = (float)n / 2 - r;
            hole[y * n + x] = edge > 1.5f && q[3] < 128;
            if (edge < -1.5f && q[3] > 32) return 0;
            if (edge > 1.5f && edge < (float)n * 0.05f && q[3] < 200) return 0;  // the rim is whole
            if (q[3] > 200 && (abs(q[0] - grey) > 12 || spread(q) > 12)) return 0;
        }
    return kind;
}
// The d-pad's four arms, each pointed towards the middle: outlined, or filled
static int dpad_of(const u8* p, int n) {
    int sum[4][2] = {{0}}, num[4][2] = {{0}};  // the outline and the inside of each: up, right, down, left
    float u = (float)n / 63;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const u8* q = p + (y * n + x) * 4;
            float X = (float)x + 0.5f - (float)n / 2, Y = (float)y + 0.5f - (float)n / 2;
            int arm = fabsf(X) > fabsf(Y) ? (X > 0 ? 1 : 3) : Y > 0 ? 2 : 0;
            float out = arm & 1 ? fabsf(X) : fabsf(Y), across = arm & 1 ? fabsf(Y) : fabsf(X);
            float in = fminf(fminf(10.5f * u - across, (float)n / 2 - out), (out - 3.5f * u - across) * 0.7071f);  // how deep in the arm
            if (q[3] > 32 && spread(q) > 12) return -1;
            if (in < -1.5f && q[3] > 32) return -1;
            if (in > 0.8f && in < 2.2f * u) { sum[arm][0] += q[3]; num[arm][0]++; }
            if (in > 4.5f * u) { sum[arm][1] += q[3]; num[arm][1]++; }
        }
    int filled = 0;
    for (int a = 0; a < 4; a++) {
        if (!num[a][0] || !num[a][1]) return -1;
        int line = sum[a][0] / num[a][0], inside = sum[a][1] / num[a][1];
        if (line < 48 || (inside > 16 && inside < 240)) return -1;
        filled |= (inside >= 240) << a;
    }
    return filled == 0 ? IC_DPAD : filled == 5 ? IC_UP_DOWN : filled == 1 ? IC_UP : filled == 2 ? IC_RIGHT : filled == 4 ? IC_DOWN : filled == 8 ? IC_LEFT : -1;
}
int d1_prompts_classify(const u8* p, int n) {
    // the game's are 42 and 63 wide. Its icons of items and subclasses are 96, and an Arc blade across a lightning is a blue cross too
    if (n < 30 || n > 64) return -1;
    static u8 hole[64 * 64];  // (one thread at a time gets here)
    int cut = cut_disc(p, n, hole);
    if (!cut && !p[3] && !p[(n / 2 * n + n / 2) * 4 + 3]) {
        int way = dpad_of(p, n);
        if (way >= 0 && first_time((u64)n << 8 | (u64)way)) d1_log("[prompts] button texture %dx%d: d-pad (%02X)", n, n, way);
        if (way >= 0) return way;
    }
    int x0 = n, y0 = n, x1 = -1, y1 = -1, in = 0, sum[3] = {0};
#define SHAPE(X, Y) (cut ? hole[(Y) * n + (X)] : p[((Y) * n + (X)) * 4 + 3] > 128 && spread(p + ((Y) * n + (X)) * 4) > 50)
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            if (SHAPE(x, y)) {
                in++;
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
                for (int c = 0; c < 3; c++) sum[c] += p[(y * n + x) * 4 + c];
            }
        }
    int w = x1 - x0 + 1, h = y1 - y0 + 1;
    if (!in || w < n / 4 || h < n / 4 || w > n * 7 / 8 || h > n * 7 / 8 || abs(w - h) > n / 6) return -1;
    if (abs(x0 + x1 + 1 - n) > n / 5 || abs(y0 + y1 + 1 - n) > n / 4) return -1;  // not in the middle
    if (in < w * h / 8 || in > w * h * 7 / 10) return -1;
    if (p[3] > 64 || p[(n - 1) * 4 + 3] > 64) return -1;  // the disc leaves the corners empty
    int R = sum[0] / in, G = sum[1] / in, B = sum[2] / in, hue = hue_of(R, G, B);
    // each button has its own part of the colour circle (degrees, from..to), pale colours have none. In the
    // game the square is near 340 and the triangle near 185; the pad's own are 0, 300, 210 and 155.
    static const s16 hues[4][2] = {{198, 240}, {325, 372}, {285, 358}, {140, 200}};
    // and it has that button's outline: how far, on average, the coloured pixels are from the
    // outline drawn in their box, and that outline from them
    static const float line[4][8] = {{0, 0, 1, 1, 1, 0, 0, 1}, {0}, {0, 0, 1, 0, 1, 1, 0, 1}, {0.5f, 0, 1, 1, 0, 1, 0.5f, 0}};
    static const int steps = 64;
    int best = -1;
    float best_d = 0.0075f, near_d = 9;  // of the box's size, squared
    for (int k = IC_CROSS; k <= IC_TRIANGLE; k++) {
        const s16* own = hues[k - IC_CROSS];
        if (!cut && (hue < 0 || !((hue >= own[0] && hue <= own[1]) || hue + 360 <= own[1]))) continue;
        float at[64][2];
        for (int i = 0; i < steps; i++) {
            float t = (float)i / (float)steps;
            const float* l = line[k - IC_CROSS];
            if (k == IC_CIRCLE) { at[i][0] = 0.5f + 0.5f * cosf(t * 6.2832f); at[i][1] = 0.5f + 0.5f * sinf(t * 6.2832f); }
            else if (k == IC_CROSS) {  // two lines
                const float* e = l + (i & 1) * 4;
                at[i][0] = e[0] + (e[2] - e[0]) * t; at[i][1] = e[1] + (e[3] - e[1]) * t;
            } else {  // a closed line through the points
                int c = k == IC_SQUARE ? 4 : 3, j = (int)(t * (float)c), m = (j + 1) % c;
                float f = t * (float)c - (float)j;
                at[i][0] = l[j * 2] + (l[m * 2] - l[j * 2]) * f; at[i][1] = l[j * 2 + 1] + (l[m * 2 + 1] - l[j * 2 + 1]) * f;
            }
            at[i][0] = (float)x0 + (0.05f + at[i][0] * 0.9f) * (float)w;  // (the line's middle is a little inside the box)
            at[i][1] = (float)y0 + (0.05f + at[i][1] * 0.9f) * (float)h;
        }
        float near_px[64], sum_px = 0, sum_line = 0;
        for (int i = 0; i < steps; i++) near_px[i] = 1e9f;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                if (!SHAPE(x, y)) continue;
                float m = 1e9f;
                for (int i = 0; i < steps; i++) {
                    float dx = (float)x + 0.5f - at[i][0], dy = (float)y + 0.5f - at[i][1], d = dx * dx + dy * dy;
                    if (d < m) m = d;
                    if (d < near_px[i]) near_px[i] = d;
                }
                sum_px += m;
            }
        for (int i = 0; i < steps; i++) sum_line += near_px[i];
        float d = (sum_px / (float)in + sum_line / (float)steps) / (float)(w * h);
        if (d < near_d) near_d = d;
        if (d < best_d) { best_d = d; best = k; }
    }
#undef SHAPE
    if (cut) best = best < IC_SQUARE ? -1 : best | cut;  // no colour to tell by: a ring and a cross are markers of all kinds
    if (!first_time((u64)in << 32 | (u32)n << 24 | (u32)R << 16 | (u32)G << 8 | (u32)B)) return best;
    static const char* const names[] = {"cross", "circle", "square", "triangle"};
    if (best >= 0) d1_log("[prompts] button texture %dx%d: %s%s, colour %d %d %d", n, n, names[best & TEX_ICON], cut == TEX_PRESSED ? ", pressed" : cut ? ", off" : "", R, G, B);
    else if (near_d < 9)
        d1_log("[prompts] no button: %dx%d picture, colour %d %d %d, shape %dx%d at %d,%d, %d pixels, off by %.4f", n, n, R, G, B, w, h, x0, y0, in, near_d);
    else
        d1_log("[prompts] no button, by its colour: %dx%d picture, colour %d %d %d, shape %dx%d at %d,%d, %d pixels", n, n, R, G, B, w, h, x0, y0, in);
    return best;
}
// The picture to show for that button now, or -1 for the game's own.
// Always records live hold-prompt visibility (for Interact vs Reload & Return to Orbit) even under gamepad.
// The pressed and the dim pictures and the d-pad stay the game's with a keyboard, and don't count as a prompt.
int d1_prompts_button(int button) {
    if (button == IC_SQUARE)
        atomic_store_explicit(&g_square_prompt_ms, prompts_ms(), memory_order_relaxed);
    else if (button == IC_TRIANGLE)
        atomic_store_explicit(&g_orbit_prompt_ms, prompts_ms(), memory_order_relaxed);
    if (!g_on || g_debug || button < 0) return -1;
    int by = shown_by();
    if (by == BY_PAD || (by == BY_KEYS && button > IC_TRIANGLE)) return -1;
    char name[LABEL - 2];
    label_by(by, (u32)button & TEX_ICON, 0, name, sizeof name);
    if (!name[0]) { if (button <= IC_OPTIONS2) note_unmapped(button); return -1; }
    int pic = pic_of(name);
    return pic > 0 ? pic + (button >> 6) * MAX_PIC : pic;
}
// Draws it, n*n RGBA: a light key with a dark name, a mouse, or a controller's button, as large as the disc was
void d1_prompts_button_draw(int pic, u8* out, int n) {
    const char* l = g_pic[pic % MAX_PIC];
    if (is_vr(l)) { d1_vrart_button(l + 1, n, pic / MAX_PIC, out); return; }
    float N = (float)n, W, H, em = 0;
    int mouse = is_mouse(l);
    u8* text = calloc((size_t)n * n, 1);
    if (mouse) { H = N * 0.86f; W = H * 0.72f; }
    else {
        int one = strlen(l) == 1;
        em = N * (one ? 0.62f : 0.46f);
        float w = d1_ui_label_width(l, em), most = N * 0.86f;
        if (w > most) { em *= most / w; w = most; }
        H = N * (one ? 0.80f : 0.66f);
        W = w + N * 0.14f;
        if (W < N * 0.80f) W = N * 0.80f;
        if (text) d1_ui_label_draw(l, em, (N - w) / 2, N / 2 + em * 0.36f, text, n, n);
    }
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float px = x + 0.5f - N / 2, py = y + 0.5f - N / 2, a, v;
            if (mouse) {
                float body, m = mouse_cover(l, px, py, W, H, &body);
                a = body * (m > 0.8f ? 1 : 0.8f + m * 0.2f);
                v = 48 + m * 190;
            } else {
                a = cover(rbox(px, py, W / 2, H / 2, N * 0.13f));
                v = 236 - (text ? text[y * n + x] : 0) / 255.0f * 200;
            }
            u8* q = out + (y * n + x) * 4;
            q[0] = q[1] = q[2] = (u8)v;
            q[3] = (u8)(a * 255 + 0.5f);
        }
    free(text);
}

int d1_prompts_available(void) { return g_on; }

void d1_prompts_install(void) {
    const char* e = getenv("D1_PROMPTS_DEBUG");
    g_debug = e && *e == '1';
    g_vr_always = e && !strcmp(e, "vr");
    if (!d1_module_by_addr(0x400000 + 0x8D5212)) return;
    g_copy = calloc(NCOPY, sizeof *g_copy);
    if (!g_copy) return;
    // pop rbx; ret; padding   (every way out of the first lookup)
    static const u8 a[] = {0x5B, 0xC3, 0x66, 0x66, 0x66};
    // mov rax, r12; add rsp, 8   (every way out of the second)
    static const u8 b[] = {0x4C, 0x89, 0xE0, 0x48, 0x83, 0xC4, 0x08};
    int ok = d1_detour(0x8D5212, a, sizeof a, on_rax), ok2 = d1_detour(0x8D5359, b, sizeof b, on_r12);
    g_on = ok && ok2;
    static const u8 c1[] = {0x48, 0x8D, 0x4D, 0xC2, 0x4C, 0x8D, 0x45, 0xC4};                    // lea rcx, [rbp-0x3E]; lea r8, [rbp-0x3C]
    static const u8 c2[] = {0x48, 0x89, 0x5D, 0x90, 0x4C, 0x8D, 0xBB, 0xD0, 0x10, 0x00, 0x00};  // mov [rbp-0x70], rbx; lea r15, [rbx+0x10D0]
    static const u8 g1[] = {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57};                                // push rbp; mov rbp, rsp; push r15
    static const u8 g2[] = {0x88, 0xC1, 0x30, 0xC0, 0x84, 0xC9};                                // mov cl, al; xor al, al; test cl, cl
    static const u8 ra[] = {0x4C, 0x8B, 0xBD, 0xE8, 0xFE, 0xFF, 0xFF};                          // mov r15, [rbp-0x118]
    static const u8 rb[] = {0x48, 0x8B, 0x83, 0xD0, 0x00, 0x00, 0x00};                          // mov rax, [rbx+0xD0]
    // from the last step to the first: a glyph number of ours is only made where its bitmap can be had
    if (g_on && d1_detour(0x8D7983, g2, sizeof g2, on_glyph_found) && d1_detour(0x8D7920, g1, sizeof g1, on_glyph) &&
        d1_detour(0x8D7617, c2, sizeof c2, on_char_found) && d1_detour(0x8D75FF, c1, sizeof c1, on_char)) {
        g_pics = 1;
        g_font = d1_ui_label_width("M", 16) > 0;  // (finds the font now, not during play)
        if (!d1_detour(0xA66A52, ra, sizeof ra, on_runs_a) || !d1_detour(0x9B6D58, rb, sizeof rb, on_runs_b))
            d1_log("[prompts] prompts in the world keep the controller's colours");
    }
    if (g_on) d1_log("[prompts] button prompts: %s (F10 > Controls)", g_debug ? "icon codes (D1_PROMPTS_DEBUG)" : g_vr_always ? "a headset's controllers (D1_PROMPTS_DEBUG)" :
                     g_set.prompts == 1 ? "keyboard and mouse" : g_set.prompts == 2 ? "controller" : "whichever was used last");
    else d1_log("[prompts] key names in prompts not available: the text lookups aren't what build 56578 has");
    if (g_on && !g_pics) d1_log("[prompts] key pictures not available: keys are shown as text");
}

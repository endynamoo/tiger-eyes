// SPDX-License-Identifier: GPL-2.0-or-later
// The buttons of a headset's controllers in the game's prompts (src/d1prompts.c, src/d1vrart.h), with the real layout
// (src/d1xrinput.c, src/d1vrpad.h) and made-up strings and textures: no headset and no game needed. Which button does what is
// tools/xr_input_test.c's.
//   vr_icons_test sheet.ppm     also writes a sheet with every picture at the sizes the game uses, to look at
#undef NDEBUG
#include <assert.h>
#include <time.h>
static long g_ms = 5000;  // the test's own clock
static int test_clock(clockid_t id, struct timespec* t) { (void)id; t->tv_sec = g_ms / 1000; t->tv_nsec = g_ms % 1000 * 1000000; return 0; }
#undef clock_gettime
#define clock_gettime test_clock
#include "../src/d1prompts.c"
#undef clock_gettime
#include <stdarg.h>

D1Settings g_set;
static char g_said[8192];
void d1_log(const char* fmt, ...) {
    size_t n = strlen(g_said);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_said + n, sizeof g_said - n, fmt, ap);
    va_end(ap);
}
static int menu_open, layout_screen, hands, hands_on_foot;  // (hands: the layout with the grips for the weapons, src/d1vrcarry.c)
int d1_vr_carry_layout(int on_foot) { return on_foot ? hands_on_foot : hands; }
int d1_mouse_menu(void) { return menu_open; }
D1MouseUiMode d1_mouse_ui_mode(void) { return menu_open ? D1_UI_MODE_CURSOR : D1_UI_MODE_NONE; }
int d1_mouse_vehicle_ctx(void) { return 0; }
int d1_mouse_in_vehicle(void) { return 0; }
int d1_mouse_in_sword(void) { return 0; }
int d1_mouse_controller_layout_active(void) { return layout_screen; }
const char* d1_key_name(u16 sc) { (void)sc; return ""; }
u16 d1_spare_key(int b) { (void)b; return 0; }
float d1_ui_label_width(const char* s, float em) { return (float)strlen(s) * em * 0.6f; }
void d1_ui_label_draw(const char* s, float em, float x, float y, u8* out, int w, int h) { (void)s; (void)em; (void)x; (void)y; (void)out; (void)w; (void)h; }

#ifndef OPENXR_H_
int main(void) {
    puts("vr_icons_test: SKIPPED, no OpenXR headers (openxr/openxr.h) for this build");
    return 0;
}
#else
static void env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

static const char* const k_names[] = {"A", "B", "X", "Y", "LT", "RT", "LG", "RG", "LS", "RS", "LS!", "RS!", "LS^", "LSv", "LS<", "LS>", "RS^", "RSv", "RS<", "RS>", "LS|", "LM",
    "RS_+X", "RS_+Y", "RS_+LS^", "RS_+LSv", "RS_+LS<", "RS_+LS>", "RS_+LS|", "RS_+LS", "LS_+A", "LS_+B", "LS_+RS^", "LS_+RS>",  // Touch
    "LA", "LB", "RA", "RB", "LP", "RP", "RM", "RS_+LA", "RS_+LB", "LS_+RA",                                                         // Index and others
    "A_", "LB_", "RS_", "LM_", "LG_+RT", "LM_+LT"};                                                                                 // for other layouts
enum { NAMES = sizeof k_names / sizeof *k_names };

// ---- the pictures ----
static void test_art(void) {
    static u8 a[NAMES][128 * 128], b[128 * 128 * 4];
    for (int h = 14; h <= 96; h += h < 32 ? 1 : 8) {
        for (int i = 0; i < NAMES; i++) {
            int w = d1_vrart_width(k_names[i], h), chord = strchr(k_names[i], '+') != NULL, most = 0;
            long sum = 0;
            // as wide as high, and a chord no wider than the game's touchpad (1.41 of the text's size, 56578's symbol font)
            assert(chord ? w > h && w <= (int)ceilf(1.42f * (float)h) : w == h);
            memset(a[i], 0, sizeof a[i]);
            d1_vrart_text(k_names[i], w, h, a[i]);
            for (int k = 0; k < w * h; k++) { sum += a[i][k]; if (a[i][k] > most) most = a[i][k]; }
            assert(most >= 230 && sum > 255L * w * h / 8 && sum < 255L * w * h * 3 / 4);
            // clear at the edges, not cut off: nowhere is a whole side of it solid
            for (int side = 0; side < 4; side++) {
                int full = 0, n = side < 2 ? w : h;
                for (int k = 0; k < n; k++) full += a[i][side == 0 ? k : side == 1 ? (h - 1) * w + k : side == 2 ? k * w : k * w + w - 1] > 200;
                if (full >= n * 9 / 10) printf("%s is cut off at %d\n", k_names[i], h);
                assert(full < n * 9 / 10);
            }
            // told apart from every other one at this size
            for (int j = 0; j < i; j++) {
                if (d1_vrart_width(k_names[j], h) != w) continue;
                int apart = 0;
                for (int k = 0; k < w * h; k++) apart += abs(a[i][k] - a[j][k]) > 100;
                if (apart < h * h / 50 + 2) printf("%s and %s look alike at %d: %d\n", k_names[i], k_names[j], h, apart);
                assert(apart >= h * h / 50 + 2);
            }
        }
    }
    assert(!d1_vrart_width("", 20) && !d1_vrart_width("Q", 20) && !d1_vrart_width("L", 20) && !d1_vrart_width("A+", 20) && !d1_vrart_width("+A", 20) && !d1_vrart_width("A+B+X", 20) &&
           !d1_vrart_width("A^", 20) && !d1_vrart_width("RS_X", 20));
    for (int i = 0; i < NAMES; i++)
        for (int n = 42; n <= 168; n *= 2)
            for (int state = 0; state < 3 && n <= 84; state++) {  // where the button's texture was
                d1_vrart_button(k_names[i], n, state, b);
                int light = 0, dark = 0;
                for (int k = 0; k < n * n; k++) {
                    const u8* q = b + k * 4;
                    assert(q[0] == q[1] && q[1] == q[2]);
                    light += q[3] > 200 && q[0] > 100;
                    dark += q[3] > 200 && q[0] < 60;
                }
                if (light <= n * n / 16 || dark <= n * n / 20) printf("%s at %d, state %d: %d light, %d dark\n", k_names[i], n, state, light, dark);
                assert(light > n * n / 16 && dark > n * n / 20 && !b[3] && !b[(n * n - 1) * 4 + 3]);  // stands out on black and on white
            }
}

// ---- strings, as the game keeps them ----
typedef struct { Rec r; Part p[16]; u8 text[16][64]; } Str;
// "Press @5 to": @ and a character is an icon, U+E000 and that character less '0' (so @5 is E005, @P is E020, @@ is E010)
static u64 string_of(Str* s, const char* text) {
    memset(s, 0, sizeof *s);
    u32 n = 0;
    while (*text) {
        assert(n < 16);
        Part* p = &s->p[n];
        p->text = (s64)s->text[n] - (s64)&p->text;
        p->shift = 7;
        p->fmt = 0x1000;
        if (*text == '@') {
            u32 c = 0xE000 + (u32)(text[1] - '0') - 7;
            s->text[n][0] = (u8)c;
            s->text[n][1] = (u8)(c >> 8);
            p->bytes = 2;
            p->chars = 1;
            text += 2;
        } else {
            while (*text && *text != '@') { s->text[n][p->bytes] = (u8)(*text++ - 7); p->bytes += 2; p->chars++; }
        }
        n++;
    }
    s->r = (Rec){(s64)s->p - (s64)&s->r, n, 0};
    return (u64)(uintptr_t)&s->r;
}
// What a record says: text as it is, one of our pictures as <its name>, an icon as @ and its character
static const char* read_back(u64 rec) {
    static char out[256];
    const Rec* r = (const Rec*)(uintptr_t)rec;
    const Part* p = (const Part*)(uintptr_t)(rec + (u64)r->parts);
    size_t n = 0;
    for (u32 i = 0; i < r->count; i++) {
        const u8* t = (const u8*)&p[i].text + p[i].text;
        for (int k = 0; k < p[i].chars; k++) {
            u32 c = p[i].flags & 4 ? t[k] < 0x80 ? t[k] : (u32)((t[0] & 0xF) << 12 | (t[1] & 0x3F) << 6 | (t[2] & 0x3F)) : (u32)(t[k * 2] | t[k * 2 + 1] << 8) & 0xFFFF;
            c = (c + p[i].shift) & 0xFFFF;
            if (c >= PIC_CHAR && c < PIC_CHAR + MAX_PIC) n += (size_t)snprintf(out + n, sizeof out - n, "<%s>", g_pic[c - PIC_CHAR] + is_vr(g_pic[c - PIC_CHAR]));
            else if (c >= 0xE000) n += (size_t)snprintf(out + n, sizeof out - n, "@%c", '0' + (int)(c - 0xE000));
            else out[n++] = (char)c, out[n] = 0;
        }
        assert((p[i].fmt != 0) == (t >= (const u8*)rec && !(p[i].flags & 4)));  // our own have the default look
    }
    return out;
}
static int says(const char* text, const char* want) {
    static Str s[4];
    static int at;
    Str* one = &s[at++ % 4];
    const char* got = read_back(swap(string_of(one, text)));
    if (strcmp(got, want)) printf("\"%s\" became \"%s\", not \"%s\"\n", text, got, want);
    return !strcmp(got, want);
}
static void quiet(void) { g_ms += 1000; }
static void start(void) {
    atomic_store(&g_last, -1); atomic_store(&g_controller, -1); atomic_store(&g_pad_at, 0);
    g_set.prompts = g_set.vr_icons = 0;
    menu_open = layout_screen = 0;
    quiet();
}

static void test_strings(void) {
    start();
    d1_prompts_input(BY_VR);
    assert(says("Press @P@2 to loot", "Press <X> to loot") && says("Hold @P@2 Receive Mission", "Hold <X> Receive Mission"));
    assert(says("Press @Q@5 to enter Nav Mode.", "Press <RS_+X> to enter Nav Mode."));  // and the touchpad's disc goes
    assert(says("Press @Q@5 then hold @P@3 to go", "Press <RS_+X> then hold <Y> to go"));
    assert(says("@8 + @9", "<LG> + <RG>") && says("@7 + @6", "<LT> + <RT>") && says("@8", "<LG>"));
    assert(says("@B to move, @@ Rotate, @A Lock, @C Hide", "<LS> to move, <RS> Rotate, <RS!> Lock, <LS!> Hide"));
    assert(says("@D @F @G @E", "<RS_+LS^> <RS_+LSv> <RS_+LS<> <RS_+LS>>") && says("Press @H, @I", "Press <LM>, <LM>"));
    assert(says("@P@0 Select   @P@1 Dismiss", "<A> Select   <B> Dismiss") && says("No icons", "No icons"));
    menu_open = 1;  // the same in menus, and with the mouse on
    g_set.mouse = 1;
    assert(says("@P@0 Select   @P@1 Dismiss  @P@3 Details", "<A> Select   <B> Dismiss  <Y> Details") && says("@8", "<LG>") && says("@9", "<RG>"));
    menu_open = g_set.mouse = 0;
    layout_screen = 1;  // the page with the pad's drawing: its labels name what the player really has
    assert(says("@P@0", "<A>") && says("@D", "<RS_+LS^>"));
    layout_screen = 0;
    // the grips hold things: the grenade is the trigger, the melee the stick pushed down, the super both of them; in a menu as before
    hands = hands_on_foot = 1;
    assert(says("@8 + @9", "<LT> + <RSv>") && says("Hold @7 to aim, @6 to fire", "Hold <RS^> to aim, <RT> to fire") && says("@B @@ @A @C @P@2 @Q@5", "<LS> <RS> <RS!> <LS!> <X> <RS_+X>"));
    g_set.vr_icons = 2;
    assert(says("@8 + @9", "<LT> + <RSv>"));
    g_set.vr_icons = hands = 0;
    menu_open = 1;
    assert(says("@8 @9 @7", "<LG> <RG> <LT>"));
    layout_screen = 1;  // but the page with the drawing tells what they are on foot
    assert(says("@8 @9 @7", "<LT> <RSv> <RS^>"));
    menu_open = layout_screen = hands_on_foot = 0;
    assert(says("@8 + @9", "<LG> + <RG>"));
    g_set.vr_icons = 2;
    assert(says("@P@0 @P@2 @H @Q@5", "<RA> <LA> <LP> <RS_+LA>"));
    g_set.vr_icons = 1;
    assert(says("@P@0 @P@2 @H @Q@5", "<A> <X> <LM> <RS_+X>"));
    g_set.vr_icons = D1_VR_ICONS_GAME;
    assert(says("Press @P@2, @Q@5", "Press @P@2, @Q@5"));
    g_set.vr_icons = 0;
    // an unchanged string keeps its copy, a changed one gets another: the screens compare them
    static Str s;
    u64 rec = string_of(&s, "Press @P@2"), one = swap(rec);
    assert(one != rec && swap(rec) == one);
    g_set.vr_icons = 2;
    assert(swap(rec) != one && !strcmp(read_back(swap(rec)), "Press <LA>"));
    g_set.vr_icons = 0;
    // without our glyphs: as text
    g_pics = 0;
    assert(says("Press @P@2, @8", "Press [X], [LG]") && says("@8", "LG"));
    g_pics = 1;
}

// Whichever was used last
static void test_last_used(void) {
#define SHOWS(x) says("@P@2", x)
#define THE_PADS SHOWS("@P@2")
    g_set.keys[D1_KEY_INTERACT][0] = 8;  // E
    start();
    PadState none;
    assert(!d1_xrin_get(&none) && SHOWS("<E>"));  // no headset
    d1_prompts_input(BY_PAD); assert(THE_PADS);
    d1_prompts_input(BY_VR); assert(SHOWS("<X>"));
    d1_prompts_input(BY_KEYS); assert(SHOWS("<E>"));
    d1_prompts_input(BY_VR); assert(SHOWS("<X>"));
    // a gamepad takes over a moment later, and only if the controllers aren't used in it
    quiet(); d1_prompts_input(BY_PAD);
    g_ms += PAD_WAIT_MS - 1; assert(SHOWS("<X>"));
    g_ms += 1; assert(THE_PADS);
    g_ms += 5000; assert(THE_PADS);
    d1_prompts_input(BY_PAD); assert(THE_PADS);
    d1_prompts_input(BY_VR); assert(SHOWS("<X>"));  // they take it back at once
    // every press comes twice (a gamepad made out of the controllers): never a flicker, whichever comes first
    for (int n = 0; n < 400; n++) {
        int late = n % 40, pad_first = n & 1;
        d1_prompts_input(pad_first ? BY_PAD : BY_VR); assert(SHOWS("<X>"));
        g_ms += late; assert(SHOWS("<X>"));
        d1_prompts_input(pad_first ? BY_VR : BY_PAD); assert(SHOWS("<X>"));
        for (int i = 0; i < 1 + n % 9; i++) { g_ms += 20; d1_prompts_input(BY_VR); assert(SHOWS("<X>")); }  // held
        g_ms += n % 7 * 30;
    }
    // a real one, used for good, from the keyboard too
    quiet(); d1_prompts_input(BY_PAD); g_ms += 40; d1_prompts_input(BY_PAD); g_ms += 80; assert(THE_PADS);
    d1_prompts_input(BY_VR); d1_prompts_input(BY_KEYS); assert(SHOWS("<E>"));
    d1_prompts_input(BY_PAD); assert(SHOWS("<E>")); g_ms += PAD_WAIT_MS; assert(THE_PADS);
    d1_prompts_input(BY_VR); quiet(); d1_prompts_input(BY_PAD); g_ms += 20; d1_prompts_input(BY_KEYS); quiet(); assert(SHOWS("<E>"));  // the keyboard came in between
    // "Controller": never the keyboard's
    g_set.prompts = 2;
    assert(SHOWS("<X>"));
    d1_prompts_input(BY_PAD); quiet(); d1_prompts_input(BY_KEYS); assert(THE_PADS);
    d1_prompts_input(BY_VR); d1_prompts_input(BY_KEYS); assert(SHOWS("<X>"));
    // "Keyboard & mouse": only those
    g_set.prompts = 1;
    d1_prompts_input(BY_VR); assert(SHOWS("<E>"));
    start();
    g_set.prompts = 2; assert(THE_PADS);
    // the page with the pad's drawing: not the keyboard's, whose keys it can't name
    start(); layout_screen = 1; d1_prompts_input(BY_KEYS); assert(THE_PADS); layout_screen = 0;
    g_vr_always = 1; assert(SHOWS("<X>")); g_vr_always = 0;  // D1_PROMPTS_DEBUG=vr
    g_debug = 1; d1_prompts_input(BY_VR); assert(says("@P@2", "[E020][E002]")); g_debug = 0;
}

static void test_left_handed(void) {  // (last: the layout is asked once a second, and here only at the start)
    start();
    d1_prompts_input(BY_VR);
    assert(says("@P@0 @P@2 @Q@5 @8 @E", "<X> <A> <LS_+A> <RG> <LS_+RS>>"));
}

// ---- prompts in the world and glyphs ----
static void test_runs(void) {
    struct { u8 before[0x48]; u64 link; } run[2];
    u16 text[2][16] = {{'H', 'o', 'l', 'd', ' ', 0xE020, 0xE002, ' ', 0xE021, 0xE005, 0}, {0xE013, 0xE100, 0}};
    u64 head = (u64)(uintptr_t)&run[0].link;
    memset(run, 0, sizeof run);
    for (int i = 0; i < 2; i++) {
        *(u16**)(run[i].before + 0x38) = text[i];
        *(u32*)(run[i].before + 0x40) = i ? 2 : 10;
    }
    run[0].link = (u64)(uintptr_t)&run[1].link;
    start();
    fix_runs((u64)(uintptr_t)&head);  // with the keyboard: the touchpad has no key, so its disc stays with it
    assert(text[0][8] == 0xE021 && text[0][9] == 0xE005 && text[1][0] == 0xE013);
    text[0][5] = 0xE020; text[0][6] = 0xE002;
    d1_prompts_input(BY_VR);
    fix_runs((u64)(uintptr_t)&head);
    assert(text[0][4] == ' ' && text[0][5] == PIC_CHAR && !strcmp(g_pic[text[0][6] - PIC_CHAR], "\1X") && text[0][8] == PIC_CHAR && !strcmp(g_pic[text[0][9] - PIC_CHAR], "\1RS_+X"));
    assert(!strcmp(g_pic[text[1][0] - PIC_CHAR], "\1LS!") && text[1][1] == 0xE100);  // a weapon's symbol is no button
    assert(*(u32*)(run[1].before + 0x18) == 1 && *(float*)(run[1].before + 0x1C) == 1.0f && *(float*)(run[1].before + 0x28) == 1.0f);
}
static void test_glyphs(void) {
    start();
    d1_prompts_input(BY_VR);
    for (int size = 8; size <= 96; size += size < 32 ? 1 : 4) {
        // the game's own icons, how far each moves the text (its symbol font, of the size)
        static const struct { u32 ic; float adv; } own[] = {{IC_CROSS, 1.125f}, {IC_CIRCLE, 1.124f}, {IC_SQUARE, 1.125f}, {IC_TRIANGLE, 1.124f}, {IC_TOUCHPAD, 1.555f}, {IC_R2, 1.562f},
            {IC_L2, 1.564f}, {IC_L1, 1.312f}, {IC_R1, 1.312f}, {IC_R3, 1.124f}, {IC_L3, 1.129f}, {IC_OPTIONS, 3.455f}, {IC_OPTIONS2, 1.213f}};
        for (unsigned i = 0; i < sizeof own / sizeof *own; i++) {
            char l[LABEL];
            vr_label(own[i].ic, l, sizeof l);
            BitmapGlyph* g = pic_glyph(pic_of(l), size);
            assert(g && g == pic_glyph(pic_of(l), size) && g->buffer && g->pitch == g->width && g->rows == size && g->pixel_mode == 2 && g->num_grays == 256);
            assert((g->advance_x >> 16) >= g->width && (float)(g->advance_x >> 16) <= own[i].adv * (float)size + 1.5f);  // fits where the icon stood
            assert(g->top > size / 2 && g->top <= size && g->top - g->rows >= -size / 5);  // on the line, as the icon was (-0.12 to 0.87)
        }
    }
    assert(!pic_glyph(0, 20)->buffer);
}

// ---- button textures ----
static u8 px[64 * 64 * 4];
static float line(float x, float y, float ax, float ay, float bx, float by) {
    float vx = bx - ax, vy = by - ay, t = ((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return hypotf(x - ax - t * vx, y - ay - t * vy);
}
// kind: 0 cross, 1 circle, 2 square, 3 triangle, 4 a hexagon with a bar, 5 nothing; cut out of a disc of that grey
static int cut_out(int kind, int n, int grey) {
    float r = (float)n * 0.26f, t = (float)n * 0.035f;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float X = (float)x + 0.5f - (float)n / 2, Y = (float)y + 0.5f - (float)n / 2, d = 1e9f;
            if (kind == 0) d = fminf(line(X, Y, -r, -r, r, r), line(X, Y, -r, r, r, -r));
            if (kind == 1) d = fabsf(hypotf(X, Y) - r);
            if (kind == 2) d = fabsf(fmaxf(fabsf(X), fabsf(Y)) - r);
            if (kind == 3) d = fminf(line(X, Y, -r, r * 0.75f, r, r * 0.75f), fminf(line(X, Y, -r, r * 0.75f, 0, -r), line(X, Y, r, r * 0.75f, 0, -r)));
            if (kind == 4) d = fminf(fabsf(fmaxf(fabsf(X), fabsf(X) * 0.5f + fabsf(Y) * 0.866f) - r), line(X, Y, 0, -r, 0, r));
            float in = cover(d - t), disc = cover(hypotf(X, Y) - (float)n / 2 + 0.5f);
            u8* q = px + (y * n + x) * 4;
            q[0] = q[1] = q[2] = (u8)(in > 0.99f ? 255 : grey);
            q[3] = (u8)(disc * (1 - in) * 255);
        }
    return d1_prompts_classify(px, n);
}
static int dpad(int n, int filled, int skew) {  // up, right, down, left
    float u = (float)n / 63;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float X = (float)x + 0.5f - (float)n / 2 + (float)skew, Y = (float)y + 0.5f - (float)n / 2;
            int arm = fabsf(X) > fabsf(Y) ? (X > 0 ? 1 : 3) : Y > 0 ? 2 : 0;
            float out = arm & 1 ? fabsf(X) : fabsf(Y), across = arm & 1 ? fabsf(Y) : fabsf(X);
            float in = fminf(fminf(10.5f * u - across, (float)n / 2 - out), (out - 3.5f * u - across) * 0.7071f);
            float a = cover(-in) * (filled >> arm & 1 ? 1 : 0.27f * (1 - cover(3 * u - in)));
            u8* q = px + (y * n + x) * 4;
            q[0] = q[1] = q[2] = 255;
            q[3] = (u8)(a * 255);
        }
    return d1_prompts_classify(px, n);
}
static const char* shown_for(int button) {
    int pic = d1_prompts_button(button);
    return pic <= 0 ? "" : g_pic[pic % MAX_PIC] + is_vr(g_pic[pic % MAX_PIC]);
}
static void test_textures(void) {
    static const int size[] = {36, 42, 48, 63};
    for (int i = 0; i < 4; i++) {
        int n = size[i];
        for (int k = 0; k < 6; k++) {
            int want = k == 2 || k == 3 ? k : -1, got = cut_out(k, n, 255);
            if (got != (want < 0 ? -1 : want | TEX_PRESSED)) printf("cut out %d of %d: taken for %d\n%s\n", k, n, got, g_said);
            assert(cut_out(k, n, 255) == (want < 0 ? -1 : want | TEX_PRESSED) && cut_out(k, n, 74) == (want < 0 ? -1 : want | TEX_OFF));
            assert(cut_out(k, n, 160) == -1 && cut_out(k, n, 20) == -1);
        }
        if (n < 48) continue;
        assert(dpad(n, 0, 0) == IC_DPAD && dpad(n, 5, 0) == IC_UP_DOWN && dpad(n, 1, 0) == IC_UP && dpad(n, 2, 0) == IC_RIGHT && dpad(n, 4, 0) == IC_DOWN && dpad(n, 8, 0) == IC_LEFT);
        assert(dpad(n, 3, 0) == -1 && dpad(n, 15, 0) == -1 && dpad(n, 5, n / 8) == -1);
    }
    g_on = 1;
    start();
    d1_prompts_input(BY_VR);
    assert(!strcmp(shown_for(IC_SQUARE), "X") && !strcmp(shown_for(IC_TRIANGLE), "Y") && !strcmp(shown_for(IC_CROSS), "A") && d1_prompts_interact_visible() && d1_prompts_orbit_visible());
    int x = d1_prompts_button(IC_SQUARE), pressed = d1_prompts_button(IC_SQUARE | TEX_PRESSED), off = d1_prompts_button(IC_SQUARE | TEX_OFF);
    assert(x > 0 && x < MAX_PIC && pressed == x + MAX_PIC && off == x + 2 * MAX_PIC);
    assert(!strcmp(shown_for(IC_LEFT), "RS_+LS<") && !strcmp(shown_for(IC_DPAD), "RS_+LS") && !strcmp(shown_for(IC_UP_DOWN), "RS_+LS|"));
    static u8 pic[3][84 * 84 * 4];
    d1_prompts_button_draw(x, pic[0], 84); d1_prompts_button_draw(pressed, pic[1], 84); d1_prompts_button_draw(off, pic[2], 84);
    int mid = (20 * 84 + 42) * 4;  // between the letter and the ring
    assert(pic[0][mid] < 60 && pic[1][mid] > 240 && pic[2][mid] < 60 && memcmp(pic[0], pic[2], sizeof pic[0]));
    // with a keyboard only the ones it always had, and only those say that a prompt is there
    d1_prompts_input(BY_KEYS);
    quiet();
    assert(!strcmp(shown_for(IC_SQUARE), "E") && !shown_for(IC_LEFT)[0] && !shown_for(IC_DPAD)[0]);
    quiet();
    assert(!shown_for(IC_SQUARE | TEX_PRESSED)[0] && !shown_for(IC_SQUARE | TEX_OFF)[0] && !d1_prompts_interact_visible());
    d1_prompts_input(BY_PAD);
    quiet();
    assert(!shown_for(IC_SQUARE)[0] && d1_prompts_interact_visible());
}

// ---- the sheet ----
enum { SW = 1500, SH = 3000 };
static u8 (*g_sheet)[SW][3];
static void blend(int x, int y, int v, int a) {
    if (x < 0 || y < 0 || x >= SW || y >= SH) return;
    for (int c = 0; c < 3; c++) g_sheet[y][x][c] = (u8)((g_sheet[y][x][c] * (255 - a) + v * a) / 255);
}
static int write_sheet(const char* path) {
    static const int sizes[] = {16, 20, 24, 28, 32, 40, 48, 56, 64};
    g_sheet = malloc(sizeof(u8[SH][SW][3]));
    if (!g_sheet) return 0;
    int y0 = 0;
    for (int y = 0; y < SH; y++)
        for (int x = 0; x < SW; x++) { g_sheet[y][x][0] = 24; g_sheet[y][x][1] = 28; g_sheet[y][x][2] = 36; }
    y0 = 12;
    for (unsigned s = 0; s < sizeof sizes / sizeof *sizes; s++) {  // in text: every picture at each size
        int h = sizes[s], x0 = 12;
        for (int i = 0; i < NAMES; i++) {
            char l[LABEL];
            snprintf(l, sizeof l, "\1%s", k_names[i]);
            BitmapGlyph* g = pic_draw(pic_of(l), h);
            if (x0 + g->width + 12 > SW) { x0 = 12; y0 += h + h / 4 + 4; }
            for (int y = 0; y < g->rows; y++) for (int x = 0; x < g->width; x++) blend(x0 + x, y0 + y, 255, g->buffer[y * g->width + x]);
            x0 += g->width + h / 3 + 4;
        }
        y0 += h + h / 4 + 16;
    }
    for (int bright = 0; bright < 2; bright++)  // where the button is a texture: ready, pressed, off, on dark and on bright
        for (int n = 42; n <= 84; n += 42) {
            static u8 b[84 * 84 * 4];
            int x0 = 12;
            int rows = n == 42 ? 1 : 2, tall = rows * 3 * (n + 6) + 8;
            for (int y = y0 - 4; y < y0 + tall - 8 && y < SH; y++) for (int x = 0; x < SW; x++) blend(x, y, bright ? 215 : 60, 255);
            int row = 0;
            for (int i = 0; i < NAMES; i++) {
                if (x0 + n + 12 > SW) { x0 = 12; if (++row == rows) break; }
                for (int state = 0; state < 3; state++) {
                    d1_vrart_button(k_names[i], n, state, b);
                    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) blend(x0 + x, y0 + (row * 3 + state) * (n + 6) + y, b[(y * n + x) * 4], b[(y * n + x) * 4 + 3]);
                }
                x0 += n + 6;
            }
            y0 += tall;
        }
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    if (y0 > SH) y0 = SH;
    fprintf(f, "P6\n%d %d\n255\n", SW, y0);
    fwrite(g_sheet, sizeof g_sheet[0], (size_t)y0, f);
    free(g_sheet);
    return !fclose(f);
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    g_pics = g_font = 1;
    g_copy = calloc(NCOPY, sizeof *g_copy);
    assert(g_copy);
    if (argc > 1 && !strcmp(argv[1], "left")) {
        env("D1_VR_HAND", "left");
        test_left_handed();
        puts("vr_icons_test: left-handed ok");
        return 0;
    }
    test_art();
    test_strings();
    test_last_used();
    test_runs();
    test_glyphs();
    test_textures();
    if (argc > 1) {
        if (!write_sheet(argv[1])) { printf("vr_icons_test: could not write %s\n", argv[1]); return 1; }
        printf("vr_icons_test: the pictures are in %s\n", argv[1]);
    }
    puts("vr_icons_test: ok");
    return 0;
}
#endif

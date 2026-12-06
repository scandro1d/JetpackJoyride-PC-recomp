/* The settings menu: F2 on the keyboard or L3+R3 on a controller. Drawn on
 * the CPU into the overlay canvas (jj_post.cpp composites it) in the game's
 * own menu font, Jetpackia, with the game's own UI click sound. */
#include "jj_port.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <map>
#include <string>
#include <vector>

#include "../../ps3recomp/libs/font/stb_truetype.h"   /* implementation: cellFont.c */

/* ---------------------------------------------------------------------------
 * Font
 * -----------------------------------------------------------------------*/
struct Font { std::vector<uint8_t> data; stbtt_fontinfo info; bool ok = false; };
static Font s_font, s_fallback;

static bool load_font(Font* f, const char* path)
{
    FILE* fp = fopen(path, "rb");
    if (!fp) return false;
    fseek(fp, 0, SEEK_END); f->data.resize((size_t)ftell(fp)); fseek(fp, 0, SEEK_SET);
    const bool rd = fread(f->data.data(), 1, f->data.size(), fp) == f->data.size();
    fclose(fp);
    f->ok = rd && stbtt_InitFont(&f->info, f->data.data(), stbtt_GetFontOffsetForIndex(f->data.data(), 0));
    return f->ok;
}

struct Glyph { int w = 0, h = 0, xoff = 0, yoff = 0; float adv = 0; std::vector<uint8_t> bmp; };
static std::map<uint64_t, Glyph> s_glyphs;

static Font* font_for(int cp)
{
    if (s_font.ok && stbtt_FindGlyphIndex(&s_font.info, cp)) return &s_font;
    if (s_fallback.ok) return &s_fallback;
    return s_font.ok ? &s_font : nullptr;
}

static const Glyph* glyph(int cp, int px)
{
    Font* f = font_for(cp);
    if (!f) return nullptr;
    const uint64_t key = ((uint64_t)(f == &s_fallback) << 40) | ((uint64_t)px << 21) | (uint64_t)cp;
    auto it = s_glyphs.find(key);
    if (it != s_glyphs.end()) return &it->second;
    Glyph g;
    const float sc = stbtt_ScaleForPixelHeight(&f->info, (float)px);
    int adv, lsb;
    stbtt_GetCodepointHMetrics(&f->info, cp, &adv, &lsb);
    g.adv = adv * sc;
    unsigned char* b = stbtt_GetCodepointBitmap(&f->info, sc, sc, cp, &g.w, &g.h, &g.xoff, &g.yoff);
    if (b) { g.bmp.assign(b, b + (size_t)g.w * g.h); stbtt_FreeBitmap(b, nullptr); }
    return &(s_glyphs[key] = std::move(g));
}

/* ---------------------------------------------------------------------------
 * Canvas drawing (premultiplied RGBA)
 * -----------------------------------------------------------------------*/
struct Canvas { uint8_t* p; int w, h, pitch; };
static Canvas C;

struct Col { float r, g, b, a; };
static const Col kWhite = { 1, 1, 1, 1 }, kOutline = { 0.06f, 0.07f, 0.10f, 1 };
static const Col kYellow = { 0.98f, 0.78f, 0.16f, 1 }, kGrey = { 0.55f, 0.58f, 0.64f, 1 };
static const Col kDim = { 0.70f, 0.74f, 0.80f, 1 };

static inline void blend_px(int x, int y, Col c, float a)
{
    if (x < 0 || y < 0 || x >= C.w || y >= C.h || a <= 0) return;
    uint8_t* d = C.p + (size_t)y * C.pitch + (size_t)x * 4;
    const float sa = c.a * a, ia = 1.f - sa;
    d[0] = (uint8_t)(c.r * sa * 255.f + d[0] * ia + 0.5f);
    d[1] = (uint8_t)(c.g * sa * 255.f + d[1] * ia + 0.5f);
    d[2] = (uint8_t)(c.b * sa * 255.f + d[2] * ia + 0.5f);
    d[3] = (uint8_t)(sa * 255.f + d[3] * ia + 0.5f);
}

static void fill(int x, int y, int w, int h, Col c)
{
    const int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    const int x1 = x + w > C.w ? C.w : x + w, y1 = y + h > C.h ? C.h : y + h;
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) blend_px(i, j, c, 1.f);
}

static void frame(int x, int y, int w, int h, int t, Col c)
{
    fill(x, y, w, t, c); fill(x, y + h - t, w, t, c);
    fill(x, y + t, t, h - 2 * t, c); fill(x + w - t, y + t, t, h - 2 * t, c);
}

static float text_width(const char* s, int px)
{
    float w = 0;
    for (const char* p = s; *p; p++) { const Glyph* g = glyph((unsigned char)*p, px); if (g) w += g->adv; }
    return w;
}

static void text_pass(const char* s, float x, int base, int px, Col c, int ox, int oy)
{
    for (const char* p = s; *p; p++) {
        const Glyph* g = glyph((unsigned char)*p, px);
        if (!g) continue;
        const int gx = (int)(x + 0.5f) + g->xoff + ox, gy = base + g->yoff + oy;
        for (int j = 0; j < g->h; j++)
            for (int i = 0; i < g->w; i++) {
                const uint8_t a = g->bmp[(size_t)j * g->w + i];
                if (a) blend_px(gx + i, gy + j, c, a / 255.f);
            }
        x += g->adv;
    }
}

/* Text with the game's chunky dark outline. align: 0 left, 1 centre, 2 right. */
static void text(const char* s, float x, int base, int px, Col c, int align = 0)
{
    const float w = text_width(s, px);
    if (align == 1) x -= w * 0.5f; else if (align == 2) x -= w;
    const int o = px / 14 > 1 ? px / 14 : 1;
    for (int dy = -o; dy <= o; dy++)
        for (int dx = -o; dx <= o; dx++)
            if (dx || dy) text_pass(s, x, base, px, kOutline, dx, dy);
    text_pass(s, x, base, px, kOutline, 0, o + 1);    /* drop shadow */
    text_pass(s, x, base, px, c, 0, 0);
}

/* ---------------------------------------------------------------------------
 * Menu model
 * -----------------------------------------------------------------------*/
enum ItemType { IT_ACTION, IT_CHOICE, IT_SLIDER, IT_SUBMENU, IT_BIND };
enum Page { PG_MAIN, PG_KEYS, PG_PAD, PG_COUNT };

struct Item {
    ItemType type;
    const char* label;
    int* value;
    const char* const* choices; int n_choices;
    int id;                       /* action id / bind button */
    bool (*enabled)(void);
};

enum { ACT_RESUME = 1, ACT_RESTART, ACT_EXIT, ACT_RESET_KEYS, ACT_RESET_PAD, ACT_BACK };

static const char* const kOffOn[] = { "OFF", "ON" };
static const char* const kDisplay[] = { "WINDOWED", "FULLSCREEN" };
static const char* const kAspect[] = { "16:9", "16:10", "STRETCH" };
static const char* const kBorder[] = { "ORIGINAL", "REMOVED" };
static const char* const kAA[] = { "OFF", "FXAA" };

static bool crt_on(void) { return g_jj.crt != 0; }

static std::vector<Item> s_items[PG_COUNT];

static void build_items(void)
{
    std::vector<Item>& m = s_items[PG_MAIN];
    m.clear();
    m.push_back({ IT_ACTION,  "RESUME", nullptr, nullptr, 0, ACT_RESUME, nullptr });
    m.push_back({ IT_CHOICE,  "DISPLAY MODE", &g_jj.fullscreen, kDisplay, 2, 0, nullptr });
    m.push_back({ IT_CHOICE,  "RESOLUTION", &g_jj.resolution, jj_res_names, jj_res_count, 0, nullptr });
    m.push_back({ IT_CHOICE,  "ASPECT RATIO", &g_jj.aspect, kAspect, ASPECT_COUNT, 0, nullptr });
    m.push_back({ IT_CHOICE,  "TV SAFE BORDER", &g_jj.full_frame, kBorder, 2, 0, nullptr });
    m.push_back({ IT_CHOICE,  "VSYNC", &g_jj.vsync, kOffOn, 2, 0, nullptr });
    m.push_back({ IT_CHOICE,  "ANTI-ALIASING", &g_jj.aa, kAA, AA_COUNT, 0, nullptr });
    m.push_back({ IT_SLIDER,  "SHARPENING", &g_jj.sharpen, nullptr, 0, 0, nullptr });
    m.push_back({ IT_CHOICE,  "CRT FILTER", &g_jj.crt, kOffOn, 2, 0, nullptr });
    m.push_back({ IT_SLIDER,  "CRT SCANLINES", &g_jj.crt_scanlines, nullptr, 0, 0, crt_on });
    m.push_back({ IT_SLIDER,  "CRT CURVATURE", &g_jj.crt_curvature, nullptr, 0, 0, crt_on });
    m.push_back({ IT_SLIDER,  "CRT MASK", &g_jj.crt_mask, nullptr, 0, 0, crt_on });
    m.push_back({ IT_SLIDER,  "GAME VOLUME", &g_jj.game_volume, nullptr, 0, 0, nullptr });
    m.push_back({ IT_SLIDER,  "MENU SOUND VOLUME", &g_jj.menu_volume, nullptr, 0, 0, nullptr });
    m.push_back({ IT_SUBMENU, "KEYBOARD CONTROLS", nullptr, nullptr, 0, PG_KEYS, nullptr });
    m.push_back({ IT_SUBMENU, "CONTROLLER CONTROLS", nullptr, nullptr, 0, PG_PAD, nullptr });
    m.push_back({ IT_ACTION,  "RESTART GAME", nullptr, nullptr, 0, ACT_RESTART, nullptr });
    m.push_back({ IT_ACTION,  "EXIT GAME", nullptr, nullptr, 0, ACT_EXIT, nullptr });
    for (int pg = PG_KEYS; pg <= PG_PAD; pg++) {
        std::vector<Item>& b = s_items[pg];
        b.clear();
        for (int i = 0; i < JB_COUNT; i++)
            b.push_back({ IT_BIND, jj_button_names[i], nullptr, nullptr, 0, i, nullptr });
        b.push_back({ IT_ACTION, "RESET TO DEFAULTS", nullptr, nullptr, 0,
                      pg == PG_KEYS ? ACT_RESET_KEYS : ACT_RESET_PAD, nullptr });
        b.push_back({ IT_ACTION, "BACK", nullptr, nullptr, 0, ACT_BACK, nullptr });
    }
}

static volatile LONG s_open = 0;
/* Bumped on every change; the present thread redraws when it moves. Written
 * from the window thread and read from the present thread, so a counter
 * rather than a flag the reader clears (which could swallow a change). */
static volatile long s_dirty_gen = 1;
static int  s_page = PG_MAIN;
static int  s_cursor[PG_COUNT] = { 0, 0, 0 };
static int  s_scroll[PG_COUNT] = { 0, 0, 0 };
static int  s_confirm = -1;           /* item waiting for a second press */
static int  s_capture = -1;           /* button being rebound, -1 = none */
static int  s_capture_page = 0;
static ULONGLONG s_capture_t0 = 0;
static int  s_capture_armed = 0;      /* controller: everything released first */
static ULONGLONG s_toast_until = 0;

int jj_menu_open(void) { return s_open != 0; }
int jj_menu_dirty(void) { return (int)s_dirty_gen; }
int jj_menu_capturing(void) { return s_capture >= 0; }

static void set_open(int on)
{
    if (on == (s_open != 0)) return;
    s_open = on;
    if (getenv("JJ_KEYLOG")) fprintf(stderr, "[jj-menu] %s%c", on ? "open" : "closed", 10);
    s_page = PG_MAIN;
    s_confirm = -1; s_capture = -1;
    InterlockedIncrement(&s_dirty_gen);
    jj_sound_play(on ? 0 : 2);
}
void jj_menu_toggle(void) { set_open(!s_open); }

static bool item_enabled(const Item& it) { return !it.enabled || it.enabled(); }

static void on_value_changed(const Item& it)
{
    if (it.value == &g_jj.fullscreen) jj_window_set_fullscreen(g_jj.fullscreen);
    if (it.value == &g_jj.resolution) jj_window_apply_resolution();
    if (it.value == &g_jj.vsync || it.value == &g_jj.fullscreen || it.value == &g_jj.game_volume) jj_settings_apply();
    jj_settings_save();
}

static void move_cursor(int d)
{
    std::vector<Item>& items = s_items[s_page];
    int c = s_cursor[s_page];
    for (size_t tries = 0; tries < items.size(); tries++) {
        c = (c + d + (int)items.size()) % (int)items.size();
        if (item_enabled(items[(size_t)c])) break;
    }
    s_cursor[s_page] = c;
    s_confirm = -1;
    InterlockedIncrement(&s_dirty_gen);
    jj_sound_play(1);
}

static void change_value(int d)
{
    const Item& it = s_items[s_page][(size_t)s_cursor[s_page]];
    if (!item_enabled(it)) return;
    if (it.type == IT_CHOICE) {
        int v = *it.value + d;
        if (v < 0) v = it.n_choices - 1;
        if (v >= it.n_choices) v = 0;
        *it.value = v;
    } else if (it.type == IT_SLIDER) {
        int v = *it.value + d * 5;
        v = v < 0 ? 0 : v > 100 ? 100 : v;
        if (v == *it.value) return;
        *it.value = v;
    } else return;
    on_value_changed(it);
    InterlockedIncrement(&s_dirty_gen);
    jj_sound_play(0);
}

static void go_back(void)
{
    if (s_page != PG_MAIN) { s_page = PG_MAIN; s_confirm = -1; InterlockedIncrement(&s_dirty_gen); jj_sound_play(2); }
    else set_open(0);
}

static void activate(void)
{
    const int idx = s_cursor[s_page];
    const Item& it = s_items[s_page][(size_t)idx];
    if (!item_enabled(it)) return;
    switch (it.type) {
    case IT_CHOICE: change_value(+1); return;
    case IT_SLIDER: return;
    case IT_SUBMENU:
        s_page = it.id; s_cursor[s_page] = 0; s_scroll[s_page] = 0; s_confirm = -1;
        InterlockedIncrement(&s_dirty_gen); jj_sound_play(0);
        return;
    case IT_BIND:
        s_capture = it.id; s_capture_page = s_page; s_capture_t0 = GetTickCount64();
        s_capture_armed = 0; InterlockedIncrement(&s_dirty_gen); jj_sound_play(0);
        return;
    case IT_ACTION:
        break;
    }
    jj_sound_play(0);
    switch (it.id) {
    case ACT_RESUME: set_open(0); break;
    case ACT_BACK: go_back(); break;
    case ACT_RESET_KEYS: jj_settings_default_keys(&g_jj); jj_settings_save(); InterlockedIncrement(&s_dirty_gen); break;
    case ACT_RESET_PAD: jj_settings_default_pad(&g_jj); jj_settings_save(); InterlockedIncrement(&s_dirty_gen); break;
    case ACT_RESTART: case ACT_EXIT:
        if (s_confirm != idx) { s_confirm = idx; InterlockedIncrement(&s_dirty_gen); break; }
        Sleep(150);                       /* let the click be heard */
        if (it.id == ACT_RESTART) jj_restart_game(); else { set_open(0); jj_exit_game(); }
        break;
    }
}

static void finish_capture(int value)
{
    if (s_capture < 0) return;
    if (s_capture_page == PG_KEYS) {
        /* A key bound twice would press two buttons: take it off the other one. */
        for (int b = 0; b < JB_COUNT; b++) if (b != s_capture && g_jj.key_bind[b] == value) g_jj.key_bind[b] = 0;
        g_jj.key_bind[s_capture] = value;
    } else {
        for (int b = 0; b < JB_COUNT; b++) if (b != s_capture && g_jj.pad_bind[b] == value) g_jj.pad_bind[b] = JP_NONE;
        g_jj.pad_bind[s_capture] = value;
    }
    jj_settings_save();
    s_capture = -1;
    InterlockedIncrement(&s_dirty_gen);
    jj_sound_play(0);
}

int jj_menu_on_key(int vk, int down, int repeat)
{
    if (!s_open) return 0;
    if (!down) return 1;
    if (s_capture >= 0) {
        if (vk == VK_ESCAPE) { s_capture = -1; InterlockedIncrement(&s_dirty_gen); jj_sound_play(2); return 1; }
        if (s_capture_page == PG_KEYS && !repeat && vk != VK_F2 && vk != VK_F11) {
            /* Report left/right modifiers as such: GetAsyncKeyState tells them apart. */
            if (vk == VK_SHIFT) vk = (GetAsyncKeyState(VK_RSHIFT) & 0x8000) ? VK_RSHIFT : VK_LSHIFT;
            if (vk == VK_CONTROL) vk = (GetAsyncKeyState(VK_RCONTROL) & 0x8000) ? VK_RCONTROL : VK_LCONTROL;
            if (vk == VK_MENU) vk = (GetAsyncKeyState(VK_RMENU) & 0x8000) ? VK_RMENU : VK_LMENU;
            finish_capture(vk);
        }
        return 1;
    }
    switch (vk) {
    case VK_UP: move_cursor(-1); break;
    case VK_DOWN: move_cursor(+1); break;
    case VK_LEFT: change_value(-1); break;
    case VK_RIGHT: change_value(+1); break;
    case VK_RETURN: case VK_SPACE: if (!repeat) activate(); break;
    case VK_ESCAPE: case VK_BACK: if (!repeat) go_back(); break;
    }
    return 1;
}

/* Controller: L3+R3 toggles; d-pad / left stick, A, B, Start drive the menu. */
void jj_menu_poll(void)
{
    static uint32_t prev = 0;
    static ULONGLONG next_repeat = 0;
    static int held_dir = 0;
    const ULONGLONG now = GetTickCount64();

    if (!s_toast_until && !getenv("JJ_NO_HINT")) { s_toast_until = now + 8000; InterlockedIncrement(&s_dirty_gen); }
    else if (s_toast_until && now >= s_toast_until && s_toast_until != 1) { s_toast_until = 1; InterlockedIncrement(&s_dirty_gen); }

    JJPadRaw pad;
    jj_input_read_pad(&pad);
    const uint32_t in = pad.connected ? pad.inputs : 0;
    const uint32_t pressed = in & ~prev;
    prev = in;

    const uint32_t chord = (1u << JP_LS) | (1u << JP_RS);
    if (s_capture < 0 && (in & chord) == chord && (pressed & chord)) { jj_menu_toggle(); return; }
    if (!s_open) return;

    if (s_capture >= 0) {
        if (s_capture_page != PG_PAD) return;
        if (now - s_capture_t0 > 6000) { s_capture = -1; InterlockedIncrement(&s_dirty_gen); return; }
        if (!s_capture_armed) { if (!in) s_capture_armed = 1; return; }
        for (int p = JP_A; p < JP_COUNT; p++)
            if (pressed & (1u << p)) { finish_capture(p); return; }
        return;
    }

    if (pressed & (1u << JP_A)) activate();
    else if (pressed & (1u << JP_B)) go_back();
    else if (pressed & (1u << JP_START)) set_open(0);

    int dir = 0;   /* 1 up 2 down 3 left 4 right */
    if ((in & (1u << JP_DUP)) || pad.ly > 0.5f) dir = 1;
    else if ((in & (1u << JP_DDOWN)) || pad.ly < -0.5f) dir = 2;
    else if ((in & (1u << JP_DLEFT)) || pad.lx < -0.5f) dir = 3;
    else if ((in & (1u << JP_DRIGHT)) || pad.lx > 0.5f) dir = 4;
    if (dir != held_dir) { held_dir = dir; next_repeat = now + 380; }
    else if (!dir || now < next_repeat) return;
    else next_repeat = now + 90;
    if (!s_open) return;
    switch (dir) {
    case 1: move_cursor(-1); break;
    case 2: move_cursor(+1); break;
    case 3: change_value(-1); break;
    case 4: change_value(+1); break;
    }
}

/* ---------------------------------------------------------------------------
 * Drawing
 * -----------------------------------------------------------------------*/
static std::string upper(const char* s)
{
    std::string r(s);
    for (char& ch : r) if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    return r;
}

static void draw_menu(void)
{
    const float S = (float)C.h / 1080.f;
    /* Dim the game behind. */
    fill(0, 0, C.w, C.h, { 0, 0, 0, 0.55f });

    const int row_h = (int)(46 * S), title_px = (int)(64 * S), row_px = (int)(30 * S);
    const int small_px = (int)(22 * S);
    const int pw = (int)fminf(1120 * S, C.w * 0.94f);
    const int head = (int)(110 * S), foot = (int)(70 * S);
    std::vector<Item>& items = s_items[s_page];
    const int max_rows = (int)((C.h * 0.92f - head - foot) / row_h);
    const int rows = (int)items.size() < max_rows ? (int)items.size() : max_rows;
    const int ph = head + rows * row_h + foot;
    const int px0 = (C.w - pw) / 2, py0 = (C.h - ph) / 2;

    fill(px0, py0, pw, ph, { 0.09f, 0.11f, 0.17f, 0.94f });
    frame(px0, py0, pw, ph, (int)fmaxf(2, 4 * S), { 0.35f, 0.42f, 0.56f, 1 });
    fill(px0, py0, pw, head - (int)(16 * S), { 0.20f, 0.25f, 0.35f, 1 });

    const char* title = s_page == PG_MAIN ? "SETTINGS" : s_page == PG_KEYS ? "KEYBOARD CONTROLS" : "CONTROLLER CONTROLS";
    text(title, C.w * 0.5f, py0 + (int)(76 * S), title_px, kWhite, 1);

    int& cur = s_cursor[s_page];
    int& top = s_scroll[s_page];
    if (cur < top) top = cur;
    if (cur >= top + rows) top = cur - rows + 1;

    const int lx = px0 + (int)(48 * S), rx = px0 + pw - (int)(48 * S);
    for (int r = 0; r < rows; r++) {
        const int i = top + r;
        const Item& it = items[(size_t)i];
        const int y = py0 + head + r * row_h;
        const int base = y + (row_h + row_px) / 2 - (int)(4 * S);
        const bool sel = i == cur, en = item_enabled(it);
        if (sel) {
            fill(px0 + (int)(20 * S), y + 2, pw - (int)(40 * S), row_h - 4, { 0.29f, 0.36f, 0.50f, 1 });
            frame(px0 + (int)(20 * S), y + 2, pw - (int)(40 * S), row_h - 4, (int)fmaxf(2, 3 * S), kYellow);
        }
        const Col lc = !en ? kGrey : kWhite;
        std::string label = upper(it.label);
        if (it.type == IT_ACTION && s_confirm == i)
            label = it.id == ACT_RESTART ? "PRESS AGAIN TO RESTART" : "PRESS AGAIN TO EXIT";
        if (it.type == IT_SUBMENU) label += "  >";
        text(label.c_str(), (float)lx, base, row_px, s_confirm == i ? kYellow : lc, 0);

        char val[96] = "";
        if (it.type == IT_CHOICE) {
            snprintf(val, sizeof val, sel && en ? "<  %s  >" : "%s", it.choices[*it.value]);
            text(val, (float)rx, base, row_px, en ? (sel ? kYellow : kDim) : kGrey, 2);
        } else if (it.type == IT_SLIDER) {
            const int bw = (int)(260 * S), bh = (int)(14 * S);
            const int bx = rx - bw - (int)(110 * S), by = y + (row_h - bh) / 2;
            fill(bx, by, bw, bh, { 0.03f, 0.04f, 0.07f, 1 });
            fill(bx, by, bw * *it.value / 100, bh, en ? kYellow : kGrey);
            frame(bx - 1, by - 1, bw + 2, bh + 2, 1, { 0.45f, 0.50f, 0.60f, 1 });
            snprintf(val, sizeof val, "%d%%", *it.value);
            text(val, (float)rx, base, row_px, en ? (sel ? kYellow : kDim) : kGrey, 2);
        } else if (it.type == IT_BIND) {
            const bool cap = s_capture == it.id;
            if (cap) snprintf(val, sizeof val, s_page == PG_KEYS ? "PRESS A KEY  (ESC CANCELS)" : "PRESS A BUTTON");
            else if (s_page == PG_KEYS) snprintf(val, sizeof val, "%s", jj_vk_name(g_jj.key_bind[it.id]));
            else snprintf(val, sizeof val, "%s", jj_pad_input_names[g_jj.pad_bind[it.id]]);
            text(upper(val).c_str(), (float)rx, base, row_px, cap ? kYellow : (sel ? kYellow : kDim), 2);
        }
    }
    if (top > 0) text("^", px0 + pw - (int)(24 * S), py0 + head - (int)(2 * S), small_px, kDim, 1);
    if (top + rows < (int)items.size())
        text("v", px0 + pw - (int)(24 * S), py0 + head + rows * row_h + (int)(20 * S), small_px, kDim, 1);

    const char* hint = s_page == PG_MAIN
        ? "ENTER / A  SELECT     LEFT RIGHT  CHANGE     ESC / B  BACK     F2 / L3+R3  CLOSE"
        : "ENTER / A  REBIND     ESC / B  BACK";
    text(hint, C.w * 0.5f, py0 + ph - (int)(26 * S), small_px, kDim, 1);
}

static void draw_toast(void)
{
    const float S = (float)C.h / 1080.f;
    const int px = (int)(26 * S);
    const char* s = "PRESS F2 OR L3+R3 FOR SETTINGS";
    const int w = (int)text_width(s, px) + (int)(40 * S), h = (int)(52 * S);
    const int x = (int)(30 * S), y = C.h - h - (int)(30 * S);
    fill(x, y, w, h, { 0.09f, 0.11f, 0.17f, 0.85f });
    frame(x, y, w, h, (int)fmaxf(2, 3 * S), kYellow);
    text(s, (float)(x + (int)(20 * S)), y + h / 2 + px / 2 - (int)(3 * S), px, kWhite, 0);
}

int jj_menu_render(uint8_t* rgba, int w, int h, int pitch)
{
    const bool toast = s_toast_until > 1 && GetTickCount64() < s_toast_until;
    if (!s_open && !toast) return 0;
    if (!rgba) return 1;
    static int last_h = 0;
    if (h != last_h) { s_glyphs.clear(); last_h = h; }
    C = { rgba, w, h, pitch };
    if (s_open) draw_menu(); else draw_toast();
    return 1;
}

void jj_menu_init(void)
{
    if (!load_font(&s_font, "game/port/Jetpackia.ttf"))
        fprintf(stderr, "[jj] game font not found (run scripts\\prepare_game.ps1); using a system font\n");
    char win[MAX_PATH];
    GetWindowsDirectoryA(win, sizeof win);
    std::string fb = std::string(win) + "\\Fonts\\arialbd.ttf";
    load_font(&s_fallback, fb.c_str());
    build_items();
}

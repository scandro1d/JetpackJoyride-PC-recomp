/* Settings (settings.ini next to the game), the window (fullscreen, keys,
 * resize), the frame limiter, the safe-area remap, and the glue that starts
 * the rest of the port layer. */
#include "jj_port.h"
#include "port_extension.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "rsx_live_draw.h"
#include "rsx_dispatch.h"
extern "C" float cellaudio_master_gain;
extern "C" void (*cellgcm_guest_flip_hook)(void);   /* ps3recomp libgcm */   /* ps3recomp cellAudio: final-mix gain */
extern "C" void ps3_host_quit(const char* why);

/* ---------------------------------------------------------------------------
 * Tables
 * -----------------------------------------------------------------------*/
const char* const jj_button_names[JB_COUNT] = {
    "CROSS", "CIRCLE", "SQUARE", "TRIANGLE",
    "UP", "DOWN", "LEFT", "RIGHT",
    "L1", "R1", "L2", "R2", "L3", "R3",
    "START", "SELECT",
};
const uint16_t jj_button_masks[JB_COUNT] = {
    1u << 14, 1u << 13, 1u << 15, 1u << 12,   /* cross circle square triangle */
    1u << 4, 1u << 6, 1u << 7, 1u << 5,       /* up down left right */
    1u << 10, 1u << 11, 1u << 8, 1u << 9,     /* L1 R1 L2 R2 */
    1u << 1, 1u << 2,                         /* L3 R3 */
    1u << 3, 1u << 0,                         /* start select */
};
const char* const jj_pad_input_names[JP_COUNT] = {
    "NONE", "A", "B", "X", "Y",
    "D-PAD UP", "D-PAD DOWN", "D-PAD LEFT", "D-PAD RIGHT",
    "LB", "RB", "LT", "RT", "LEFT STICK", "RIGHT STICK",
    "START", "BACK",
};
const int jj_res_w[] = { 0, 1280, 1600, 1920, 2560, 2560, 3440, 3840 };
const int jj_res_h[] = { 0,  720,  900, 1080, 1080, 1440, 1440, 2160 };
const char* const jj_res_names[] = { "AUTO", "1280 X 720", "1600 X 900", "1920 X 1080",
    "2560 X 1080", "2560 X 1440", "3440 X 1440", "3840 X 2160" };
const int jj_res_count = (int)(sizeof jj_res_w / sizeof jj_res_w[0]);

JJSettings g_jj;
HWND g_jj_hwnd = NULL;

void jj_settings_default_keys(JJSettings* s)
{
    static const int keys[JB_COUNT] = {
        'Z', 'X', 'A', 'S',
        VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT,
        'Q', 'W', '1', '2', 'E', 'R',
        VK_RETURN, VK_BACK,
    };
    memcpy(s->key_bind, keys, sizeof keys);
    /* Space also flies: a one-button game wants the big key. */
}

void jj_settings_default_pad(JJSettings* s)
{
    static const int pad[JB_COUNT] = {
        JP_A, JP_B, JP_X, JP_Y,
        JP_DUP, JP_DDOWN, JP_DLEFT, JP_DRIGHT,
        JP_LB, JP_RB, JP_LT, JP_RT, JP_LS, JP_RS,
        JP_START, JP_BACK,
    };
    memcpy(s->pad_bind, pad, sizeof pad);
}

void jj_settings_defaults(JJSettings* s)
{
    memset(s, 0, sizeof *s);
    s->fullscreen = 1;
    s->aspect = ASPECT_16_9;
    s->full_frame = 1;
    s->vsync = 1;
    s->aa = AA_FXAA;
    s->sharpen = 25;
    s->crt = 0;
    s->crt_scanlines = 50;
    s->crt_curvature = 30;
    s->crt_mask = 30;
    s->game_volume = 100;
    s->menu_volume = 80;
    jj_settings_default_keys(s);
    jj_settings_default_pad(s);
}

/* ---------------------------------------------------------------------------
 * settings.ini
 * -----------------------------------------------------------------------*/
static const char* kIni = "settings.ini";

struct IniInt { const char* name; int* v; int lo, hi; };
static void ini_fields(IniInt* f, int* n)
{
    int i = 0;
    f[i++] = { "fullscreen",    &g_jj.fullscreen,    0, 1 };
    f[i++] = { "resolution",    &g_jj.resolution,    0, jj_res_count - 1 };
    f[i++] = { "aspect",        &g_jj.aspect,        0, ASPECT_COUNT - 1 };
    f[i++] = { "full_frame",    &g_jj.full_frame,    0, 1 };
    f[i++] = { "vsync",         &g_jj.vsync,         0, 1 };
    f[i++] = { "antialiasing",  &g_jj.aa,            0, AA_COUNT - 1 };
    f[i++] = { "sharpen",       &g_jj.sharpen,       0, 100 };
    f[i++] = { "crt",           &g_jj.crt,           0, 1 };
    f[i++] = { "crt_scanlines", &g_jj.crt_scanlines, 0, 100 };
    f[i++] = { "crt_curvature", &g_jj.crt_curvature, 0, 100 };
    f[i++] = { "crt_mask",      &g_jj.crt_mask,      0, 100 };
    f[i++] = { "game_volume",   &g_jj.game_volume,   0, 100 };
    f[i++] = { "menu_volume",   &g_jj.menu_volume,   0, 100 };
    *n = i;
}

void jj_settings_load(void)
{
    jj_settings_defaults(&g_jj);
    FILE* f = fopen(kIni, "r");
    if (!f) return;
    IniInt fields[32]; int nf; ini_fields(fields, &nf);
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char key[64]; int v;
        if (line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
        if (sscanf(line, " %63[^= ] = %d", key, &v) != 2) continue;
        for (int i = 0; i < nf; i++)
            if (!strcmp(key, fields[i].name)) {
                if (v < fields[i].lo) v = fields[i].lo;
                if (v > fields[i].hi) v = fields[i].hi;
                *fields[i].v = v;
            }
        for (int b = 0; b < JB_COUNT; b++) {
            char k[64];
            snprintf(k, sizeof k, "key_%s", jj_button_names[b]);
            if (!strcmp(key, k) && v >= 0 && v < 256) g_jj.key_bind[b] = v;
            snprintf(k, sizeof k, "pad_%s", jj_button_names[b]);
            if (!strcmp(key, k) && v >= 0 && v < JP_COUNT) g_jj.pad_bind[b] = v;
        }
    }
    fclose(f);
}

void jj_settings_save(void)
{
    FILE* f = fopen(kIni, "w");
    if (!f) return;
    fprintf(f, "# Jetpack Joyride settings (F2 or L3+R3 in game)\n[video]\n");
    IniInt fields[32]; int nf; ini_fields(fields, &nf);
    for (int i = 0; i < nf; i++) fprintf(f, "%s = %d\n", fields[i].name, *fields[i].v);
    fprintf(f, "\n[keyboard]  # Windows virtual-key codes\n");
    for (int b = 0; b < JB_COUNT; b++) fprintf(f, "key_%s = %d\n", jj_button_names[b], g_jj.key_bind[b]);
    fprintf(f, "\n[controller]\n");
    for (int b = 0; b < JB_COUNT; b++) fprintf(f, "pad_%s = %d\n", jj_button_names[b], g_jj.pad_bind[b]);
    fclose(f);
}

void jj_settings_apply(void)
{
    rsx_live_draw_set_sync_interval(g_jj.vsync ? 1u : 0u);
    /* Title music peaks near 0.9 but a run mixes to 3-4x full scale; the
     * mixer's limiter takes the rest, so 100% is a gain of 0.6. */
    cellaudio_master_gain = 0.6f * (float)g_jj.game_volume / 100.0f;
    jj_window_set_fullscreen(g_jj.fullscreen);
}

/* ---------------------------------------------------------------------------
 * Window: fullscreen, keys, resize
 * -----------------------------------------------------------------------*/
static WNDPROC s_prev_proc = NULL;
static RECT    s_windowed_rect;
static LONG    s_windowed_style = 0;
static int     s_is_fullscreen = 0;

/* The swap chain: the chosen resolution, or the window's size for AUTO.
 * When the two differ Windows stretches it to the window (the swap chain's
 * default scaling); jj_post.cpp keeps the picture's shape regardless. */
static void request_backbuffer_from_client(void)
{
    const int r = g_jj.resolution;
    if (r > 0 && r < jj_res_count) {
        rsx_live_draw_request_resize((u32)jj_res_w[r], (u32)jj_res_h[r]);
        return;
    }
    RECT rc;
    if (!GetClientRect(g_jj_hwnd, &rc)) return;
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w > 16 && h > 16) rsx_live_draw_request_resize((u32)w, (u32)h);
}

/* Windowed with a resolution chosen: the window's inside is that size, made
 * smaller (same shape) if it would not fit the screen, and centred on it. */
static void size_window_for_resolution(void)
{
    const int r = g_jj.resolution;
    if (!g_jj_hwnd || s_is_fullscreen || r <= 0 || r >= jj_res_count) return;
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoA(MonitorFromWindow(g_jj_hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    const LONG style = GetWindowLongA(g_jj_hwnd, GWL_STYLE), ex = GetWindowLongA(g_jj_hwnd, GWL_EXSTYLE);
    RECT frame = { 0, 0, 0, 0 };
    AdjustWindowRectEx(&frame, (DWORD)style, FALSE, (DWORD)ex);
    const int fw = frame.right - frame.left, fh = frame.bottom - frame.top;
    const int aw = mi.rcWork.right - mi.rcWork.left - fw, ah = mi.rcWork.bottom - mi.rcWork.top - fh;
    double s = 1.0;
    if (jj_res_w[r] > aw) s = (double)aw / jj_res_w[r];
    if (jj_res_h[r] * s > ah) s = (double)ah / jj_res_h[r];
    const int cw = (int)(jj_res_w[r] * s), ch = (int)(jj_res_h[r] * s);
    const int x = mi.rcWork.left + (aw - cw) / 2, y = mi.rcWork.top + (ah - ch) / 2;
    SetWindowPos(g_jj_hwnd, NULL, x, y, cw + fw, ch + fh, SWP_NOZORDER | SWP_NOOWNERZORDER);
}

void jj_window_apply_resolution(void)
{
    size_window_for_resolution();
    request_backbuffer_from_client();
}

void jj_window_set_fullscreen(int on)
{
    if (!g_jj_hwnd || on == s_is_fullscreen) return;
    if (on) {
        GetWindowRect(g_jj_hwnd, &s_windowed_rect);
        s_windowed_style = GetWindowLongA(g_jj_hwnd, GWL_STYLE);
        MONITORINFO mi = { sizeof mi };
        GetMonitorInfoA(MonitorFromWindow(g_jj_hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongA(g_jj_hwnd, GWL_STYLE, (s_windowed_style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(g_jj_hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    } else {
        SetWindowLongA(g_jj_hwnd, GWL_STYLE, s_windowed_style ? s_windowed_style : WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPos(g_jj_hwnd, NULL, s_windowed_rect.left, s_windowed_rect.top,
                     s_windowed_rect.right - s_windowed_rect.left,
                     s_windowed_rect.bottom - s_windowed_rect.top,
                     SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOOWNERZORDER);
    }
    s_is_fullscreen = on;
    size_window_for_resolution();
    request_backbuffer_from_client();
}

static LRESULT CALLBACK jj_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) request_backbuffer_from_client();
        break;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
        const int vk = (int)wp, repeat = (lp >> 30) & 1;
        if (getenv("JJ_KEYLOG")) fprintf(stderr, "[jj-key] vk 0x%02X repeat %d%c", vk, repeat, 10);
        /* Alt+Enter / F11: fullscreen. Swallowed so DXGI does not try its own. */
        if ((vk == VK_RETURN && (msg == WM_SYSKEYDOWN)) || (vk == VK_F11 && !repeat)) {
            if (!repeat) {
                g_jj.fullscreen = !g_jj.fullscreen;
                jj_window_set_fullscreen(g_jj.fullscreen);
                jj_settings_save();
            }
            return 0;
        }
        if (vk == VK_F2 && !repeat && !jj_menu_capturing()) { jj_menu_toggle(); return 0; }
        if (jj_menu_on_key(vk, 1, repeat)) return 0;
        if (msg == WM_SYSKEYDOWN && vk == VK_F10) return 0;   /* no menu-bar mode */
        break;
    }
    case WM_KEYUP: case WM_SYSKEYUP:
        if (jj_menu_on_key((int)wp, 0, 0)) return 0;
        break;
    case WM_SYSCHAR:
        if (wp == VK_RETURN) return 0;    /* no ding on Alt+Enter */
        break;
    }
    return CallWindowProcA(s_prev_proc, hwnd, msg, wp, lp);
}

void jj_window_init(HWND hwnd)
{
    g_jj_hwnd = hwnd;
    GetWindowRect(hwnd, &s_windowed_rect);
    s_windowed_style = GetWindowLongA(hwnd, GWL_STYLE);
    s_prev_proc = (WNDPROC)SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)jj_wndproc);
    jj_window_apply_resolution();
}

const char* jj_vk_name(int vk)
{
    static char buf[64];
    switch (vk) {
    case 0: return "NONE";
    case VK_UP: return "UP"; case VK_DOWN: return "DOWN";
    case VK_LEFT: return "LEFT"; case VK_RIGHT: return "RIGHT";
    case VK_RETURN: return "ENTER"; case VK_SPACE: return "SPACE";
    case VK_BACK: return "BACKSPACE"; case VK_TAB: return "TAB";
    case VK_SHIFT: case VK_LSHIFT: return "SHIFT"; case VK_RSHIFT: return "RIGHT SHIFT";
    case VK_CONTROL: case VK_LCONTROL: return "CTRL"; case VK_RCONTROL: return "RIGHT CTRL";
    case VK_MENU: case VK_LMENU: return "ALT"; case VK_RMENU: return "RIGHT ALT";
    case VK_ESCAPE: return "ESC";
    }
    UINT sc = MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC);
    LONG lp = (LONG)(sc << 16);
    if (vk == VK_INSERT || vk == VK_DELETE || vk == VK_HOME || vk == VK_END ||
        vk == VK_PRIOR || vk == VK_NEXT) lp |= 1 << 24;
    if (sc && GetKeyNameTextA(lp, buf, sizeof buf) > 0) {
        for (char* p = buf; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
        return buf;
    }
    snprintf(buf, sizeof buf, "KEY %d", vk);
    return buf;
}

/* ---------------------------------------------------------------------------
 * Frame limiter. Runs on the guest's own thread as it asks for a flip, so it
 * paces the game itself (as vsync does on a PS3); sleeping on the present
 * thread instead also held up the FIFO drain and halved the game's rate.
 * -----------------------------------------------------------------------*/
extern "C" int g_jj_sprite_clamp;

static int jj_disabled(int bit)
{
    static int m = -1;
    if (m < 0) { const char* e = getenv("JJ_DISABLE"); m = e ? atoi(e) : 0; }
    return (m & bit) != 0;
}

extern "C" void jj_frame_limit(void)
{
    if (jj_disabled(1)) return;
    static LARGE_INTEGER freq = {0}, next = {0};
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    /* Fixed at 60: the game steps its simulation once per frame, so a
     * higher rate runs it faster. */
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    const long long period = freq.QuadPart / 60;
    if (next.QuadPart == 0 || now.QuadPart - next.QuadPart > period * 4) next = now;
    for (;;) {
        QueryPerformanceCounter(&now);
        const long long left = next.QuadPart - now.QuadPart;
        if (left <= 0) break;
        const long long ms = left * 1000 / freq.QuadPart;
        if (ms >= 2) Sleep((DWORD)(ms - 1)); else YieldProcessor();
    }
    next.QuadPart += period;
}

/* ---------------------------------------------------------------------------
 * Full frame: the game draws into a 90% TV safe area (viewport 96,54
 * 1728x972 of 1920x1080) and leaves the rest black. Widen those viewport and
 * scissor writes to the whole target so it renders edge to edge, natively.
 * -----------------------------------------------------------------------*/
static float s_vp_tx = 0, s_vp_ty = 0;
static float f32_of(u32 v) { float f; memcpy(&f, &v, 4); return f; }
static u32 u32_of(float f) { u32 v; memcpy(&v, &f, 4); return v; }
static int near_(float a, float b) { return fabsf(a - b) < 0.75f; }

static u32 jj_reg_filter(u32 method, u32 arg)
{
    static int log = -1;
    if (log < 0) log = getenv("JJ_VPLOG") ? 1 : 0;
    if (log && (method == 0x0A00 || method == 0x0A04 || method == 0x08C0 || method == 0x08C4 ||
                (method >= 0x0A20 && method < 0x0A40))) {
        static u32 seen[64]; static int n = 0;
        int dup = 0;
        for (int i = 0; i < n; i++) if (seen[i] == (method ^ (arg * 2654435761u))) dup = 1;
        if (!dup && n < 64) {
            seen[n++] = method ^ (arg * 2654435761u);
            if (method >= 0x0A20) fprintf(stderr, "[vp] %04X = %g\n", method, f32_of(arg));
            else fprintf(stderr, "[vp] %04X = %u,%u\n", method, arg & 0xFFFF, arg >> 16);
        }
    }
    if (!g_jj.full_frame) return arg;
    switch (method) {
    case 0x0A00: case 0x08C0:   /* x | w << 16 */
        if ((arg & 0xFFFF) == 96 && (arg >> 16) == 1728) return 1920u << 16;
        break;
    case 0x0A04: case 0x08C4:
        if ((arg & 0xFFFF) == 54 && (arg >> 16) == 972) return 1080u << 16;
        break;
    case 0x0A20: s_vp_tx = f32_of(arg); break;
    case 0x0A24: s_vp_ty = f32_of(arg); break;
    case 0x0A30:
        if (near_(f32_of(arg), 864.f) && near_(s_vp_tx, 960.f)) return u32_of(960.f);
        break;
    case 0x0A34: {
        const float s = f32_of(arg);
        if (near_(fabsf(s), 486.f) && near_(s_vp_ty, 540.f)) return u32_of(s < 0 ? -540.f : 540.f);
        break;
    }
    }
    return arg;
}

/* ---------------------------------------------------------------------------
 * Restart / exit
 * -----------------------------------------------------------------------*/
void jj_restart_game(void)
{
    jj_settings_save();
    char exe[MAX_PATH];
    GetModuleFileNameA(NULL, exe, sizeof exe);
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    char* cmd = _strdup(GetCommandLineA());
    if (CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    free(cmd);
    fflush(NULL);
    TerminateProcess(GetCurrentProcess(), 0);
}

void jj_exit_game(void)
{
    jj_settings_save();
    ps3_host_quit("exit from settings menu");
}

/* ---------------------------------------------------------------------------
 * Startup
 * -----------------------------------------------------------------------*/
/* main.cpp calls this once the window and the live-draw engine are up, on the
 * frame-clock thread that owns the window. */
extern "C" void jj_port_window_ready(void* hwnd)
{
    jj_window_init((HWND)hwnd);
    jj_post_init();
    jj_sound_init();
    jj_menu_init();
    jj_settings_apply();
}

static void jj_prepare(const char*)
{
    jj_settings_load();
    jj_settings_save();          /* writes the file with defaults the first time */
    if (!jj_disabled(4)) rsx_dsp_reg_filter = jj_reg_filter;
    /* The frame cap runs on the guest's thread as it flips (see jj_frame_limit). */
    if (!jj_disabled(1)) cellgcm_guest_flip_hook = jj_frame_limit;
    if (!jj_disabled(2)) jj_input_init();
    if (!jj_disabled(16)) jj_shop_init();
    if (!jj_disabled(32)) g_jj_sprite_clamp = 1;   /* see jj_post.cpp */
}

static void jj_poll(void) { if (!jj_disabled(8)) jj_menu_poll(); }

static const PortExtensionCallbacks kCallbacks = { jj_prepare, nullptr, jj_poll, nullptr };
static int s_registered = port_extension_register(&kCallbacks);

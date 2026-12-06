/* Input: builds the game's pad 0 report from the keyboard and the first
 * XInput controller through the user's bindings (cellPad port-0 hook), and
 * hides all input from the game while the settings menu is open. */
#include "jj_port.h"
#include <xinput.h>
#include <string.h>
#include <stdlib.h>

#include "cellPad.h"

typedef DWORD (WINAPI *xi_get_state_fn)(DWORD, XINPUT_STATE*);
static xi_get_state_fn s_xi_get = NULL;
static volatile LONG s_pad_slot = -1;       /* last slot that answered */
static ULONGLONG s_next_scan = 0;

static void xinput_load(void)
{
    const char* dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    for (const char* d : dlls) {
        HMODULE m = LoadLibraryA(d);
        if (m) { s_xi_get = (xi_get_state_fn)(void (*)(void))GetProcAddress(m, "XInputGetState"); if (s_xi_get) return; }
    }
}

/* Reads the first connected controller. An empty slot costs ~140 us per
 * query, so empty slots are only rescanned every second. */
static int read_xinput(XINPUT_STATE* st)
{
    if (!s_xi_get) return 0;
    LONG slot = s_pad_slot;
    if (slot >= 0) {
        memset(st, 0, sizeof *st);
        if (s_xi_get((DWORD)slot, st) == ERROR_SUCCESS) return 1;
        s_pad_slot = -1;
    }
    const ULONGLONG now = GetTickCount64();
    if (now < s_next_scan) return 0;
    s_next_scan = now + 1000;
    for (DWORD i = 0; i < 4; i++) {
        memset(st, 0, sizeof *st);
        if (s_xi_get(i, st) == ERROR_SUCCESS) { s_pad_slot = (LONG)i; return 1; }
    }
    return 0;
}

static uint32_t pad_inputs(const XINPUT_GAMEPAD* gp)
{
    uint32_t in = 0;
    const WORD b = gp->wButtons;
    if (b & XINPUT_GAMEPAD_A) in |= 1u << JP_A;
    if (b & XINPUT_GAMEPAD_B) in |= 1u << JP_B;
    if (b & XINPUT_GAMEPAD_X) in |= 1u << JP_X;
    if (b & XINPUT_GAMEPAD_Y) in |= 1u << JP_Y;
    if (b & XINPUT_GAMEPAD_DPAD_UP) in |= 1u << JP_DUP;
    if (b & XINPUT_GAMEPAD_DPAD_DOWN) in |= 1u << JP_DDOWN;
    if (b & XINPUT_GAMEPAD_DPAD_LEFT) in |= 1u << JP_DLEFT;
    if (b & XINPUT_GAMEPAD_DPAD_RIGHT) in |= 1u << JP_DRIGHT;
    if (b & XINPUT_GAMEPAD_LEFT_SHOULDER) in |= 1u << JP_LB;
    if (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) in |= 1u << JP_RB;
    if (gp->bLeftTrigger > 60) in |= 1u << JP_LT;
    if (gp->bRightTrigger > 60) in |= 1u << JP_RT;
    if (b & XINPUT_GAMEPAD_LEFT_THUMB) in |= 1u << JP_LS;
    if (b & XINPUT_GAMEPAD_RIGHT_THUMB) in |= 1u << JP_RS;
    if (b & XINPUT_GAMEPAD_START) in |= 1u << JP_START;
    if (b & XINPUT_GAMEPAD_BACK) in |= 1u << JP_BACK;
    return in;
}

static float stick_f(short v, short dz)
{
    if (v > -dz && v < dz) return 0.f;
    float f = v < 0 ? (float)(v + dz) / (32768.f - dz) : (float)(v - dz) / (32767.f - dz);
    return f < -1.f ? -1.f : f > 1.f ? 1.f : f;
}

void jj_input_read_pad(JJPadRaw* out)
{
    XINPUT_STATE st;
    memset(out, 0, sizeof *out);
    if (!read_xinput(&st)) return;
    out->connected = 1;
    out->inputs = pad_inputs(&st.Gamepad);
    out->lx = stick_f(st.Gamepad.sThumbLX, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
    out->ly = stick_f(st.Gamepad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
}

static u8 stick_u8(short raw, short dz)
{
    if (raw > -dz && raw < dz) return 128;
    int v = 128 + raw / 256;
    return (u8)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* PS3 Y is down-positive: reflect about 128 (centre stays 128, not 127). */
static u8 stick_inv(u8 v) { return v == 0 ? 255 : (u8)(256 - v); }

/* Set while the menu is up, and held until every input is released after it
 * closes, so the button that closed it does not reach the game. */
static volatile LONG s_block = 0;

static void jj_pad_hook(cellpad_host_report* r)
{
    /* PAD_FILE (scripted test input) arrives through the backends: keep it. */
    static const int keep = getenv("PAD_FILE") ? 1 : 0;
    u16 btns = keep ? r->buttons : 0;
    u16 kbtns = 0;                       /* keyboard bindings */
    const int focused = g_jj_hwnd && GetForegroundWindow() == g_jj_hwnd;
    if (focused)
        for (int b = 0; b < JB_COUNT; b++) {
            const int vk = g_jj.key_bind[b];
            if (vk && (GetAsyncKeyState(vk) & 0x8000)) kbtns |= jj_button_masks[b];
        }
    u8 lx = 128, ly = 128, rx = 128, ry = 128, l2 = 0, r2 = 0;
    XINPUT_STATE st;
    const int pad = read_xinput(&st);
    if (pad) {
        const uint32_t in = pad_inputs(&st.Gamepad);
        for (int b = 0; b < JB_COUNT; b++) {
            const int p = g_jj.pad_bind[b];
            if (p > JP_NONE && p < JP_COUNT && (in & (1u << p))) btns |= jj_button_masks[b];
        }
        lx = stick_u8(st.Gamepad.sThumbLX, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
        ly = stick_inv(stick_u8(st.Gamepad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE));
        rx = stick_u8(st.Gamepad.sThumbRX, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
        ry = stick_inv(stick_u8(st.Gamepad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE));
    }
    /* Keys only press their bound buttons. (They used to push the left stick
     * as well, and so did the controller's d-pad through this path: menus that
     * read both the d-pad and the stick took one press as two.) */
    btns |= kbtns;
    if (btns & jj_button_masks[JB_L2]) l2 = 255;
    if (btns & jj_button_masks[JB_R2]) r2 = 255;
    if (pad) {
        if (st.Gamepad.bLeftTrigger > l2 && g_jj.pad_bind[JB_L2] == JP_LT) l2 = st.Gamepad.bLeftTrigger;
        if (st.Gamepad.bRightTrigger > r2 && g_jj.pad_bind[JB_R2] == JP_RT) r2 = st.Gamepad.bRightTrigger;
    }

    if (jj_menu_open()) s_block = 1;
    if (s_block) {
        const int any = btns || (lx < 64 || lx > 192 || ly < 64 || ly > 192);
        if (!jj_menu_open() && !any) s_block = 0;
        btns = 0; lx = ly = rx = ry = 128; l2 = r2 = 0;
    }

    r->connected = 1;
    r->buttons = btns;
    r->lx = lx; r->ly = ly; r->rx = rx; r->ry = ry;
    r->l2 = l2; r->r2 = r2;
}

void jj_input_init(void)
{
    /* Every cellPadGetData returns a report (len > 0). By default a second
     * read inside one 4 ms host poll gets len = 0, "nothing new"; the game
     * then keeps the previous report's just-pressed edge, so when it read
     * twice in one frame a single menu press moved two steps. The game reads
     * once a frame and has no drain-until-empty loop, so always-fresh is
     * safe here. */
    if (!getenv("PAD_ALWAYS_CHANGE")) _putenv("PAD_ALWAYS_CHANGE=1");
    xinput_load();
    cellpad_port0_hook = jj_pad_hook;
}

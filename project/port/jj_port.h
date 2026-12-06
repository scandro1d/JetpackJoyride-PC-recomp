/* Jetpack Joyride PC port layer: settings, post-processing, settings menu,
 * input rebinding. Everything here runs on the host frame-clock thread (the
 * one that owns the window and presents), except the cellPad hook, which the
 * guest's pad reads call. */
#pragma once
#include <stdint.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

/* ---- PS3 buttons that can be rebound (index into the binding tables) ---- */
enum JJButton {
    JB_CROSS, JB_CIRCLE, JB_SQUARE, JB_TRIANGLE,
    JB_UP, JB_DOWN, JB_LEFT, JB_RIGHT,
    JB_L1, JB_R1, JB_L2, JB_R2, JB_L3, JB_R3,
    JB_START, JB_SELECT,
    JB_COUNT
};
extern const char* const jj_button_names[JB_COUNT];
extern const uint16_t    jj_button_masks[JB_COUNT];   /* CELL_PAD_CTRL_* */

/* Controller inputs a PS3 button can be bound to (XInput). */
enum JJPadInput {
    JP_NONE,
    JP_A, JP_B, JP_X, JP_Y,
    JP_DUP, JP_DDOWN, JP_DLEFT, JP_DRIGHT,
    JP_LB, JP_RB, JP_LT, JP_RT, JP_LS, JP_RS,
    JP_START, JP_BACK,
    JP_COUNT
};
extern const char* const jj_pad_input_names[JP_COUNT];

/* ---- Settings ---- */
enum { ASPECT_16_9, ASPECT_16_10, ASPECT_STRETCH, ASPECT_COUNT };
enum { AA_OFF, AA_FXAA, AA_COUNT };

struct JJSettings {
    int fullscreen;          /* 0 windowed, 1 borderless fullscreen */
    int resolution;          /* into jj_res_w/h; 0 = the window's own size */
    int aspect;              /* ASPECT_* */
    int full_frame;          /* 1: draw edge to edge (no TV safe-area border) */
    int vsync;
    int aa;                  /* AA_* */
    int sharpen;             /* 0..100 */
    int crt;                 /* 0/1 */
    int crt_scanlines;       /* 0..100 */
    int crt_curvature;       /* 0..100 */
    int crt_mask;            /* 0..100 */
    int game_volume;         /* 0..100, the game's own music and effects */
    int menu_volume;         /* 0..100, click sound */
    int key_bind[JB_COUNT];  /* Windows virtual-key code, 0 = unbound */
    int pad_bind[JB_COUNT];  /* JJPadInput */
};
extern JJSettings g_jj;
/* Output resolutions (the swap chain). The game itself draws 1920x1080; this
 * is the size it is scaled to. Index 0, AUTO, follows the window. */
extern const int  jj_res_w[], jj_res_h[];
extern const char* const jj_res_names[];
extern const int  jj_res_count;

void jj_settings_defaults(JJSettings* s);
void jj_settings_default_keys(JJSettings* s);
void jj_settings_default_pad(JJSettings* s);
void jj_settings_load(void);
void jj_settings_save(void);
/* Applies whatever a settings change affects (vsync, fullscreen...). */
void jj_settings_apply(void);

/* ---- Window ---- */
extern HWND g_jj_hwnd;
void jj_window_init(HWND hwnd);
void jj_window_set_fullscreen(int on);
void jj_window_apply_resolution(void);   /* window size + swap chain for g_jj.resolution */
const char* jj_vk_name(int vk);

/* ---- Menu (jj_menu.cpp) ---- */
void jj_menu_init(void);
int  jj_menu_open(void);            /* nonzero while the menu is showing */
void jj_menu_toggle(void);
void jj_menu_poll(void);            /* frame-clock thread, each pass */
int  jj_menu_on_key(int vk, int down, int repeat);   /* window thread; 1 = eaten */
/* Draws the menu into an RGBA (premultiplied) canvas. Returns 0 if hidden. */
int  jj_menu_render(uint8_t* rgba, int w, int h, int pitch);
int  jj_menu_dirty(void);
int  jj_menu_capturing(void);       /* waiting for a key/button to bind */

/* ---- Input (jj_input.cpp) ---- */
void jj_input_init(void);
void jj_shop_init(void);           /* OUT OF ORDER for the store/online buttons (jj_shop.cpp) */
/* Raw controller state for the menu (XInput slot of the first pad found). */
struct JJPadRaw { int connected; uint32_t inputs; /* bit per JJPadInput */ float lx, ly; };
void jj_input_read_pad(JJPadRaw* out);

/* ---- Sound ---- */
void jj_sound_init(void);
void jj_sound_play(int which);      /* 0 select, 1 scroll, 2 back */

/* ---- Post-processing (jj_post.cpp) ---- */
void jj_post_init(void);

/* ---- Game control ---- */
void jj_restart_game(void);
void jj_exit_game(void);

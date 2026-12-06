/* Store and online features that cannot work in this port (PSN, leaderboards,
 * Facebook), marked as such.
 *
 * The Stash: the GET COINS tile reads OUT OF ORDER in red (its icon is greyed
 * in the pak by tools/patch_jet_pak.py) and the cursor passes over it (see
 * func_0021F040 below). The Stash draws each tile's label in
 * func_0021BC10: it looks the label up in the SHOP_TAB_NAME_1..8 pointer table
 * (0x00B10B24) at byte offset r28, copies the shared label colour into a
 * 4-byte ARGB on the stack and draws it through a virtual call returning to
 * 0x0021CB30, with r6 pointing at that colour. GET COINS is SHOP_TAB_NAME_8,
 * offset 28.
 *
 * Title menu (built by func_00258910): LEADERBOARDS, GET COINS and FACEBOOK
 * cannot be reached -- patches/insn_patches.json re-points four neighbour
 * loads in its navigation (func_0025C538), switched on by
 * g_jj_menu_skip_dead -- and their labels read OUT OF ORDER in red. Each
 * label is set through a virtual call (r4 the text, r6 the ARGB colour)
 * returning to the addresses below. */
#include "jj_port.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ppu_recomp.h"

extern "C" void (*ps3_icall_hook)(ppu_context* ctx);
extern "C" int g_jj_menu_skip_dead;
int g_jj_menu_skip_dead = 0;

static const uint32_t kStashLabelDraw = 0x0021CB30;
static const uint64_t kGetCoinsSlot = 28;               /* SHOP_TAB_NAME_8 * 4 */
static const uint32_t kMenuLabelSets[] = { 0x00259A3C, 0x00259C2C, 0x00259E0C };

/* "OUT OF ORDER" has to be in guest memory. It goes over one of the game's
 * Facebook image URLs in .rodata, which nothing uses here. */
static const uint32_t kSpareString = 0x00A13C68;
static const char kSpareWas[] = "http://www.bigant.com/72653623/Facebook_00.png";
static const char kOutOfOrder[] = "OUT OF ORDER";
/* The S.A.M. Mystery Reward's price reads "N/A" (it was a PSN product): its
 * prizes are free here (tools/patch_jet_pak.py), so patches/insn_patches.json
 * re-points that "N/A" (func_00230D64, 0x00231318) at "UNLOCKED", 16 bytes
 * into the same spare string, written on the first indirect call. */
static const uint32_t kUnlockedAt = kSpareString + 16;
static const char kUnlocked[] = "UNLOCKED";

static int spare_string_ready(void)
{
    static int state = 0;                               /* 0 unset, 1 ok, -1 refused */
    if (state) return state > 0;
    char buf[sizeof kSpareWas];
    for (size_t i = 0; i < sizeof buf; i++) buf[i] = (char)vm_read8(kSpareString + i);
    if (memcmp(buf, kSpareWas, sizeof kSpareWas) != 0 &&
        memcmp(buf, kOutOfOrder, sizeof kOutOfOrder) != 0) {
        printf("[jj_shop] spare string not found at %08X; labels left as they are\n", kSpareString);
        state = -1;
        return 0;
    }
    for (size_t i = 0; i < sizeof kOutOfOrder; i++) vm_write8(kSpareString + i, (uint8_t)kOutOfOrder[i]);
    for (size_t i = 0; i < sizeof kUnlocked; i++) vm_write8(kUnlockedAt + i, (uint8_t)kUnlocked[i]);
    state = 1;
    return 1;
}

/* An expanded shop row draws its BUY button (func_0023F020) only if the
 * item's virtual +0x2C, called returning to 0x0023F72C with r3 the item,
 * says so. The S.A.M. Mystery Reward's button cannot buy anything here, so
 * for the row whose price (std::string at item+0x108) reads UNLOCKED the
 * call goes to 0x00010400 (li r3,0; blr) instead and the button is left out. */
static const uint32_t kShowBuyCall = 0x0023F72C;
static const uint32_t kReturnZero = 0x00010400;

static int price_is_unlocked(uint32_t item)
{
    const uint32_t str = item + 0x108;   /* text +4 (inline below 16), capacity +0x18 */
    const uint32_t p = vm_read32(str + 0x18) < 0x10 ? str + 4 : vm_read32(str + 4);
    for (uint32_t i = 0; i < sizeof kUnlocked; i++)
        if (vm_read8(p + i) != (uint8_t)kUnlocked[i]) return 0;
    return 1;
}

static void jj_icall_hook(ppu_context* ctx)
{
    const uint32_t ret = (uint32_t)ctx->lr;
    static const int log = getenv("JJ_SHOPLOG") ? 1 : 0;
    spare_string_ready();                              /* also writes UNLOCKED */
    if (ret == kShowBuyCall && g_jj_menu_skip_dead && price_is_unlocked((uint32_t)ctx->gpr[3])) {
        ctx->ctr = kReturnZero;
        return;
    }
    if (ret == kStashLabelDraw) {
        if (ctx->gpr[28] != kGetCoinsSlot) return;
        const uint32_t col = (uint32_t)ctx->gpr[6];
        if (g_jj_menu_skip_dead && spare_string_ready()) {
            ctx->gpr[4] = kSpareString;                 /* OUT OF ORDER, red */
            vm_write8(col + 1, 0xE8); vm_write8(col + 2, 0x30); vm_write8(col + 3, 0x30);
            return;
        }
        /* A, R, G, B bytes: R, G, B to half brightness (a grey, like the
         * greyed icon), alpha kept. */
        for (int i = 1; i < 4; i++) vm_write8(col + i, (uint8_t)(vm_read8(col + i) / 2));
        return;
    }
    for (uint32_t site : kMenuLabelSets) {
        if (ret != site) continue;
        if (log) {
            char s[24] = {0};
            for (int i = 0; i < 23; i++) { s[i] = (char)vm_read8((uint32_t)ctx->gpr[4] + i); if (!s[i]) break; }
            printf("[jj_shop] menu label %08X text '%s' colour %08X\n", ret, s, vm_read32((uint32_t)ctx->gpr[6]));
        }
        if (!g_jj_menu_skip_dead || !spare_string_ready()) return;
        ctx->gpr[4] = kSpareString;
        const uint32_t col = (uint32_t)ctx->gpr[6];        /* ARGB: a strong red */
        vm_write8(col + 1, 0xE8); vm_write8(col + 2, 0x30); vm_write8(col + 3, 0x30);
        return;
    }
}

/* The Stash's tile navigation, in place of the lifted func_0021F040 (lifted
 * functions are weak). Same as the game's: eight tiles at menu+0x1E4 in a 4x2
 * grid, the selected one flagged at tile+0xB9; left/right/up/down (pad
 * buttons 6/7/4/5, polled through func_000748B4 on the pad object at
 * 0x00B6F4AC) move with wrap-around. The one change: a move that lands on
 * GET COINS (tile 7) takes one more step the same way, so left/right pass
 * over it and up/down from the tile above it stay put. */
void func_000748B4(ppu_context* ctx);
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);

static int stash_pressed(ppu_context* ctx, int button, uint32_t ret)
{
    ctx->gpr[3] = 0x00B6F4AC;
    ctx->gpr[4] = (uint64_t)button;
    ctx->lr = ret;
    func_000748B4(ctx);
    while (g_trampoline_fn) { void (*f)(void*) = g_trampoline_fn; g_trampoline_fn = 0; f(ctx); }
    return (int32_t)ctx->gpr[3] != 0;
}

void func_0021F040(ppu_context* ctx)
{
    const uint32_t menu = (uint32_t)ctx->gpr[3];
    const uint64_t lr = ctx->lr, sp = ctx->gpr[1];
    /* A frame of the game's size, so the callee's saves land where they did. */
    ctx->gpr[1] = sp - 0xB0;
    vm_write64((uint32_t)ctx->gpr[1], sp);
    vm_write64((uint32_t)ctx->gpr[1] + 0xC0, lr);

    for (int cur = 0; cur < 8; cur++) {
        const uint32_t tile = vm_read32(menu + 0x1E4 + 4 * cur);
        if (!vm_read8(tile + 0xB9)) continue;
        int col = cur % 4, row = cur / 4, dc = 0, dr = 0;
        if (stash_pressed(ctx, 6, 0x0021F0C8)) dc = -1;
        else if (stash_pressed(ctx, 7, 0x0021F0F4)) dc = +1;
        if (stash_pressed(ctx, 4, 0x0021F11C)) dr = -1;
        else if (stash_pressed(ctx, 5, 0x0021F148)) dr = +1;
        for (int step = 0; step < 2; step++) {
            col = (col + dc + 4) % 4;
            row = (row + dr + 2) % 2;
            if (!(g_jj_menu_skip_dead && row * 4 + col == 7)) break;
        }
        int next = row * 4 + col;
        if (g_jj_menu_skip_dead && next == 7) next = cur;
        if (next != cur) {
            vm_write8(tile + 0xB9, 0);
            vm_write8(vm_read32(menu + 0x1E4 + 4 * next) + 0xB9, 1);
        }
        break;
    }
    ctx->gpr[1] = sp;
    ctx->lr = lr;
}

void jj_shop_init(void)
{
    g_jj_menu_skip_dead = 1;
    ps3_icall_hook = jj_icall_hook;
}

/* The menu's sound effects: the game's own UI sounds (game/port/*.msf, pulled
 * from sound.pak by tools/extract_port_assets.py). MSF holding ATRAC3, decoded
 * once at start with the ATRAC3 decoder ps3recomp links for cellAtrac, then
 * played through PlaySound from an in-memory WAV. */
#include "jj_port.h"
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "../../ps3recomp/third_party/at3_standalone/at3_decoders.h"

struct Sfx {
    std::vector<float>   pcm;       /* mono or interleaved stereo */
    int                  channels = 0, rate = 48000;
    std::vector<uint8_t> wav;       /* built for wav_volume */
    int                  wav_volume = -1;
};
static Sfx s_sfx[3];

static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static bool decode_msf(const char* path, Sfx* out)
{
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    std::vector<uint8_t> d;
    fseek(f, 0, SEEK_END); d.resize((size_t)ftell(f)); fseek(f, 0, SEEK_SET);
    const bool ok = fread(d.data(), 1, d.size(), f) == d.size();
    fclose(f);
    if (!ok || d.size() < 0x40 || memcmp(d.data(), "MSF", 3)) return false;
    const uint32_t codec = be32(&d[4]), ch = be32(&d[8]), size = be32(&d[12]), rate = be32(&d[16]);
    /* 4/5/6 = ATRAC3 at 0x60/0x98/0xC0 bytes per channel per frame. */
    if (codec < 4 || codec > 6 || ch < 1 || ch > 2) return false;
    static const int per_ch[] = { 0x60, 0x98, 0xC0 };
    int block = per_ch[codec - 4] * (int)ch;
    uint8_t extra[14] = { 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0 };
    if (ch == 2 && codec == 4) { extra[6] = 1; extra[8] = 1; }   /* LP2 is joint stereo */
    ATRAC3Context* ctx = atrac3_alloc((int)ch, &block, extra, sizeof extra);
    if (!ctx) return false;
    out->channels = (int)ch; out->rate = (int)(rate ? rate : 48000);
    std::vector<float> l(4096), r(4096);
    const size_t end = 0x40 + (size < d.size() - 0x40 ? size : d.size() - 0x40);
    for (size_t pos = 0x40; pos + (size_t)block <= end; pos += (size_t)block) {
        float* planes[2] = { l.data(), r.data() };
        int n = 0;
        if (atrac3_decode_frame(ctx, planes, &n, &d[pos], block) < 0) break;
        for (int i = 0; i < n; i++) {
            out->pcm.push_back(l[i]);
            if (ch == 2) out->pcm.push_back(r[i]);
        }
    }
    atrac3_free(ctx);
    return !out->pcm.empty();
}

static void build_wav(Sfx* s, int volume)
{
    const uint32_t frames = (uint32_t)(s->pcm.size() / (size_t)s->channels);
    const uint32_t bytes = frames * (uint32_t)s->channels * 2;
    s->wav.assign(44 + bytes, 0);
    uint8_t* w = s->wav.data();
    auto put32 = [](uint8_t* p, uint32_t v) { memcpy(p, &v, 4); };
    auto put16 = [](uint8_t* p, uint16_t v) { memcpy(p, &v, 2); };
    memcpy(w, "RIFF", 4); put32(w + 4, 36 + bytes); memcpy(w + 8, "WAVEfmt ", 8);
    put32(w + 16, 16); put16(w + 20, 1); put16(w + 22, (uint16_t)s->channels);
    put32(w + 24, (uint32_t)s->rate); put32(w + 28, (uint32_t)(s->rate * s->channels * 2));
    put16(w + 32, (uint16_t)(s->channels * 2)); put16(w + 34, 16);
    memcpy(w + 36, "data", 4); put32(w + 40, bytes);
    int16_t* o = (int16_t*)(w + 44);
    const float g = (float)volume / 100.f;
    for (size_t i = 0; i < s->pcm.size(); i++) {
        float v = s->pcm[i] * g * 32767.f;
        o[i] = (int16_t)(v > 32767.f ? 32767 : v < -32768.f ? -32768 : (int)v);
    }
    s->wav_volume = volume;
}

void jj_sound_init(void)
{
    const char* files[3] = { "game/port/ui_select.msf", "game/port/ui_scroll.msf", "game/port/ui_back.msf" };
    for (int i = 0; i < 3; i++)
        if (!decode_msf(files[i], &s_sfx[i]))
            fprintf(stderr, "[jj] menu sound %s not loaded (run scripts\\prepare_game.ps1)\n", files[i]);
}

void jj_sound_play(int which)
{
    if (which < 0 || which > 2) return;
    Sfx* s = &s_sfx[which];
    if (s->pcm.empty() && which != 0) s = &s_sfx[0];   /* fall back to the click */
    if (s->pcm.empty() || g_jj.menu_volume <= 0) return;
    if (s->wav_volume != g_jj.menu_volume) {
        PlaySoundA(NULL, NULL, 0);          /* the old buffer may still be playing */
        build_wav(s, g_jj.menu_volume);
    }
    PlaySoundA((LPCSTR)s->wav.data(), NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

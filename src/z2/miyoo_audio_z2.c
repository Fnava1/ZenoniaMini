#include "audio/miyoo_audio.h"

#include <SDL/SDL.h>
#include <SDL/SDL_mixer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SOUND_SLOTS 74

typedef struct {
    int s_id;
    const char *path;
} Z2SoundEntry;

/* Exact R.raw.sXXX table from Zenonia 2.apk resources.arsc (0x7f050000..0x7f050049) */
static const Z2SoundEntry g_sound_table[MAX_SOUND_SLOTS] = {
    {   0, "res/bc9.wav" }, {   1, "res/bc8.wav" }, {   2, "res/bc7.wav" }, {   3, "res/bc6.wav" },
    {   4, "res/bc5.wav" }, {   5, "res/bc4.wav" }, {   6, "res/bc3.wav" }, {   7, "res/bc2.wav" },
    {   8, "res/bc1.wav" }, {   9, "res/bc.wav"  }, {  10, "res/Lz8.wav" }, {  11, "res/Lz7.wav" },
    {  12, "res/Lz6.wav" }, {  13, "res/Lz5.wav" }, {  14, "res/Lz4.wav" }, {  15, "res/Lz3.wav" },
    {  16, "res/Lz2.wav" }, {  17, "res/Lz1.wav" }, {  18, "res/Lz.wav"  }, {  20, "res/7T2.wav" },
    {  22, "res/7T1.wav" }, {  23, "res/7T.wav"  }, {  33, "res/r-6.wav" }, {  34, "res/r-5.wav" },
    {  35, "res/r-4.wav" }, {  36, "res/r-3.wav" }, {  37, "res/r-2.wav" }, {  38, "res/r-1.wav" },
    {  39, "res/r-.wav"  }, {  40, "res/bf9.wav" }, {  41, "res/bf8.wav" }, {  42, "res/bf7.wav" },
    {  43, "res/bf6.wav" }, {  44, "res/bf5.wav" }, {  45, "res/bf4.wav" }, {  46, "res/bf3.wav" },
    {  47, "res/bf2.wav" }, {  48, "res/bf1.wav" }, {  49, "res/bf.wav"  }, {  50, "res/L-9.wav" },
    {  51, "res/L-8.wav" }, {  52, "res/L-7.wav" }, {  53, "res/L-6.wav" }, {  54, "res/L-5.wav" },
    {  55, "res/L-4.wav" }, {  56, "res/L-3.wav" }, {  57, "res/L-2.wav" }, {  58, "res/L-1.wav" },
    {  59, "res/L-.wav"  }, {  60, "res/7e8.wav" }, {  61, "res/7e7.wav" }, {  62, "res/7e6.wav" },
    {  63, "res/7e5.wav" }, {  64, "res/7e4.wav" }, {  65, "res/7e3.wav" }, {  66, "res/7e2.wav" },
    {  67, "res/7e1.wav" }, {  68, "res/7e.wav"  }, { 100, "res/jh7.wav" }, { 101, "res/jh6.wav" },
    { 102, "res/jh5.wav" }, { 103, "res/jh4.wav" }, { 104, "res/jh3.wav" }, { 105, "res/jh2.wav" },
    { 106, "res/jh1.wav" }, { 108, "res/jh.wav"  }, { 110, "res/zB6.wav" }, { 111, "res/zB5.wav" },
    { 113, "res/zB4.wav" }, { 114, "res/zB3.wav" }, { 115, "res/zB2.wav" }, { 116, "res/zB1.wav" },
    { 119, "res/zB.wav"  }, { 120, "res/Dh.wav"  }
};

static ApkArchive *g_apk = NULL;
static int g_audio_ready = 0;
static Mix_Chunk *g_chunks[MAX_SOUND_SLOTS];
static int g_bgm_channel = -1;
static int g_bgm_slot = -1;

static int resolve_sound_slot(int sound_id) {
    if (sound_id >= 0x7f050000 && sound_id < 0x7f050000 + MAX_SOUND_SLOTS) {
        return sound_id - 0x7f050000;
    }
    for (int i = 0; i < MAX_SOUND_SLOTS; i++) {
        if (g_sound_table[i].s_id == sound_id) {
            return i;
        }
    }
    return -1;
}

int miyoo_audio_init(ApkArchive *apk) {
    g_apk = apk;
    memset(g_chunks, 0, sizeof(g_chunks));

    if (SDL_Init(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "[miyoo_audio_z2] SDL_Init(AUDIO) failed: %s\n", SDL_GetError());
        return -1;
    }
    int freq = 44100;
    if (Mix_OpenAudio(freq, AUDIO_S16SYS, 2, 2048) != 0) {
        freq = 48000;
        if (Mix_OpenAudio(freq, AUDIO_S16SYS, 2, 2048) != 0) {
            fprintf(stderr, "[miyoo_audio_z2] Mix_OpenAudio failed: %s\n", Mix_GetError());
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            return -1;
        }
    }
    Mix_AllocateChannels(16);
    Mix_ReserveChannels(1); /* channel 0 reserved for looping BGM */
    g_audio_ready = 1;
    fprintf(stderr, "[miyoo_audio_z2] Initialized SDL_mixer %dHz stereo (%d WAV slots)\n",
            freq, MAX_SOUND_SLOTS);
    return 0;
}

void miyoo_audio_stop_bgm(void) {
    if (!g_audio_ready) return;
    if (g_bgm_channel >= 0) {
        Mix_HaltChannel(g_bgm_channel);
    }
    g_bgm_channel = -1;
    g_bgm_slot = -1;
}

void miyoo_audio_stop_all(void) {
    if (!g_audio_ready) return;
    for (int ch = 1; ch < 16; ch++) {
        Mix_HaltChannel(ch);
    }
}

void miyoo_audio_shutdown(void) {
    if (!g_audio_ready) return;
    miyoo_audio_stop_bgm();
    miyoo_audio_stop_all();
    for (int i = 0; i < MAX_SOUND_SLOTS; i++) {
        if (g_chunks[i]) {
            Mix_FreeChunk(g_chunks[i]);
            g_chunks[i] = NULL;
        }
    }
    Mix_CloseAudio();
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    SDL_Quit();
    g_audio_ready = 0;
    g_apk = NULL;
}

void miyoo_audio_play(int sound_id, int vol, int loop) {
    if (!g_audio_ready || !g_apk) return;

    int slot = resolve_sound_slot(sound_id);
    if (slot < 0 || slot >= MAX_SOUND_SLOTS) {
        fprintf(stderr, "[miyoo_audio_z2] Unknown sound_id=%d (0x%x) loop=%d\n",
                sound_id, (unsigned)sound_id, loop);
        return;
    }

    if (!g_chunks[slot]) {
        void *buf = NULL;
        size_t sz = 0;
        if (apk_read_file(g_apk, g_sound_table[slot].path, &buf, &sz) == 0 && buf && sz > 0) {
            SDL_RWops *rw = SDL_RWFromConstMem(buf, (int)sz);
            if (rw) {
                g_chunks[slot] = Mix_LoadWAV_RW(rw, 1);
            }
            free(buf);
        }
        if (!g_chunks[slot]) {
            fprintf(stderr, "[miyoo_audio_z2] Failed to load %s\n", g_sound_table[slot].path);
            return;
        }
    }

    int sdl_vol = (vol * MIX_MAX_VOLUME) / 100;
    if (sdl_vol < 0) sdl_vol = 0;
    if (sdl_vol > MIX_MAX_VOLUME) sdl_vol = MIX_MAX_VOLUME;
    Mix_VolumeChunk(g_chunks[slot], sdl_vol);

    int is_bgm = (loop != 0 || g_sound_table[slot].s_id >= 100);
    if (is_bgm) {
        if (g_bgm_slot == slot && g_bgm_channel >= 0 && Mix_Playing(g_bgm_channel)) {
            return;
        }
        miyoo_audio_stop_bgm();
        g_bgm_channel = Mix_PlayChannel(0, g_chunks[slot], loop ? -1 : 0);
        g_bgm_slot = (g_bgm_channel >= 0) ? slot : -1;
    } else {
        Mix_PlayChannel(-1, g_chunks[slot], 0);
    }
}

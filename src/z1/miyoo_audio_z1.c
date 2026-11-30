#include "audio/miyoo_audio.h"

#include <SDL/SDL.h>
#include <SDL/SDL_mixer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SOUND_SLOTS 51

static const char *const g_sound_paths[MAX_SOUND_SLOTS] = {
    "res/w2.wav", "res/nL.wav", "res/9v.wav", "res/MP.wav",
    "res/JT.wav", "res/fF.wav", "res/Zn.wav", "res/fj.wav",
    "res/u7.wav", "res/S-.wav", "res/7E.wav", "res/dc.wav",
    "res/0d.wav", "res/SJ.wav", "res/gB.wav", "res/NU.wav",
    "res/rV.wav", "res/ro.wav", "res/QO.wav", "res/xk.wav",
    "res/db.wav", "res/sj.wav", "res/ho.wav", "res/fa.wav",
    "res/-X.wav", "res/YT.wav", "res/nw.wav", "res/an.wav",
    "res/PW.wav", "res/Q1.wav", "res/3g.wav", "res/iX.wav",
    "res/WO.wav", "res/YO.wav", "res/rw.wav", "res/q2.wav",
    "res/u6.wav", "res/Qy.wav", "res/uF.wav", "res/h2.wav",
    "res/7v.wav", "res/zX.wav", "res/1R.wav", "res/6z.wav",
    "res/8p.wav", "res/xJ.wav", "res/0G.wav", "res/Nw.wav",
    "res/4y.wav", "res/nF.wav", "res/2-.wav"
};

static ApkArchive *g_apk = NULL;
static int g_audio_ready = 0;
static Mix_Chunk *g_chunks[MAX_SOUND_SLOTS];
static int g_bgm_channel = -1;
static int g_bgm_id = -1;

int miyoo_audio_init(ApkArchive *apk) {
    g_apk = apk;
    memset(g_chunks, 0, sizeof(g_chunks));

    if (SDL_Init(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "[miyoo_audio_z1] SDL_Init(AUDIO) failed: %s\n", SDL_GetError());
        return -1;
    }
    int freq = 44100;
    if (Mix_OpenAudio(freq, AUDIO_S16SYS, 2, 2048) != 0) {
        freq = 48000;
        if (Mix_OpenAudio(freq, AUDIO_S16SYS, 2, 2048) != 0) {
            fprintf(stderr, "[miyoo_audio_z1] Mix_OpenAudio failed: %s\n", Mix_GetError());
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            return -1;
        }
    }
    Mix_AllocateChannels(16);
    Mix_ReserveChannels(1); /* channel 0 reserved for looping BGM */
    g_audio_ready = 1;
    fprintf(stderr, "[miyoo_audio_z1] Initialized SDL_mixer %dHz stereo (51 WAV slots)\n", freq);
    return 0;
}

void miyoo_audio_stop_bgm(void) {
    if (!g_audio_ready) return;
    if (g_bgm_channel >= 0) {
        Mix_HaltChannel(g_bgm_channel);
    }
    g_bgm_channel = -1;
    g_bgm_id = -1;
}

void miyoo_audio_stop_all(void) {
    if (!g_audio_ready) return;
    /* Only halt SFX channels (1..15); channel 0 is reserved for BGM (stopped via ForcedStopBGM) */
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
    if (sound_id >= 0x7f050000 && sound_id < 0x7f050000 + MAX_SOUND_SLOTS) {
        sound_id -= 0x7f050000;
    } else if (sound_id >= 100 && sound_id <= 108) {
        /* Z1 BGM IDs 100..108 map to the 9 BGM WAVs at slots 42..50 */
        sound_id = 42 + (sound_id - 100);
    }
    if (sound_id < 0 || sound_id >= MAX_SOUND_SLOTS) {
        fprintf(stderr, "[miyoo_audio_z1] Unknown sound_id=%d (0x%x) loop=%d\n",
                sound_id, sound_id, loop);
        return;
    }

    int sdl_vol = (vol * MIX_MAX_VOLUME) / 100;
    if (sdl_vol < 0) sdl_vol = 0;
    if (sdl_vol > MIX_MAX_VOLUME) sdl_vol = MIX_MAX_VOLUME;

    if (!g_chunks[sound_id]) {
        void *buf = NULL;
        size_t sz = 0;
        if (apk_read_file(g_apk, g_sound_paths[sound_id], &buf, &sz) == 0) {
            SDL_RWops *rw = SDL_RWFromConstMem(buf, (int)sz);
            g_chunks[sound_id] = Mix_LoadWAV_RW(rw, 1);
            free(buf);
            if (!g_chunks[sound_id]) {
                fprintf(stderr, "[miyoo_audio_z1] Mix_LoadWAV_RW(%s) failed: %s\n",
                        g_sound_paths[sound_id], Mix_GetError());
            }
        }
    }
    if (!g_chunks[sound_id]) return;

    if (loop) {
        if (g_bgm_id == sound_id && g_bgm_channel >= 0 && Mix_Playing(g_bgm_channel)) {
            Mix_Volume(g_bgm_channel, sdl_vol);
            return;
        }
        if (g_bgm_channel >= 0) {
            Mix_HaltChannel(g_bgm_channel);
        }
        Mix_Volume(0, sdl_vol);
        g_bgm_channel = Mix_PlayChannel(0, g_chunks[sound_id], -1);
        g_bgm_id = sound_id;
        fprintf(stderr, "[miyoo_audio_z1] Playing BGM #%d (%s, vol=%d)\n",
                sound_id, g_sound_paths[sound_id], sdl_vol);
    } else {
        Mix_VolumeChunk(g_chunks[sound_id], sdl_vol);
        Mix_PlayChannel(-1, g_chunks[sound_id], 0);
    }
}

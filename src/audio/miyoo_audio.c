#include "audio/miyoo_audio.h"

#include <SDL/SDL.h>
#include <SDL/SDL_mixer.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SOUND_SLOTS 76

static const char *const g_sound_paths[MAX_SOUND_SLOTS] = {
    "res/Db9.mp3", "res/Db8.mp3", "res/Db7.mp3", "res/Db6.mp3",
    "res/Db5.mp3", "res/Db4.mp3", "res/Db3.mp3", "res/Db2.mp3",
    "res/Db1.mp3", "res/Db.mp3",  "res/z67.mp3", "res/z66.mp3",
    "res/z65.mp3", "res/z64.mp3", "res/z63.mp3", "res/z62.mp3",
    "res/z61.mp3", "res/z6.mp3",  "res/ja8.mp3", "res/ja7.mp3",
    "res/ja6.mp3", "res/ja5.mp3", "res/ja4.mp3", "res/ja3.mp3",
    "res/ja2.mp3", "res/ja1.mp3", "res/ja.mp3",  "res/T28.mp3",
    "res/T27.mp3", "res/T26.mp3", "res/T25.mp3", "res/T24.mp3",
    "res/T23.mp3", "res/T22.mp3", "res/T21.mp3", "res/T2.mp3",
    "res/DW4.mp3", "res/DW3.mp3", "res/DW2.mp3", "res/DW1.mp3",
    "res/DW.mp3",  "res/z14.mp3", "res/z13.mp3", "res/z12.mp3",
    "res/z11.mp3", "res/z1.mp3",  "res/jV4.mp3", "res/jV3.mp3",
    "res/jV2.mp3", "res/jV1.mp3", "res/jV.mp3",  "res/T14.mp3",
    "res/T13.mp3", "res/T12.mp3", "res/T11.mp3", "res/T1.mp3",
    "res/DV1.mp3", "res/DV.mp3",  "res/z01.mp3", "res/z0.mp3",
    "res/LZ9.mp3", "res/LZ8.mp3", "res/LZ7.mp3", "res/LZ6.mp3",
    "res/LZ5.mp3", "res/LZ4.mp3", "res/LZ3.mp3", "res/LZ2.mp3",
    "res/LZ1.mp3", "res/LZ.mp3",  "res/bZ5.mp3", "res/bZ4.mp3",
    "res/bZ3.mp3", "res/bZ2.mp3", "res/bZ1.mp3", "res/bZ.mp3"
};

static ApkArchive *g_apk = NULL;
static int g_audio_ready = 0;
static Mix_Music *g_bgm = NULL;
static void *g_bgm_buf = NULL;
static int g_bgm_id = -1;
static Mix_Chunk *g_sfx[MAX_SOUND_SLOTS];
static uint8_t *g_sfx_pcm[MAX_SOUND_SLOTS];

/* Minimal libmad ABI (0.15.1b) loaded via dlopen("libmad.so.0") for MP3 SFX */
typedef struct {
    unsigned int samplerate;
    unsigned short channels;
    unsigned short length;
    int samples[2][1152];
} MadPcm;

typedef int (*mad_input_fn)(void *data, void *stream);
typedef int (*mad_output_fn)(void *data, const void *header, const MadPcm *pcm);
typedef void (*mad_decoder_init_fn)(void *dec, void *data, mad_input_fn in_cb,
                                    void *hdr_cb, void *flt_cb, mad_output_fn out_cb,
                                    void *err_cb, void *msg_cb);
typedef int (*mad_decoder_run_fn)(void *dec, int mode);
typedef int (*mad_decoder_finish_fn)(void *dec);
typedef void (*mad_stream_buffer_fn)(void *stream, const unsigned char *buf, unsigned long len);

static void *g_libmad = NULL;
static mad_decoder_init_fn p_mad_decoder_init = NULL;
static mad_decoder_run_fn p_mad_decoder_run = NULL;
static mad_decoder_finish_fn p_mad_decoder_finish = NULL;
static mad_stream_buffer_fn p_mad_stream_buffer = NULL;

typedef struct {
    const uint8_t *mp3;
    size_t mp3_len;
    int fed;
    int16_t *pcm;
    size_t pcm_samples; /* number of int16_t values */
    size_t pcm_cap;
} SfxDecodeCtx;

static int sfx_mad_input(void *data, void *stream) {
    SfxDecodeCtx *ctx = (SfxDecodeCtx *)data;
    if (ctx->fed) return 0x0010; /* MAD_FLOW_STOP */
    ctx->fed = 1;
    p_mad_stream_buffer(stream, ctx->mp3, (unsigned long)ctx->mp3_len);
    return 0; /* MAD_FLOW_CONTINUE */
}

static int16_t mad_scale_s16(int sample) {
    /* MAD_F_FRACBITS == 28; round to 16-bit signed */
    sample += (1 << 12);
    if (sample >= (1 << 28)) sample = (1 << 28) - 1;
    if (sample < -(1 << 28)) sample = -(1 << 28);
    return (int16_t)(sample >> 13);
}

static int sfx_mad_output(void *data, const void *header, const MadPcm *pcm) {
    (void)header;
    SfxDecodeCtx *ctx = (SfxDecodeCtx *)data;
    int rep = 1;
    if (pcm->samplerate > 0 && pcm->samplerate <= 24000) rep = 2;
    if (pcm->samplerate > 0 && pcm->samplerate <= 12000) rep = 4;

    size_t need = ctx->pcm_samples + (size_t)pcm->length * (size_t)rep * 2;
    if (need > ctx->pcm_cap) {
        size_t ncap = ctx->pcm_cap ? ctx->pcm_cap * 2 : 16384;
        while (ncap < need) ncap *= 2;
        int16_t *np = (int16_t *)realloc(ctx->pcm, ncap * sizeof(int16_t));
        if (!np) return 0x0010;
        ctx->pcm = np;
        ctx->pcm_cap = ncap;
    }

    for (unsigned short i = 0; i < pcm->length; i++) {
        int16_t l = mad_scale_s16(pcm->samples[0][i]);
        int16_t r = (pcm->channels > 1) ? mad_scale_s16(pcm->samples[1][i]) : l;
        for (int k = 0; k < rep; k++) {
            ctx->pcm[ctx->pcm_samples++] = l;
            ctx->pcm[ctx->pcm_samples++] = r;
        }
    }
    return 0; /* MAD_FLOW_CONTINUE */
}

static Mix_Chunk *decode_mp3_to_chunk(const uint8_t *mp3, size_t sz, uint8_t **out_pcm) {
    if (!p_mad_decoder_init || !p_mad_decoder_run ||
        !p_mad_decoder_finish || !p_mad_stream_buffer) {
        return NULL;
    }
    uint8_t dec[4096];
    memset(dec, 0, sizeof(dec));
    SfxDecodeCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.mp3 = mp3;
    ctx.mp3_len = sz;

    p_mad_decoder_init(dec, &ctx, sfx_mad_input, NULL, NULL, sfx_mad_output, NULL, NULL);
    p_mad_decoder_run(dec, 0 /* MAD_DECODER_MODE_SYNC */);
    p_mad_decoder_finish(dec);

    if (!ctx.pcm || ctx.pcm_samples == 0) {
        free(ctx.pcm);
        return NULL;
    }
    *out_pcm = (uint8_t *)ctx.pcm;
    return Mix_QuickLoad_RAW((Uint8 *)ctx.pcm, (Uint32)(ctx.pcm_samples * sizeof(int16_t)));
}

int miyoo_audio_init(ApkArchive *apk) {
    g_apk = apk;
    memset(g_sfx, 0, sizeof(g_sfx));

    if (SDL_Init(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "[miyoo_audio] SDL_Init(AUDIO) failed: %s\n", SDL_GetError());
        return -1;
    }
    Mix_Init(MIX_INIT_MP3);
    int freq = 44100;
    if (Mix_OpenAudio(freq, AUDIO_S16SYS, 2, 2048) != 0) {
        freq = 48000;
        if (Mix_OpenAudio(freq, AUDIO_S16SYS, 2, 2048) != 0) {
            fprintf(stderr, "[miyoo_audio] Mix_OpenAudio failed: %s\n", Mix_GetError());
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            return -1;
        }
    }
    Mix_AllocateChannels(16);
    g_libmad = dlopen("libmad.so.0", RTLD_LAZY);
    if (g_libmad) {
        p_mad_decoder_init = (mad_decoder_init_fn)dlsym(g_libmad, "mad_decoder_init");
        p_mad_decoder_run = (mad_decoder_run_fn)dlsym(g_libmad, "mad_decoder_run");
        p_mad_decoder_finish = (mad_decoder_finish_fn)dlsym(g_libmad, "mad_decoder_finish");
        p_mad_stream_buffer = (mad_stream_buffer_fn)dlsym(g_libmad, "mad_stream_buffer");
    }
    g_audio_ready = 1;
    fprintf(stderr, "[miyoo_audio] Initialized SDL_mixer %dHz stereo (chunk=2048, libmad=%s)\n",
            freq, p_mad_decoder_init ? "OK" : "missing");
    return 0;
}

void miyoo_audio_stop_all(void) {
    if (!g_audio_ready) return;
    Mix_HaltChannel(-1);
    Mix_HaltMusic();
    if (g_bgm) {
        Mix_FreeMusic(g_bgm);
        g_bgm = NULL;
    }
    free(g_bgm_buf);
    g_bgm_buf = NULL;
    g_bgm_id = -1;
}

void miyoo_audio_shutdown(void) {
    if (!g_audio_ready) return;
    miyoo_audio_stop_all();
    for (int i = 0; i < MAX_SOUND_SLOTS; i++) {
        if (g_sfx[i]) {
            Mix_FreeChunk(g_sfx[i]);
            g_sfx[i] = NULL;
        }
        free(g_sfx_pcm[i]);
        g_sfx_pcm[i] = NULL;
    }
    if (g_libmad) {
        dlclose(g_libmad);
        g_libmad = NULL;
    }
    Mix_CloseAudio();
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    SDL_Quit();
    g_audio_ready = 0;
    g_apk = NULL;
}

void miyoo_audio_play(int sound_id, int vol, int loop) {
    if (!g_audio_ready || !g_apk) return;
    if (sound_id < 0 || sound_id >= MAX_SOUND_SLOTS) return;

    int sdl_vol = (vol * MIX_MAX_VOLUME) / 100;
    if (sdl_vol < 0) sdl_vol = 0;
    if (sdl_vol > MIX_MAX_VOLUME) sdl_vol = MIX_MAX_VOLUME;

    if (loop) {
        if (g_bgm_id == sound_id && Mix_PlayingMusic()) {
            Mix_VolumeMusic(sdl_vol);
            return;
        }
        Mix_HaltMusic();
        if (g_bgm) {
            Mix_FreeMusic(g_bgm);
            g_bgm = NULL;
        }
        free(g_bgm_buf);
        g_bgm_buf = NULL;

        size_t sz = 0;
        if (apk_read_file(g_apk, g_sound_paths[sound_id], &g_bgm_buf, &sz) != 0) {
            return;
        }
        SDL_RWops *rw = SDL_RWFromConstMem(g_bgm_buf, (int)sz);
        g_bgm = Mix_LoadMUS_RW(rw);
        if (g_bgm) {
            g_bgm_id = sound_id;
            Mix_VolumeMusic(sdl_vol);
            Mix_PlayMusic(g_bgm, -1);
            fprintf(stderr, "[miyoo_audio] Playing BGM %s (vol=%d)\n", g_sound_paths[sound_id], sdl_vol);
        } else {
            fprintf(stderr, "[miyoo_audio] Mix_LoadMUS_RW(%s) failed: %s\n", g_sound_paths[sound_id], Mix_GetError());
        }
        return;
    }

    if (!g_sfx[sound_id]) {
        void *buf = NULL;
        size_t sz = 0;
        if (apk_read_file(g_apk, g_sound_paths[sound_id], &buf, &sz) == 0) {
            g_sfx[sound_id] = decode_mp3_to_chunk((const uint8_t *)buf, sz, &g_sfx_pcm[sound_id]);
            free(buf);
        }
    }
    if (g_sfx[sound_id]) {
        Mix_VolumeChunk(g_sfx[sound_id], sdl_vol);
        Mix_PlayChannel(-1, g_sfx[sound_id], 0);
    }
}

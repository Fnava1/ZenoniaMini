#include "audio/miyoo_audio.h"

#include <stdio.h>

int miyoo_audio_init(ApkArchive *apk) {
    (void)apk;
    fprintf(stderr, "[miyoo_audio_z1] Stub init (WAV table pending Phase 3)\n");
    return 0;
}

void miyoo_audio_shutdown(void) {
}

void miyoo_audio_play(int sound_id, int vol, int loop) {
    (void)sound_id;
    (void)vol;
    (void)loop;
}

void miyoo_audio_stop_all(void) {
}

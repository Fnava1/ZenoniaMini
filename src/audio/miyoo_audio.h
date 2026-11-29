#ifndef MIYOO_AUDIO_H
#define MIYOO_AUDIO_H

#include "apk/apk_reader.h"

int miyoo_audio_init(ApkArchive *apk);
void miyoo_audio_shutdown(void);
void miyoo_audio_play(int sound_id, int vol, int loop);
void miyoo_audio_stop_all(void);

#endif /* MIYOO_AUDIO_H */

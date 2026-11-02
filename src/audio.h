#ifndef MARBLE_AUDIO_H
#define MARBLE_AUDIO_H

#include "native_game.h"

typedef struct NativeAudio NativeAudio;

NativeAudio *native_audio_create(void);
void native_audio_update(NativeAudio *audio, const NativeGame *game);
void native_audio_destroy(NativeAudio *audio);

#endif

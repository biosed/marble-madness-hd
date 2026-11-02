#ifndef MARBLE_AUDIO_H
#define MARBLE_AUDIO_H

#include "native_game.h"

typedef struct NativeAudio NativeAudio;

NativeAudio *native_audio_create(void);
void native_audio_update(NativeAudio *audio, const NativeGame *game);
void native_audio_destroy(NativeAudio *audio);

/* Rebuilds the mix for a device channel count; updates call this on their own
 * when the device changes. Returns the channel count now in use. */
int native_audio_set_device_channels(NativeAudio *audio, int device_channels);

#endif

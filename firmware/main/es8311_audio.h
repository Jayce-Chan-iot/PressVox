#ifndef ES8311_AUDIO_H
#define ES8311_AUDIO_H

#include <stdint.h>

typedef void (*audio_frame_cb_t)(const uint8_t *pcm, int len, void *user_data);

void es8311_init(audio_frame_cb_t cb, void *user_data);
void es8311_deinit(void);
void audio_capture_task(void *arg);

#endif

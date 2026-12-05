#ifndef FASTFIVE_AUDIO_WIN32_H
#define FASTFIVE_AUDIO_WIN32_H

#include <stdint.h>

int  audio_win32_min_buf_size(int sample_rate, int channel_cfg, int audio_fmt);
int  audio_win32_open(int stream_type, int sample_rate, int channel_cfg, int audio_fmt, int buf_bytes, int mode);
void audio_win32_play(void);
void audio_win32_pause(void);
void audio_win32_stop(void);
void audio_win32_release(void);
int  audio_win32_get_play_state(void);
int  audio_win32_write(const uint8_t *pcm, int offset, int size_bytes);

#endif /* FASTFIVE_AUDIO_WIN32_H */

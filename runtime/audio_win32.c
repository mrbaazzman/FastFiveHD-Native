/*
 * WinMM waveOut streaming backend backing android/media/AudioTrack calls from vox::DriverAndroid.
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio_win32.h"

#define AUDIO_POOL_SLOTS 8
#define AUDIO_MAX_BYTES  65536

static int g_play_state = 1; /* 1=STOPPED, 2=PAUSED, 3=PLAYING */
static int g_rate = 44100;
static int g_channels = 2;

#ifdef _WIN32
static CRITICAL_SECTION g_aud_cs;
static INIT_ONCE g_aud_once = INIT_ONCE_STATIC_INIT;
static int g_muted = 0;
static volatile LONG g_audio_closing = 0;
static uint32_t g_audio_gen = 0;
static BOOL CALLBACK init_aud_once(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&g_aud_cs);
    g_muted = (getenv("ASPHALT7_MUTE") != NULL) ? 1 : 0;
    return TRUE;
}
static inline void aud_lock(void) {
    InitOnceExecuteOnce(&g_aud_once, init_aud_once, NULL, NULL);
    EnterCriticalSection(&g_aud_cs);
}
static inline void aud_unlock(void) { LeaveCriticalSection(&g_aud_cs); }

static HWAVEOUT g_wave = NULL;
static WAVEHDR  g_hdrs[AUDIO_POOL_SLOTS];
static uint8_t *g_bufs[AUDIO_POOL_SLOTS];
static int      g_buf_cap = 0;
static int      g_next_slot = 0;

static void close_wave_locked(void) {
    g_audio_gen++;
    if (g_wave) {
        waveOutReset(g_wave);
        for (int i = 0; i < AUDIO_POOL_SLOTS; i++) {
            if (g_hdrs[i].dwFlags & WHDR_PREPARED) {
                waveOutUnprepareHeader(g_wave, &g_hdrs[i], sizeof(WAVEHDR));
            }
            free(g_bufs[i]);
            g_bufs[i] = NULL;
            memset(&g_hdrs[i], 0, sizeof(WAVEHDR));
        }
        waveOutClose(g_wave);
        g_wave = NULL;
    }
    g_buf_cap = 0;
    g_next_slot = 0;
    g_play_state = 1;
}
#else
static inline void aud_lock(void) {}
static inline void aud_unlock(void) {}
#endif

int audio_win32_min_buf_size(int sample_rate, int channel_cfg, int audio_fmt) {
    (void)channel_cfg; (void)audio_fmt;
    if (sample_rate <= 0) sample_rate = 44100;
    /* Return >= 4096 frames * 4 bytes so vox::DriverAndroid selects 1024-frame callbacks */
    return 16384;
}

int audio_win32_open(int stream_type, int sample_rate, int channel_cfg, int audio_fmt, int buf_bytes, int mode) {
    (void)stream_type; (void)audio_fmt; (void)mode;
    aud_lock();
#ifdef _WIN32
    InterlockedExchange(&g_audio_closing, 0);
    close_wave_locked();
#endif
    g_rate = (sample_rate >= 8000 && sample_rate <= 96000) ? sample_rate : 44100;
    g_channels = (channel_cfg == 4) ? 1 : 2; /* CHANNEL_OUT_MONO = 4, STEREO = 12 */
#ifdef _WIN32
    WAVEFORMATEX wf;
    memset(&wf, 0, sizeof(wf));
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = (WORD)g_channels;
    wf.nSamplesPerSec = (DWORD)g_rate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = (WORD)(g_channels * 2);
    wf.nAvgBytesPerSec = (DWORD)g_rate * wf.nBlockAlign;

    MMRESULT res = waveOutOpen(&g_wave, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL);
    if (res != MMSYSERR_NOERROR || !g_wave) {
        fprintf(stderr, "audio: waveOutOpen(%d Hz, %d ch) failed (mm=%u)\n", g_rate, g_channels, (unsigned)res);
        g_wave = NULL;
    } else {
        int cap = buf_bytes > 4096 ? buf_bytes : 4096;
        if (cap > AUDIO_MAX_BYTES) cap = AUDIO_MAX_BYTES;
        g_buf_cap = cap;
        for (int i = 0; i < AUDIO_POOL_SLOTS; i++) {
            g_bufs[i] = (uint8_t *)calloc(1, (size_t)cap);
            memset(&g_hdrs[i], 0, sizeof(WAVEHDR));
            g_hdrs[i].lpData = (LPSTR)g_bufs[i];
            g_hdrs[i].dwBufferLength = (DWORD)cap;
            waveOutPrepareHeader(g_wave, &g_hdrs[i], sizeof(WAVEHDR));
        }
        fprintf(stderr, "audio: WinMM waveOut ready (%d Hz, %d ch, pool=%dx%d B)\n",
                g_rate, g_channels, AUDIO_POOL_SLOTS, cap);
    }
#else
    (void)buf_bytes;
#endif
    g_play_state = 1;
    aud_unlock();
    return 1;
}

void audio_win32_play(void) {
    aud_lock();
#ifdef _WIN32
    if (g_wave) waveOutRestart(g_wave);
#endif
    g_play_state = 3;
    aud_unlock();
}

void audio_win32_pause(void) {
    aud_lock();
#ifdef _WIN32
    if (g_wave) waveOutPause(g_wave);
#endif
    g_play_state = 2;
    aud_unlock();
}

void audio_win32_stop(void) {
    aud_lock();
#ifdef _WIN32
    if (g_wave) waveOutReset(g_wave);
#endif
    g_play_state = 1;
    aud_unlock();
}

void audio_win32_release(void) {
#ifdef _WIN32
    InterlockedExchange(&g_audio_closing, 1);
#endif
    aud_lock();
#ifdef _WIN32
    close_wave_locked();
#endif
    aud_unlock();
}

int audio_win32_get_play_state(void) { return g_play_state; }

int audio_win32_write(const uint8_t *pcm, int offset, int size_bytes) {
    if (!pcm || size_bytes <= 0) return 0;
#ifdef _WIN32
    aud_lock();
    if (g_muted || !g_wave || g_buf_cap <= 0 || InterlockedCompareExchange(&g_audio_closing, 0, 0) != 0) {
        int rate = g_rate;
        int ch = g_channels;
        int closing = (InterlockedCompareExchange(&g_audio_closing, 0, 0) != 0);
        aud_unlock();
        if (!closing) {
            Sleep((DWORD)((size_bytes * 1000) / (rate * ch * 2 + 1)));
        }
        return size_bytes;
    }

    uint32_t gen = g_audio_gen;
    int pos = 0;
    while (pos < size_bytes) {
        if (InterlockedCompareExchange(&g_audio_closing, 0, 0) != 0 || !g_wave || g_audio_gen != gen || g_buf_cap <= 0) {
            break;
        }
        int chunk = size_bytes - pos;
        if (chunk > g_buf_cap) chunk = g_buf_cap;

        int slot = g_next_slot;
        int wait_ms = 0;
        while ((g_hdrs[slot].dwFlags & WHDR_INQUEUE) && wait_ms < 250) {
            aud_unlock();
            Sleep(2);
            aud_lock();
            wait_ms += 2;
            if (InterlockedCompareExchange(&g_audio_closing, 0, 0) != 0 || !g_wave || g_audio_gen != gen) {
                aud_unlock();
                return pos;
            }
        }
        if (g_hdrs[slot].dwFlags & WHDR_INQUEUE) {
            aud_unlock();
            return pos;
        }
        if (!g_bufs[slot]) {
            aud_unlock();
            return pos;
        }
        memcpy(g_bufs[slot], pcm + offset + pos, (size_t)chunk);
        g_hdrs[slot].dwBufferLength = (DWORD)chunk;
        waveOutWrite(g_wave, &g_hdrs[slot], sizeof(WAVEHDR));
        g_next_slot = (slot + 1) % AUDIO_POOL_SLOTS;
        pos += chunk;
    }
    aud_unlock();
    return size_bytes;
#else
    (void)offset;
    return size_bytes;
#endif
}

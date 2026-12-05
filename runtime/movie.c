/*
 * Intro MP4 playback over ANGLE GLES2 using Windows Media Foundation + WinMM waveOut.
 * Strictly read-only access to GloftF5HP/res/LOGO_Gameloft_480x800.mp4.
 */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <objbase.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "movie.h"
#include "platform.h"

#ifndef APIENTRY
#define APIENTRY __stdcall
#endif

typedef void (APIENTRY *PFN_glGenTextures)(int32_t, uint32_t *);
typedef void (APIENTRY *PFN_glDeleteTextures)(int32_t, const uint32_t *);
typedef void (APIENTRY *PFN_glBindTexture)(uint32_t, uint32_t);
typedef void (APIENTRY *PFN_glTexParameteri)(uint32_t, uint32_t, int32_t);
typedef void (APIENTRY *PFN_glTexImage2D)(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void *);
typedef void (APIENTRY *PFN_glTexSubImage2D)(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void *);
typedef uint32_t (APIENTRY *PFN_glCreateShader)(uint32_t);
typedef void (APIENTRY *PFN_glShaderSource)(uint32_t, int32_t, const char *const *, const int32_t *);
typedef void (APIENTRY *PFN_glCompileShader)(uint32_t);
typedef uint32_t (APIENTRY *PFN_glCreateProgram)(void);
typedef void (APIENTRY *PFN_glAttachShader)(uint32_t, uint32_t);
typedef void (APIENTRY *PFN_glLinkProgram)(uint32_t);
typedef void (APIENTRY *PFN_glUseProgram)(uint32_t);
typedef void (APIENTRY *PFN_glDeleteProgram)(uint32_t);
typedef void (APIENTRY *PFN_glDeleteShader)(uint32_t);
typedef int32_t (APIENTRY *PFN_glGetAttribLocation)(uint32_t, const char *);
typedef int32_t (APIENTRY *PFN_glGetUniformLocation)(uint32_t, const char *);
typedef void (APIENTRY *PFN_glEnableVertexAttribArray)(uint32_t);
typedef void (APIENTRY *PFN_glDisableVertexAttribArray)(uint32_t);
typedef void (APIENTRY *PFN_glVertexAttribPointer)(uint32_t, int32_t, uint32_t, uint8_t, int32_t, const void *);
typedef void (APIENTRY *PFN_glUniform1i)(int32_t, int32_t);
typedef void (APIENTRY *PFN_glActiveTexture)(uint32_t);
typedef void (APIENTRY *PFN_glClearColor)(float, float, float, float);
typedef void (APIENTRY *PFN_glClear)(uint32_t);
typedef void (APIENTRY *PFN_glViewport)(int32_t, int32_t, int32_t, int32_t);
typedef void (APIENTRY *PFN_glDisable)(uint32_t);
typedef void (APIENTRY *PFN_glBindBuffer)(uint32_t, uint32_t);
typedef void (APIENTRY *PFN_glDrawArrays)(uint32_t, int32_t, int32_t);

#define MGL_TEXTURE_2D        0x0DE1u
#define MGL_RGBA              0x1908u
#define MGL_UNSIGNED_BYTE     0x1401u
#define MGL_TEXTURE_MIN_FILT  0x2801u
#define MGL_TEXTURE_MAG_FILT  0x2800u
#define MGL_TEXTURE_WRAP_S    0x2802u
#define MGL_TEXTURE_WRAP_T    0x2803u
#define MGL_LINEAR            0x2601
#define MGL_CLAMP_TO_EDGE     0x812F
#define MGL_FRAGMENT_SHADER   0x8B30u
#define MGL_VERTEX_SHADER     0x8B31u
#define MGL_ARRAY_BUFFER      0x8892u
#define MGL_TEXTURE0          0x84C0u
#define MGL_COLOR_BUFFER_BIT  0x4000u
#define MGL_FLOAT             0x1406u
#define MGL_TRIANGLE_STRIP    0x0005u
#define MGL_DEPTH_TEST        0x0B71u
#define MGL_BLEND             0x0BE2u
#define MGL_CULL_FACE         0x0B44u
#define MGL_SCISSOR_TEST      0x0C11u

static int movie_should_skip(void) {
    if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) ||
        (GetAsyncKeyState(VK_SPACE) & 0x8000) ||
        (GetAsyncKeyState(VK_RETURN) & 0x8000)) {
        return 1;
    }
    return 0;
}

int movie_play_mp4(const char *path) {
    if (!path || !*path) return 0;
    const char *skip = getenv("FASTFIVE_SKIP_MOVIE");
    if (skip && atoi(skip) != 0) return 0;

    WCHAR wpath[MAX_PATH];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, MAX_PATH)) return 0;
    if (GetFileAttributesW(wpath) == INVALID_FILE_ATTRIBUTES) return 0;

    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_FULL))) {
        if (SUCCEEDED(hr_com)) CoUninitialize();
        return 0;
    }

    IMFAttributes *attrs = NULL;
    if (SUCCEEDED(MFCreateAttributes(&attrs, 1)) && attrs) {
        IMFAttributes_SetUINT32(attrs, &MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, 1);
    }

    IMFSourceReader *reader = NULL;
    HRESULT hr_open = MFCreateSourceReaderFromURL(wpath, attrs, &reader);
    if (attrs) IMFAttributes_Release(attrs);
    if (FAILED(hr_open) || !reader) {
        MFShutdown();
        if (SUCCEEDED(hr_com)) CoUninitialize();
        return 0;
    }

    HRESULT hr_vtype = E_FAIL;
    IMFMediaType *vtype = NULL;
    if (SUCCEEDED(MFCreateMediaType(&vtype)) && vtype) {
        IMFMediaType_SetGUID(vtype, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
        IMFMediaType_SetGUID(vtype, &MF_MT_SUBTYPE, &MFVideoFormat_RGB32);
        hr_vtype = IMFSourceReader_SetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, vtype);
        IMFMediaType_Release(vtype);
    }

    uint32_t vw = 0, vh = 0;
    uint32_t def_stride = 0;
    GUID cur_sub = {0};
    IMFMediaType *cur_vtype = NULL;
    if (SUCCEEDED(hr_vtype) &&
        SUCCEEDED(IMFSourceReader_GetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur_vtype)) &&
        cur_vtype) {
        UINT64 fs = 0;
        if (SUCCEEDED(IMFMediaType_GetUINT64(cur_vtype, &MF_MT_FRAME_SIZE, &fs))) {
            vw = (uint32_t)(fs >> 32);
            vh = (uint32_t)(fs & 0xFFFFFFFFu);
        }
        if (FAILED(IMFMediaType_GetUINT32(cur_vtype, &MF_MT_DEFAULT_STRIDE, &def_stride))) {
            def_stride = vw * 4u;
        }
        IMFMediaType_GetGUID(cur_vtype, &MF_MT_SUBTYPE, &cur_sub);
        IMFMediaType_Release(cur_vtype);
    }
    if (vw == 0 || vh == 0 || !IsEqualGUID(&cur_sub, &MFVideoFormat_RGB32)) {
        IMFSourceReader_Release(reader);
        MFShutdown();
        if (SUCCEEDED(hr_com)) CoUninitialize();
        return 0;
    }

    /* Configure audio stream to 16-bit PCM if present */
    HWAVEOUT hwo = NULL;
    WAVEFORMATEX wfx;
    memset(&wfx, 0, sizeof(wfx));
    int has_audio = 0;
    IMFMediaType *atype = NULL;
    if (SUCCEEDED(MFCreateMediaType(&atype)) && atype) {
        IMFMediaType_SetGUID(atype, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(atype, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
        if (SUCCEEDED(IMFSourceReader_SetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, atype))) {
            IMFMediaType *cur_a = NULL;
            if (SUCCEEDED(IMFSourceReader_GetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur_a)) && cur_a) {
                UINT32 ch = 0, rate = 0, bps = 0;
                IMFMediaType_GetUINT32(cur_a, &MF_MT_AUDIO_NUM_CHANNELS, &ch);
                IMFMediaType_GetUINT32(cur_a, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
                IMFMediaType_GetUINT32(cur_a, &MF_MT_AUDIO_BITS_PER_SAMPLE, &bps);
                if (ch > 0 && rate > 0 && bps > 0) {
                    wfx.wFormatTag = WAVE_FORMAT_PCM;
                    wfx.nChannels = (WORD)ch;
                    wfx.nSamplesPerSec = rate;
                    wfx.wBitsPerSample = (WORD)bps;
                    wfx.nBlockAlign = (WORD)(ch * (bps / 8));
                    wfx.nAvgBytesPerSec = rate * wfx.nBlockAlign;
                    if (waveOutOpen(&hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
                        has_audio = 1;
                    }
                }
                IMFMediaType_Release(cur_a);
            }
        }
        IMFMediaType_Release(atype);
    }

    /* GLES2 setup */
    PFN_glGenTextures pGenTex = (PFN_glGenTextures)platform_gl_proc("glGenTextures");
    PFN_glDeleteTextures pDelTex = (PFN_glDeleteTextures)platform_gl_proc("glDeleteTextures");
    PFN_glBindTexture pBindTex = (PFN_glBindTexture)platform_gl_proc("glBindTexture");
    PFN_glTexParameteri pTexParam = (PFN_glTexParameteri)platform_gl_proc("glTexParameteri");
    PFN_glTexImage2D pTexImg = (PFN_glTexImage2D)platform_gl_proc("glTexImage2D");
    PFN_glTexSubImage2D pTexSub = (PFN_glTexSubImage2D)platform_gl_proc("glTexSubImage2D");
    PFN_glCreateShader pCreateShader = (PFN_glCreateShader)platform_gl_proc("glCreateShader");
    PFN_glShaderSource pShaderSrc = (PFN_glShaderSource)platform_gl_proc("glShaderSource");
    PFN_glCompileShader pCompile = (PFN_glCompileShader)platform_gl_proc("glCompileShader");
    PFN_glCreateProgram pCreateProg = (PFN_glCreateProgram)platform_gl_proc("glCreateProgram");
    PFN_glAttachShader pAttach = (PFN_glAttachShader)platform_gl_proc("glAttachShader");
    PFN_glLinkProgram pLink = (PFN_glLinkProgram)platform_gl_proc("glLinkProgram");
    PFN_glUseProgram pUse = (PFN_glUseProgram)platform_gl_proc("glUseProgram");
    PFN_glDeleteProgram pDelProg = (PFN_glDeleteProgram)platform_gl_proc("glDeleteProgram");
    PFN_glDeleteShader pDelShader = (PFN_glDeleteShader)platform_gl_proc("glDeleteShader");
    PFN_glGetAttribLocation pGetAttrib = (PFN_glGetAttribLocation)platform_gl_proc("glGetAttribLocation");
    PFN_glGetUniformLocation pGetUnif = (PFN_glGetUniformLocation)platform_gl_proc("glGetUniformLocation");
    PFN_glEnableVertexAttribArray pEnableAttrib = (PFN_glEnableVertexAttribArray)platform_gl_proc("glEnableVertexAttribArray");
    PFN_glDisableVertexAttribArray pDisableAttrib = (PFN_glDisableVertexAttribArray)platform_gl_proc("glDisableVertexAttribArray");
    PFN_glVertexAttribPointer pAttribPtr = (PFN_glVertexAttribPointer)platform_gl_proc("glVertexAttribPointer");
    PFN_glUniform1i pUnif1i = (PFN_glUniform1i)platform_gl_proc("glUniform1i");
    PFN_glActiveTexture pActTex = (PFN_glActiveTexture)platform_gl_proc("glActiveTexture");
    PFN_glClearColor pClearColor = (PFN_glClearColor)platform_gl_proc("glClearColor");
    PFN_glClear pClear = (PFN_glClear)platform_gl_proc("glClear");
    PFN_glViewport pViewport = (PFN_glViewport)platform_gl_proc("glViewport");
    PFN_glDisable pDisable = (PFN_glDisable)platform_gl_proc("glDisable");
    PFN_glBindBuffer pBindBuf = (PFN_glBindBuffer)platform_gl_proc("glBindBuffer");
    PFN_glDrawArrays pDraw = (PFN_glDrawArrays)platform_gl_proc("glDrawArrays");

    if (!pGenTex || !pDelTex || !pBindTex || !pTexParam || !pTexImg || !pTexSub ||
        !pCreateShader || !pShaderSrc || !pCompile || !pCreateProg || !pAttach ||
        !pLink || !pUse || !pDelProg || !pDelShader || !pGetAttrib || !pGetUnif ||
        !pEnableAttrib || !pDisableAttrib || !pAttribPtr || !pUnif1i || !pActTex ||
        !pClearColor || !pClear || !pViewport || !pDisable || !pDraw) {
        if (hwo) waveOutClose(hwo);
        IMFSourceReader_Release(reader);
        MFShutdown();
        if (SUCCEEDED(hr_com)) CoUninitialize();
        return 0;
    }

    static const char *vs_src =
        "attribute vec2 aPos;\n"
        "attribute vec2 aTex;\n"
        "varying vec2 vTex;\n"
        "void main() { vTex = aTex; gl_Position = vec4(aPos, 0.0, 1.0); }\n";
    static const char *fs_src =
        "precision mediump float;\n"
        "varying vec2 vTex;\n"
        "uniform sampler2D uTex;\n"
        "void main() { gl_FragColor = vec4(texture2D(uTex, vTex).rgb, 1.0); }\n";

    uint32_t vs = pCreateShader(MGL_VERTEX_SHADER);
    uint32_t fs = pCreateShader(MGL_FRAGMENT_SHADER);
    pShaderSrc(vs, 1, &vs_src, NULL);
    pShaderSrc(fs, 1, &fs_src, NULL);
    pCompile(vs);
    pCompile(fs);
    uint32_t prog = pCreateProg();
    pAttach(prog, vs);
    pAttach(prog, fs);
    pLink(prog);

    int32_t loc_pos = pGetAttrib(prog, "aPos");
    int32_t loc_tex = pGetAttrib(prog, "aTex");
    int32_t loc_unif = pGetUnif(prog, "uTex");

    uint32_t tex = 0;
    pGenTex(1, &tex);
    pActTex(MGL_TEXTURE0);
    pBindTex(MGL_TEXTURE_2D, tex);
    pTexParam(MGL_TEXTURE_2D, MGL_TEXTURE_MIN_FILT, MGL_LINEAR);
    pTexParam(MGL_TEXTURE_2D, MGL_TEXTURE_MAG_FILT, MGL_LINEAR);
    pTexParam(MGL_TEXTURE_2D, MGL_TEXTURE_WRAP_S, MGL_CLAMP_TO_EDGE);
    pTexParam(MGL_TEXTURE_2D, MGL_TEXTURE_WRAP_T, MGL_CLAMP_TO_EDGE);
    pTexImg(MGL_TEXTURE_2D, 0, MGL_RGBA, (int32_t)vw, (int32_t)vh, 0, MGL_RGBA, MGL_UNSIGNED_BYTE, NULL);

    uint8_t *rgba = (uint8_t *)malloc((size_t)vw * (size_t)vh * 4u);
    if (!rgba) {
        pDelTex(1, &tex);
        pDelProg(prog);
        pDelShader(vs);
        pDelShader(fs);
        if (hwo) waveOutClose(hwo);
        IMFSourceReader_Release(reader);
        MFShutdown();
        if (SUCCEEDED(hr_com)) CoUninitialize();
        return 0;
    }

    #define AUDIO_POOL 24
    WAVEHDR ahdr[AUDIO_POOL];
    memset(ahdr, 0, sizeof(ahdr));
    int apool_idx = 0;

    LARGE_INTEGER qpf, qstart;
    QueryPerformanceFrequency(&qpf);
    QueryPerformanceCounter(&qstart);

    int v_eof = 0, a_eof = has_audio ? 0 : 1;
    int movie_frame = 0;
    const char *mshot = getenv("FASTFIVE_MOVIE_SCREENSHOT");
    while (!v_eof && platform_poll()) {
        if (movie_should_skip()) break;

        /* Pump audio ahead cleanly */
        while (!a_eof && hwo) {
            DWORD flags = 0;
            LONGLONG ts = 0;
            IMFSample *asamp = NULL;
            HRESULT hra = IMFSourceReader_ReadSample(reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, &ts, &asamp);
            if (FAILED(hra) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
                a_eof = 1;
                if (asamp) IMFSample_Release(asamp);
                break;
            }
            if (!asamp) break;
            IMFMediaBuffer *abuf = NULL;
            if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(asamp, &abuf)) && abuf) {
                BYTE *ptr = NULL;
                DWORD len = 0;
                if (SUCCEEDED(IMFMediaBuffer_Lock(abuf, &ptr, NULL, &len)) && ptr && len > 0) {
                    WAVEHDR *h = &ahdr[apool_idx];
                    if (h->dwFlags & WHDR_PREPARED) {
                        waveOutUnprepareHeader(hwo, h, sizeof(*h));
                    }
                    free(h->lpData);
                    h->lpData = (LPSTR)malloc(len);
                    if (h->lpData) {
                        memcpy(h->lpData, ptr, len);
                        h->dwBufferLength = len;
                        h->dwFlags = 0;
                        waveOutPrepareHeader(hwo, h, sizeof(*h));
                        waveOutWrite(hwo, h, sizeof(*h));
                        apool_idx = (apool_idx + 1) % AUDIO_POOL;
                    }
                    IMFMediaBuffer_Unlock(abuf);
                }
                IMFMediaBuffer_Release(abuf);
            }
            IMFSample_Release(asamp);
            break;
        }

        DWORD flags = 0;
        LONGLONG ts = 0;
        IMFSample *vsamp = NULL;
        HRESULT hrv = IMFSourceReader_ReadSample(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, NULL, &flags, &ts, &vsamp);
        if (FAILED(hrv) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
            v_eof = 1;
            if (vsamp) IMFSample_Release(vsamp);
            break;
        }
        if (!vsamp) continue;

        IMFMediaBuffer *vbuf = NULL;
        if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(vsamp, &vbuf)) && vbuf) {
            BYTE *src = NULL;
            DWORD srclen = 0;
            if (SUCCEEDED(IMFMediaBuffer_Lock(vbuf, &src, NULL, &srclen)) && src) {
                int32_t stride = (int32_t)def_stride;
                int flip = stride < 0;
                uint32_t abs_stride = (uint32_t)(flip ? -stride : stride);
                uint32_t need = (vh > 0) ? ((vh - 1u) * abs_stride + vw * 4u) : 0u;
                if (abs_stride >= vw * 4u && srclen >= need) {
                    for (uint32_t y = 0; y < vh; y++) {
                        uint32_t sy = flip ? (vh - 1u - y) : y;
                        const uint8_t *row = src + sy * abs_stride;
                        uint8_t *dst = rgba + y * vw * 4u;
                        for (uint32_t x = 0; x < vw; x++) {
                            dst[x * 4 + 0] = row[x * 4 + 2]; /* R <- B */
                            dst[x * 4 + 1] = row[x * 4 + 1]; /* G */
                            dst[x * 4 + 2] = row[x * 4 + 0]; /* B <- R */
                            dst[x * 4 + 3] = 255;
                        }
                    }
                }
                IMFMediaBuffer_Unlock(vbuf);

                /* Sync to presentation timestamp (100ns units) */
                double target_ms = (double)ts / 10000.0;
                for (;;) {
                    LARGE_INTEGER qnow;
                    QueryPerformanceCounter(&qnow);
                    double now_ms = (double)(qnow.QuadPart - qstart.QuadPart) * 1000.0 / (double)qpf.QuadPart;
                    double diff = target_ms - now_ms;
                    if (diff <= 1.0) break;
                    if (!platform_poll() || movie_should_skip()) { v_eof = 1; break; }
                    Sleep(diff > 15.0 ? 10 : 1);
                }

                int win_w = platform_width();
                int win_h = platform_height();
                if (win_w < 1) win_w = 1280;
                if (win_h < 1) win_h = 720;

                float va = (float)vw / (float)vh;
                float wa = (float)win_w / (float)win_h;
                float sx = 1.0f, sy = 1.0f;
                if (wa > va) sx = va / wa;
                else         sy = wa / va;

                const float verts[16] = {
                    -sx, -sy, 0.0f, 1.0f,
                     sx, -sy, 1.0f, 1.0f,
                    -sx,  sy, 0.0f, 0.0f,
                     sx,  sy, 1.0f, 0.0f,
                };

                pViewport(0, 0, win_w, win_h);
                pDisable(MGL_DEPTH_TEST);
                pDisable(MGL_BLEND);
                pDisable(MGL_CULL_FACE);
                pDisable(MGL_SCISSOR_TEST);
                pClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                pClear(MGL_COLOR_BUFFER_BIT);
                if (pBindBuf) pBindBuf(MGL_ARRAY_BUFFER, 0);
                pUse(prog);
                pActTex(MGL_TEXTURE0);
                pBindTex(MGL_TEXTURE_2D, tex);
                pTexSub(MGL_TEXTURE_2D, 0, 0, 0, (int32_t)vw, (int32_t)vh, MGL_RGBA, MGL_UNSIGNED_BYTE, rgba);
                pUnif1i(loc_unif, 0);
                if (loc_pos >= 0) {
                    pEnableAttrib((uint32_t)loc_pos);
                    pAttribPtr((uint32_t)loc_pos, 2, MGL_FLOAT, 0, 16, &verts[0]);
                }
                if (loc_tex >= 0) {
                    pEnableAttrib((uint32_t)loc_tex);
                    pAttribPtr((uint32_t)loc_tex, 2, MGL_FLOAT, 0, 16, &verts[2]);
                }
                pDraw(MGL_TRIANGLE_STRIP, 0, 4);
                if (loc_pos >= 0) pDisableAttrib((uint32_t)loc_pos);
                if (loc_tex >= 0) pDisableAttrib((uint32_t)loc_tex);
                if (mshot && movie_frame == 45) {
                    platform_screenshot_next(mshot);
                }
                platform_swap();
                movie_frame++;
            }
            IMFMediaBuffer_Release(vbuf);
        }
        IMFSample_Release(vsamp);
    }

    if (hwo) {
        waveOutReset(hwo);
        for (int i = 0; i < AUDIO_POOL; i++) {
            if (ahdr[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(hwo, &ahdr[i], sizeof(WAVEHDR));
            free(ahdr[i].lpData);
        }
        waveOutClose(hwo);
    }
    free(rgba);
    pUse(0);
    pDelTex(1, &tex);
    pDelProg(prog);
    pDelShader(vs);
    pDelShader(fs);
    IMFSourceReader_Release(reader);
    MFShutdown();
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 1;
}

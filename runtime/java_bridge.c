/*
 * Full JavaVM + JNIEnv bridge in guest memory for Fast Five: The Movie (1.0.9).
 * Bridges GLGame, GameRenderer, GLResLoader, GLUtils/Device, GLMediaPlayer,
 * ALicenseCheck, and android/media/AudioTrack (via WinMM waveOut).
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu.h"
#include "mem.h"
#ifndef M2_BOOT_STUB
#include "audio_win32.h"
#include "platform.h"
#endif

#ifdef _WIN32
static CRITICAL_SECTION g_jni_cs;
static INIT_ONCE g_jni_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK init_jni_once(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&g_jni_cs);
    return TRUE;
}
static inline void jni_lock(void) {
    InitOnceExecuteOnce(&g_jni_once, init_jni_once, NULL, NULL);
    EnterCriticalSection(&g_jni_cs);
}
static inline void jni_unlock(void) { LeaveCriticalSection(&g_jni_cs); }
#else
static inline void jni_lock(void) {}
static inline void jni_unlock(void) {}
#endif

uint32_t guest_malloc(uint32_t n);
void guest_free(uint32_t p);

#define JNI_ENV_PTR         0x00910000u
#define JNI_VTABLE          0x00910100u
#define JNI_VM_PTR          0x00911000u
#define JNI_VM_VTABLE       0x00911100u
#define JNI_STUB_BASE       0x00912000u
#define JNI_STUB_SLOTS      256u
#define JNI_VM_STUB_BASE    0x00913000u
#define JNI_VM_SLOTS        16u
#define JNI_SCRATCH_BASE    0x00914000u
#define JNI_SCRATCH_SIZE    0x00002000u
#define JNI_ID_BASE         0x00918000u
#define JNI_AUDIOTRACK_OBJ  0x00918F00u
#define JNI_FALLBACK_OBJ    0x00918FF0u

static uint32_t g_scratch_off = 0;
static int g_jni_trace = 0;

void java_bridge_set_trace(int level) { g_jni_trace = level; }

static uint32_t alloc_jni_buf(uint8_t *mem, uint32_t n) {
    jni_lock();
    n = (n + 7u) & ~7u;
    if (g_scratch_off + n > JNI_SCRATCH_SIZE) g_scratch_off = 0;
    uint32_t addr = JNI_SCRATCH_BASE + g_scratch_off;
    g_scratch_off += n;
    memset(mem + addr, 0, n);
    jni_unlock();
    return addr;
}

static uint32_t alloc_jni_str(uint8_t *mem, const char *s) {
    if (!s) return 0;
    size_t len = strlen(s) + 1u;
    if (len > 1024u) {
        uint32_t hp = guest_malloc((uint32_t)len);
        if (hp && guest_ok(hp, (uint32_t)len)) {
            memcpy(mem + hp, s, len);
            return hp;
        }
        return 0;
    }
    uint32_t addr = alloc_jni_buf(mem, (uint32_t)len);
    memcpy(mem + addr, s, len);
    return addr;
}

typedef struct {
    uint32_t id;
    char cls[96];
    char name[96];
} JniId;

#define MAX_JNI_IDS 512u
static JniId g_ids[MAX_JNI_IDS];
static uint32_t g_id_count = 1u;

static const char *lookup_cls_name(uint32_t id) {
    for (uint32_t i = 1; i < g_id_count; i++) {
        if (g_ids[i].id == id) return g_ids[i].name;
    }
    return "";
}

static uint32_t intern_id(uint32_t cls_id, const char *name) {
    if (!name) name = "";
    jni_lock();
    const char *cls_name = cls_id ? lookup_cls_name(cls_id) : "";
    for (uint32_t i = 1; i < g_id_count; i++) {
        if (strcmp(g_ids[i].name, name) == 0 && strcmp(g_ids[i].cls, cls_name) == 0) {
            uint32_t id = g_ids[i].id;
            jni_unlock();
            return id;
        }
    }
    if (g_id_count < MAX_JNI_IDS) {
        uint32_t idx = g_id_count++;
        g_ids[idx].id = JNI_ID_BASE + idx * 16u;
        snprintf(g_ids[idx].cls, sizeof(g_ids[idx].cls), "%s", cls_name);
        snprintf(g_ids[idx].name, sizeof(g_ids[idx].name), "%s", name);
        uint32_t id = g_ids[idx].id;
        jni_unlock();
        return id;
    }
    jni_unlock();
    return JNI_FALLBACK_OBJ;
}

static const char *lookup_id(uint32_t id, const char **cls_out) {
    jni_lock();
    for (uint32_t i = 1; i < g_id_count; i++) {
        if (g_ids[i].id == id) {
            if (cls_out) *cls_out = g_ids[i].cls;
            const char *name = g_ids[i].name;
            jni_unlock();
            return name;
        }
    }
    if (cls_out) *cls_out = "";
    jni_unlock();
    return "";
}

typedef struct {
    uint32_t addr;
    uint32_t count;
    uint32_t elem_size;
    int      in_use;
} JniArray;

#define MAX_JNI_ARRAYS 256u
static JniArray g_arrays[MAX_JNI_ARRAYS];

static uint32_t alloc_jni_array(uint8_t *mem, uint32_t count, uint32_t elem_size) {
    uint32_t bytes = count * elem_size;
    uint32_t addr = guest_malloc(bytes > 0 ? bytes : 4u);
    if (!addr) addr = alloc_jni_buf(mem, bytes > 0 ? bytes : 4u);
    if (!addr || !guest_ok(addr, bytes > 0 ? bytes : 4u)) return 0;
    memset(mem + addr, 0, bytes > 0 ? bytes : 4u);
    jni_lock();
    for (uint32_t i = 0; i < MAX_JNI_ARRAYS; i++) {
        if (!g_arrays[i].in_use) {
            g_arrays[i].addr = addr;
            g_arrays[i].count = count;
            g_arrays[i].elem_size = elem_size;
            g_arrays[i].in_use = 1;
            break;
        }
    }
    jni_unlock();
    return addr;
}

static uint32_t array_length(uint32_t arr) {
    jni_lock();
    for (uint32_t i = 0; i < MAX_JNI_ARRAYS; i++) {
        if (g_arrays[i].in_use && g_arrays[i].addr == arr) {
            uint32_t c = g_arrays[i].count;
            jni_unlock();
            return c;
        }
    }
    jni_unlock();
    return 0;
}

uint32_t java_bridge_env(void) { return JNI_ENV_PTR; }
uint32_t java_bridge_vm(void)  { return JNI_VM_PTR; }

void java_bridge_init(uint8_t *mem, uint32_t mem_size) {
    if (!mem || mem_size < 0x00920000u) return;
    st4(mem, JNI_ENV_PTR, JNI_VTABLE);
    for (uint32_t i = 0; i < JNI_STUB_SLOTS; i++) {
        st4(mem, JNI_VTABLE + i * 4u, JNI_STUB_BASE + i * 4u);
    }
    st4(mem, JNI_VM_PTR, JNI_VM_VTABLE);
    for (uint32_t i = 0; i < JNI_VM_SLOTS; i++) {
        st4(mem, JNI_VM_VTABLE + i * 4u, JNI_VM_STUB_BASE + i * 4u);
    }
}

static const char *cstr(uint8_t *mem, uint32_t addr) {
    if (!addr || addr >= guest_mem_size) return "";
    return (const char *)(mem + addr);
}

int java_bridge_is_stub(uint32_t target) {
    uint32_t key = target & ~1u;
    return (key >= JNI_STUB_BASE && key < JNI_STUB_BASE + JNI_STUB_SLOTS * 4u) ||
           (key >= JNI_VM_STUB_BASE && key < JNI_VM_STUB_BASE + JNI_VM_SLOTS * 4u);
}

static uint32_t va_or_reg(const Cpu *c, const uint8_t *mem, int is_valist, uint32_t valist_addr, int idx) {
    if (is_valist) {
        uint32_t p = valist_addr + (uint32_t)idx * 4u;
        return (p && guest_ok(p, 4u)) ? ld4(mem, p) : 0;
    }
    if (idx == 0) return c->r3;
    uint32_t p = c->sp + (uint32_t)(idx - 1) * 4u;
    return (p && guest_ok(p, 4u)) ? ld4(mem, p) : 0;
}

static long file_size_of(const char *host) {
    FILE *f = fopen(host, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fclose(f);
    return sz;
}

static uint32_t load_apk_resource(uint8_t *mem, const char *rel) {
    if (!rel || !*rel) return 0;
    while (*rel == '/' || *rel == '.') {
        if (rel[0] == '.' && rel[1] == '.') return 0;
        rel++;
    }
    if (strstr(rel, "..")) return 0;
    static const char *const roots[] = {
        "assets/%s",
        "res/%s",
        "res/raw/%s",
        "GloftF5HP/%s",
        "GloftF5HP/res/%s",
        "analysis/apk_extract/%s",
        "analysis/apk_extract/assets/%s",
        "analysis/apk_extract/res/%s",
        "analysis/apk_extract/res/raw/%s",
    };
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
        char host[512];
        snprintf(host, sizeof(host), roots[i], rel);
        FILE *f = fopen(host, "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz > 0 && sz < 16 * 1024 * 1024) {
            uint32_t arr = alloc_jni_array(mem, (uint32_t)sz, 1u);
            if (arr && fread(mem + arr, 1, (size_t)sz, f) == (size_t)sz) {
                fclose(f);
                return arr;
            }
        }
        fclose(f);
    }
    return 0;
}

static uint32_t handle_static_object(Cpu *c, uint8_t *mem, const char *m, int is_v) {
    uint32_t vp = c->r3;
    if (strcmp(m, "getResourceFull") == 0) {
        uint32_t paddr = va_or_reg(c, mem, is_v, vp, 0);
        return load_apk_resource(mem, cstr(mem, paddr));
    }
    if (strcmp(m, "getResourceBytes") == 0) {
        uint32_t paddr = va_or_reg(c, mem, is_v, vp, 0);
        uint32_t off   = va_or_reg(c, mem, is_v, vp, 1);
        uint32_t len   = va_or_reg(c, mem, is_v, vp, 2);
        const char *rel = cstr(mem, paddr);
        if (!rel || !*rel || strstr(rel, "..")) return 0;
        static const char *const roots[] = {
            "assets/%s", "res/%s", "GloftF5HP/%s", "analysis/apk_extract/assets/%s"
        };
        for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
            char host[512];
            snprintf(host, sizeof(host), roots[i], rel);
            FILE *f = fopen(host, "rb");
            if (!f) continue;
            fseek(f, (long)off, SEEK_SET);
            uint32_t arr = alloc_jni_array(mem, len, 1u);
            if (arr) {
                size_t got = fread(mem + arr, 1, len, f);
                (void)got;
            }
            fclose(f);
            return arr;
        }
        return 0;
    }
    if (strcmp(m, "getSoundRaw") == 0) {
        return load_apk_resource(mem, "raw_000.ogg");
    }
    if (strcmp(m, "db") == 0) {
        return load_apk_resource(mem, "igli.bin");
    }
    if (strcmp(m, "da") == 0 || strcmp(m, "getContext") == 0 ||
        strcmp(m, "getSystemService") == 0) {
        return JNI_FALLBACK_OBJ;
    }
    if (strcmp(m, "GetDeviceID") == 0 || strcmp(m, "getDeviceId") == 0) {
        return alloc_jni_str(mem, "000000000000000");
    }
    if (strcmp(m, "getVersion") == 0) return alloc_jni_str(mem, "1.0.9");
    if (strcmp(m, "getUserAgent") == 0) return alloc_jni_str(mem, "GT-I9000");
    if (strcmp(m, "getHostName") == 0) return alloc_jni_str(mem, "localhost");
    if (strcmp(m, "getWifiIP") == 0) return alloc_jni_str(mem, "127.0.0.1");
    if (strcmp(m, "getKeyboardText") == 0) return alloc_jni_str(mem, "");
    return 0;
}

static uint32_t handle_static_int(Cpu *c, uint8_t *mem, const char *m, int is_v) {
    uint32_t vp = c->r3;
    if (strcmp(m, "isVideoCompleted") == 0) {
#ifndef M2_BOOT_STUB
        return (uint32_t)platform_is_video_completed();
#else
        return 1u;
#endif
    }
    if (strcmp(m, "getResourceLength") == 0) {
        uint32_t paddr = va_or_reg(c, mem, is_v, vp, 0);
        const char *rel = cstr(mem, paddr);
        static const char *const roots[] = {
            "assets/%s", "res/%s", "GloftF5HP/%s", "analysis/apk_extract/assets/%s"
        };
        for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
            char host[512];
            snprintf(host, sizeof(host), roots[i], rel);
            long sz = file_size_of(host);
            if (sz >= 0) return (uint32_t)sz;
        }
        return 0u;
    }
    if (strcmp(m, "getResourceLengthSoundRaw") == 0) {
        long sz = file_size_of("res/raw/raw_000.ogg");
        if (sz < 0) sz = file_size_of("analysis/apk_extract/res/raw/raw_000.ogg");
        return sz >= 0 ? (uint32_t)sz : 0u;
    }
    if (strcmp(m, "detectLanguage") == 0) return 0u; /* 0 = English */
    if (strcmp(m, "IsWifiEnabled") == 0 || strcmp(m, "isExternalMusicActive") == 0 ||
        strcmp(m, "CanAndroidPhonesUsingMenu3D") == 0 || strcmp(m, "isNotCallSendApp") == 0 ||
        strcmp(m, "isKeyboardVisible") == 0) {
        return 0u;
    }
    if (strcmp(m, "getMinBufferSize") == 0) {
        int rate = (int)va_or_reg(c, mem, is_v, vp, 0);
        int ch   = (int)va_or_reg(c, mem, is_v, vp, 1);
        int fmt  = (int)va_or_reg(c, mem, is_v, vp, 2);
#ifndef M2_BOOT_STUB
        return (uint32_t)audio_win32_min_buf_size(rate, ch, fmt);
#else
        (void)rate; (void)ch; (void)fmt;
        return 16384u;
#endif
    }
    if (strcmp(m, "isFinishBackground") == 0) return 1u;
    if (strcmp(m, "isMusicLoaded") == 0) return 1u;
    if (strcmp(m, "isMediaPlaying") == 0 || strcmp(m, "isEmitterPlaying") == 0 ||
        strcmp(m, "isRecoveringAudio") == 0) return 0u;
    return 0u;
}

static void handle_void_call(Cpu *c, uint8_t *mem, const char *m, int is_v, uint32_t va_addr) {
    if (strcmp(m, "swapEGLBuffers") == 0) {
#ifndef M2_BOOT_STUB
        platform_swap();
#endif
        return;
    }
    if (strcmp(m, "Exit") == 0) {
#ifndef M2_BOOT_STUB
        platform_request_quit();
#endif
        return;
    }
#ifndef M2_BOOT_STUB
    if (strcmp(m, "<init>") == 0) {
        int st   = (int)va_or_reg(c, mem, is_v, va_addr, 0);
        int rate = (int)va_or_reg(c, mem, is_v, va_addr, 1);
        int ch   = (int)va_or_reg(c, mem, is_v, va_addr, 2);
        int fmt  = (int)va_or_reg(c, mem, is_v, va_addr, 3);
        int bsz  = (int)va_or_reg(c, mem, is_v, va_addr, 4);
        int mode = (int)va_or_reg(c, mem, is_v, va_addr, 5);
        audio_win32_open(st, rate, ch, fmt, bsz, mode);
        return;
    }
    if (strcmp(m, "play") == 0)    { audio_win32_play(); return; }
    if (strcmp(m, "pause") == 0)   { audio_win32_pause(); return; }
    if (strcmp(m, "stop") == 0)    { audio_win32_stop(); return; }
    if (strcmp(m, "release") == 0) { audio_win32_release(); return; }
#else
    (void)c; (void)mem; (void)is_v; (void)va_addr;
#endif
}

int java_bridge_dispatch(Cpu *c, uint8_t *mem, uint32_t target) {
    uint32_t key = target & ~1u;
    if (key >= JNI_VM_STUB_BASE && key < JNI_VM_STUB_BASE + JNI_VM_SLOTS * 4u) {
        uint32_t slot = (key - JNI_VM_STUB_BASE) / 4u;
        if (slot == 4u || slot == 6u) {
            if (c->r1 && guest_ok(c->r1, 4)) st4(mem, c->r1, JNI_ENV_PTR);
            c->r0 = 0;
            return 1;
        }
        c->r0 = 0;
        return 1;
    }
    if (key < JNI_STUB_BASE || key >= JNI_STUB_BASE + JNI_STUB_SLOTS * 4u) return 0;

    uint32_t slot = (key - JNI_STUB_BASE) / 4u;
    switch (slot) {
    case 4:  /* GetVersion */
        c->r0 = 0x00010006u;
        return 1;
    case 6:  /* FindClass(env, name) */
        c->r0 = intern_id(0u, cstr(mem, c->r1));
        return 1;
    case 15: case 16: case 17: case 18: case 19: case 228:
        c->r0 = 0;
        return 1;
    case 20:
        c->r0 = c->r1;
        return 1;
    case 21: case 25:
        c->r0 = c->r1 ? c->r1 : JNI_FALLBACK_OBJ;
        return 1;
    case 22: case 23: case 26:
        c->r0 = 0;
        return 1;
    case 28: case 29: case 30: { /* NewObject / V / A */
        const char *cls_name = NULL;
        const char *m = lookup_id(c->r2, &cls_name);
        if (strcmp(cls_name, "android/media/AudioTrack") == 0 || strcmp(m, "<init>") == 0) {
            handle_void_call(c, mem, "<init>", (slot == 29), c->r3);
            c->r0 = JNI_AUDIOTRACK_OBJ;
            return 1;
        }
        c->r0 = JNI_FALLBACK_OBJ;
        return 1;
    }
    case 31: /* GetObjectClass */
        c->r0 = c->r1 ? c->r1 : JNI_FALLBACK_OBJ;
        return 1;
    case 33: case 113: case 94: case 144:
        c->r0 = intern_id(c->r1, cstr(mem, c->r2));
        return 1;
    case 114: case 115: case 116:
    case 34:  case 35:  case 36:
        c->r0 = handle_static_object(c, mem, lookup_id(c->r2, NULL), (slot == 115 || slot == 35));
        return 1;
    case 117: case 118: case 119:
    case 37:  case 38:  case 39: {
        c->r0 = handle_static_int(c, mem, lookup_id(c->r2, NULL), (slot == 118 || slot == 38)) ? 1u : 0u;
        return 1;
    }
    case 129: case 130: case 131:
    case 49:  case 50:  case 51:
        c->r0 = handle_static_int(c, mem, lookup_id(c->r2, NULL), (slot == 130 || slot == 50));
        return 1;
    case 79: case 80: case 81: { /* CallNonvirtualIntMethod / V / A */
        const char *m = lookup_id(c->r3, NULL);
        uint32_t vp = (slot == 80 && c->sp && guest_ok(c->sp, 4u)) ? ld4(mem, c->sp) : 0u;
#ifndef M2_BOOT_STUB
        if (strcmp(m, "write") == 0) {
            uint32_t arr = ld4(mem, vp + 0u);
            int off      = (int)ld4(mem, vp + 4u);
            int sz       = (int)ld4(mem, vp + 8u);
            if (arr && sz > 0 && guest_ok(arr, (uint32_t)(off + sz))) {
                c->r0 = (uint32_t)audio_win32_write(mem + arr, off, sz);
            } else {
                c->r0 = 0u;
            }
            return 1;
        }
        if (strcmp(m, "getPlayState") == 0) {
            c->r0 = (uint32_t)audio_win32_get_play_state();
            return 1;
        }
#else
        (void)m; (void)vp;
#endif
        c->r0 = 0;
        return 1;
    }
    case 135: case 136: case 137:
    case 55:  case 56:  case 57: {
        const char *m = lookup_id(c->r2, NULL);
        if (strcmp(m, "getMasterVolume") == 0 || strcmp(m, "getVolumeMusic") == 0) {
            float f = 1.0f;
            memcpy(&c->r0, &f, 4);
            return 1;
        }
        c->r0 = 0;
        return 1;
    }
    case 141: case 142: case 143:
    case 61:  case 62:  case 63:
        handle_void_call(c, mem, lookup_id(c->r2, NULL), (slot == 142 || slot == 62), c->r3);
        return 1;
    case 91: case 92: case 93: { /* CallNonvirtualVoidMethod / V / A */
        uint32_t vp = (slot == 92 && c->sp && guest_ok(c->sp, 4u)) ? ld4(mem, c->sp) : 0u;
        handle_void_call(c, mem, lookup_id(c->r3, NULL), (slot == 92), vp);
        return 1;
    }
    case 167:
        c->r0 = alloc_jni_str(mem, cstr(mem, c->r1));
        return 1;
    case 168:
        c->r0 = (uint32_t)strlen(cstr(mem, c->r1));
        return 1;
    case 169:
        if (c->r2 && guest_ok(c->r2, 1)) mem[c->r2] = 0;
        c->r0 = c->r1 ? c->r1 : alloc_jni_str(mem, "");
        return 1;
    case 170:
        c->r0 = 0;
        return 1;
    case 171:
        c->r0 = array_length(c->r1);
        return 1;
    case 176:
        c->r0 = alloc_jni_array(mem, c->r1, 1u);
        return 1;
    case 178:
        c->r0 = alloc_jni_array(mem, c->r1, 2u);
        return 1;
    case 184: case 186: case 222:
        if (c->r2 && guest_ok(c->r2, 1)) mem[c->r2] = 0;
        c->r0 = c->r1;
        return 1;
    case 192: case 194: case 223:
        c->r0 = 0;
        return 1;
    case 200:
        if (c->r1 && ld4(mem, c->sp) && guest_ok(c->r1 + c->r2, c->r3) && guest_ok(ld4(mem, c->sp), c->r3)) {
            memcpy(mem + ld4(mem, c->sp), mem + c->r1 + c->r2, c->r3);
        }
        return 1;
    case 208:
        if (c->r1 && ld4(mem, c->sp) && guest_ok(c->r1 + c->r2, c->r3) && guest_ok(ld4(mem, c->sp), c->r3)) {
            memcpy(mem + c->r1 + c->r2, mem + ld4(mem, c->sp), c->r3);
        }
        return 1;
    case 145: { /* GetStaticObjectField */
        const char *m = lookup_id(c->r2, NULL);
        if (strcmp(m, "TELEPHONY_SERVICE") == 0) {
            c->r0 = alloc_jni_str(mem, "phone");
            return 1;
        }
        c->r0 = 0;
        return 1;
    }
    case 215:
        c->r0 = 0;
        return 1;
    case 219:
        if (c->r1 && guest_ok(c->r1, 4)) st4(mem, c->r1, JNI_VM_PTR);
        c->r0 = 0;
        return 1;
    default:
        if (g_jni_trace || getenv("FASTFIVE_JNI_TRACE")) {
            const char *cls_n = NULL;
            const char *mem_n = lookup_id(c->r2, &cls_n);
            const char *cls1 = lookup_cls_name(c->r1);
            fprintf(stderr, "jni: unhandled slot %u (r1=0x%x '%s', r2=0x%x '%s.%s', r3=0x%x)\n",
                    slot, c->r1, cls1, c->r2, cls_n ? cls_n : "", mem_n, c->r3);
        }
        c->r0 = 0;
        return 1;
    }
}

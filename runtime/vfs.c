/*
 * Virtual filesystem for Fast Five: The Movie (v1.0.9 PowerVR).
 *
 * CRITICAL INVARIANT: 00742-Fast-5-HD-1.0.9-PowerVR.apk and all files under
 * GloftF5HP/ are strictly read-only. All writes, appends, and save-data
 * mutations are redirected to build/userdata/ (or userdata/).
 */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#include <io.h>
#define mkdir_p(d) _mkdir(d)
#else
#include <unistd.h>
#define mkdir_p(d) mkdir(d, 0755)
#endif

#include "mem.h"

#define VFS_MAX_FILES     256
#define GUEST_FILE_BASE   0x00920000u
#define GUEST_FILE_STRIDE 128u
#define VFS_FD_BASE       16
#define VFS_FILE_FD_BASE  0x400

static FILE    *g_files[VFS_MAX_FILES];
static int      g_fds[VFS_MAX_FILES];
static uint8_t *g_vfs_mem = NULL;
static char     g_cwd[512] = "/";
static int      g_vfs_trace = 0;

void vfs_set_mem(uint8_t *mem) { g_vfs_mem = mem; }
void vfs_set_trace(int level) { g_vfs_trace = level; }

#ifdef _WIN32
static CRITICAL_SECTION g_vfs_cs;
static INIT_ONCE g_vfs_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK init_vfs_once(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&g_vfs_cs);
    return TRUE;
}
static inline void vfs_lock(void) {
    InitOnceExecuteOnce(&g_vfs_once, init_vfs_once, NULL, NULL);
    EnterCriticalSection(&g_vfs_cs);
}
static inline void vfs_unlock(void) { LeaveCriticalSection(&g_vfs_cs); }
#else
static inline void vfs_lock(void) {}
static inline void vfs_unlock(void) {}
#endif

static void ensure_parent_dirs(const char *path) {
    char tmp[512];
    size_t len = strlen(path);
    if (len >= sizeof(tmp)) return;
    memcpy(tmp, path, len + 1u);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char saved = *p;
            *p = '\0';
            mkdir_p(tmp);
            *p = saved;
        }
    }
}

static void normalize_rel(const char *in, char *out, size_t cap) {
    static const char *const prefixes[] = {
        "sdcard/gameloft/games/GloftF5HP/",
        "sdcard/gameloft/games/GloftF5HP",
        "mnt/sdcard/gameloft/games/GloftF5HP/",
        "mnt/sdcard/gameloft/games/GloftF5HP",
        "storage/emulated/0/gameloft/games/GloftF5HP/",
        "sdcard/gameloft/games/",
        "data/data/com.gameloft.android.GAND.GloftF5HP.ML/files/",
        "data/data/com.gameloft.android.GAND.GloftF5HP.ML/files",
        "data/data/com.gameloft.android.GAND.GloftF5HP.ML/cache/",
        "data/data/com.gameloft.android.GAND.GloftF5HP.ML/cache",
        "data/data/com.gameloft.android.GAND.GloftF5HP.ML/",
        "data/data/com.gameloft.android.GAND.GloftF5HP.ML",
        "GloftF5HP/",
        "sdcard/",
    };
    const char *s = in ? in : "";
    for (;;) {
        while ((s[0] == '.' && (s[1] == '/' || s[1] == '\\')) || *s == '/' || *s == '\\') {
            s += (*s == '.') ? 2 : 1;
        }
        int matched = 0;
        for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
            size_t plen = strlen(prefixes[i]);
            if (strncmp(s, prefixes[i], plen) == 0) {
                s += plen;
                matched = 1;
                break;
            }
        }
        if (!matched) break;
    }
    while (*s == '/' || *s == '\\') s++;
    size_t j = 0;
    for (; *s && j + 1 < cap; s++) {
        char c = (*s == '\\') ? '/' : *s;
        if (c == '.' && s[1] == '/' && (j == 0 || out[j - 1] == '/')) {
            s++;
            continue;
        }
        if (c == '/' && j > 0 && out[j - 1] == '/') continue;
        out[j++] = c;
    }
    out[j] = '\0';
}

static int is_write_mode(const char *mode) {
    if (!mode) return 0;
    return strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+');
}

static int file_exists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0;
}

static const char *userdata_root(void) {
    static const char *cached = NULL;
    if (!cached) {
        cached = (file_exists("build/guest.bin") || file_exists("build/userdata"))
                     ? "build/userdata"
                     : "userdata";
    }
    return cached;
}

static void resolve_path(const char *guest_path, int write, char *out, size_t cap) {
    char rel[448];
    normalize_rel(guest_path, rel, sizeof(rel));
    const char *ud = userdata_root();
    if (!rel[0]) {
        snprintf(out, cap, "%s/_empty", ud);
        return;
    }
    if (strstr(rel, "..")) {
        snprintf(out, cap, "%s/_blocked", ud);
        return;
    }
    if (write) {
        snprintf(out, cap, "%s/%s", ud, rel);
        ensure_parent_dirs(out);
        if (!file_exists(out)) {
            char ro[560];
            snprintf(ro, sizeof(ro), "GloftF5HP/%s", rel);
            if (file_exists(ro)) {
                FILE *src = fopen(ro, "rb");
                if (src) {
                    FILE *dst = fopen(out, "wb");
                    if (dst) {
                        uint8_t buf[8192];
                        size_t n;
                        while ((n = fread(buf, 1, sizeof(buf), src)) > 0) {
                            fwrite(buf, 1, n, dst);
                        }
                        fclose(dst);
                    }
                    fclose(src);
                }
            }
        }
        return;
    }
    snprintf(out, cap, "%s/%s", ud, rel);
    if (file_exists(out)) return;

    snprintf(out, cap, "GloftF5HP/%s", rel);
    if (file_exists(out)) return;

    snprintf(out, cap, "GloftF5HP/res/%s", rel);
    if (file_exists(out)) return;

    const char *base = strrchr(rel, '/');
    base = base ? base + 1 : rel;

    snprintf(out, cap, "res/raw/%s", base);
    if (file_exists(out)) return;

    snprintf(out, cap, "assets/%s", rel);
    if (file_exists(out)) return;

    snprintf(out, cap, "analysis/apk_extract/res/raw/%s", base);
    if (file_exists(out)) return;

    snprintf(out, cap, "analysis/apk_extract/assets/%s", rel);
    if (file_exists(out)) return;

    snprintf(out, cap, "GloftF5HP/%s", rel);
}

static int file_slot_index(uint32_t handle) {
    if (handle < GUEST_FILE_BASE || handle >= GUEST_FILE_BASE + VFS_MAX_FILES * GUEST_FILE_STRIDE) {
        return -1;
    }
    uint32_t off = handle - GUEST_FILE_BASE;
    if ((off % GUEST_FILE_STRIDE) != 0u) return -1;
    return (int)(off / GUEST_FILE_STRIDE);
}

static uint32_t alloc_file_slot(FILE *f) {
    vfs_lock();
    for (int i = 0; i < VFS_MAX_FILES; i++) {
        if (!g_files[i]) {
            g_files[i] = f;
            uint32_t gfp = GUEST_FILE_BASE + (uint32_t)i * GUEST_FILE_STRIDE;
            if (g_vfs_mem && guest_ok(gfp, GUEST_FILE_STRIDE)) {
                memset(g_vfs_mem + gfp, 0, GUEST_FILE_STRIDE);
                int16_t bfd = (int16_t)(VFS_FILE_FD_BASE + i);
                memcpy(g_vfs_mem + gfp + 0x0Eu, &bfd, 2u);
            }
            vfs_unlock();
            return gfp;
        }
    }
    vfs_unlock();
    fclose(f);
    return 0u;
}

static FILE *get_file_slot(uint32_t handle) {
    int idx = file_slot_index(handle);
    if (idx < 0) return NULL;
    vfs_lock();
    FILE *f = g_files[idx];
    vfs_unlock();
    return f;
}

static int alloc_fd_slot(int fd) {
    vfs_lock();
    for (int i = 0; i < VFS_MAX_FILES; i++) {
        if (g_fds[i] <= 0) {
            g_fds[i] = fd;
            vfs_unlock();
            return VFS_FD_BASE + i;
        }
    }
    vfs_unlock();
    _close(fd);
    return -1;
}

static int get_host_fd(int gfd) {
    vfs_lock();
    if (gfd >= VFS_FILE_FD_BASE && gfd < VFS_FILE_FD_BASE + VFS_MAX_FILES) {
        FILE *f = g_files[gfd - VFS_FILE_FD_BASE];
        vfs_unlock();
        if (!f) return -1;
        fflush(f);
        return _fileno(f);
    }
    if (gfd < VFS_FD_BASE || gfd >= VFS_FD_BASE + VFS_MAX_FILES) {
        vfs_unlock();
        return -1;
    }
    int fd = g_fds[gfd - VFS_FD_BASE];
    vfs_unlock();
    return fd > 0 ? fd : -1;
}

uint32_t vfs_open(const char *path, const char *mode) {
    if (!path || !mode) return 0;
    int wr = is_write_mode(mode);
    char host[576];
    resolve_path(path, wr, host, sizeof(host));

    char binmode[16];
    snprintf(binmode, sizeof(binmode), "%s", mode);
    if (!strchr(binmode, 'b') && !strchr(binmode, 't') && strlen(binmode) + 1 < sizeof(binmode)) {
        strcat(binmode, "b");
    }
    FILE *f = fopen(host, binmode);
    const char *tr = getenv("FASTFIVE_VFS_TRACE");
    int tr_lvl = tr ? (tr[0] == '2' ? 2 : 1) : g_vfs_trace;
    if (tr_lvl && (!f || tr_lvl == 2)) {
        fprintf(stderr, "vfs_open %s: '%s' (%s) -> '%s'\n", f ? "HIT" : "MISS", path, mode, host);
    }
    return f ? alloc_file_slot(f) : 0u;
}

uint32_t vfs_read(uint32_t h, void *buf, uint32_t sz, uint32_t cnt) {
    FILE *f = get_file_slot(h);
    if (!f || !buf || !sz || !cnt) return 0;
    return (uint32_t)fread(buf, sz, cnt, f);
}

uint32_t vfs_write(uint32_t h, const void *buf, uint32_t sz, uint32_t cnt) {
    FILE *f = get_file_slot(h);
    if (!f || !buf || !sz || !cnt) return 0;
    return (uint32_t)fwrite(buf, sz, cnt, f);
}

int vfs_close(uint32_t h) {
    int idx = file_slot_index(h);
    if (idx < 0) return -1;
    vfs_lock();
    FILE *f = g_files[idx];
    if (!f) { vfs_unlock(); return -1; }
    g_files[idx] = NULL;
    if (g_vfs_mem && guest_ok(h, GUEST_FILE_STRIDE)) {
        int16_t neg = -1;
        memcpy(g_vfs_mem + h + 0x0Eu, &neg, 2u);
    }
    vfs_unlock();
    return fclose(f);
}

int vfs_seek(uint32_t h, int32_t off, int whence) {
    FILE *f = get_file_slot(h);
    if (!f) return -1;
#ifdef _WIN32
    return _fseeki64(f, (int64_t)off, whence);
#else
    return fseek(f, off, whence);
#endif
}

int32_t vfs_tell(uint32_t h) {
    FILE *f = get_file_slot(h);
    if (!f) return -1;
#ifdef _WIN32
    return (int32_t)_ftelli64(f);
#else
    return (int32_t)ftell(f);
#endif
}

int vfs_eof(uint32_t h) {
    FILE *f = get_file_slot(h);
    return f ? feof(f) : 1;
}

int vfs_error(uint32_t h) {
    FILE *f = get_file_slot(h);
    return f ? ferror(f) : 1;
}

int vfs_getc(uint32_t h) {
    FILE *f = get_file_slot(h);
    return f ? fgetc(f) : EOF;
}

int vfs_ungetc(int ch, uint32_t h) {
    FILE *f = get_file_slot(h);
    return f ? ungetc(ch, f) : EOF;
}

int vfs_putc(int ch, uint32_t h) {
    FILE *f = get_file_slot(h);
    return f ? fputc(ch, f) : EOF;
}

int vfs_flush(uint32_t h) {
    if (!h) return fflush(NULL);
    FILE *f = get_file_slot(h);
    return f ? fflush(f) : 0;
}

void vfs_rewind(uint32_t h) {
    FILE *f = get_file_slot(h);
    if (f) rewind(f);
}

char *vfs_gets(char *dst, int n, uint32_t h) {
    FILE *f = get_file_slot(h);
    return (f && dst && n > 0) ? fgets(dst, n, f) : NULL;
}

int vfs_puts(const char *s, uint32_t h) {
    FILE *f = get_file_slot(h);
    return (f && s) ? fputs(s, f) : EOF;
}

int vfs_fileno(uint32_t h) {
    int idx = file_slot_index(h);
    if (idx < 0) return -1;
    vfs_lock();
    FILE *f = g_files[idx];
    vfs_unlock();
    return f ? (int)(VFS_FILE_FD_BASE + idx) : -1;
}

uint32_t vfs_fdopen(int gfd, const char *mode) {
    vfs_lock();
    int fd = (gfd >= VFS_FD_BASE && gfd < VFS_FD_BASE + VFS_MAX_FILES) ? g_fds[gfd - VFS_FD_BASE] : -1;
    if (fd <= 0 || !mode) { vfs_unlock(); return 0; }
    char binmode[16];
    snprintf(binmode, sizeof(binmode), "%s", mode);
    if (!strchr(binmode, 'b') && !strchr(binmode, 't') && strlen(binmode) + 1 < sizeof(binmode)) {
        strcat(binmode, "b");
    }
    FILE *f = _fdopen(fd, binmode);
    if (!f) { vfs_unlock(); return 0; }
    g_fds[gfd - VFS_FD_BASE] = 0;
    vfs_unlock();
    return alloc_file_slot(f);
}

int vfs_open_fd(const char *path, int oflag) {
    if (!path) return -1;
    /* ARM Linux Bionic fcntl.h flags: O_WRONLY=1, O_RDWR=2, O_CREAT=0x40, O_TRUNC=0x200, O_APPEND=0x400 */
    int wr = (oflag & (1 | 2 | 0x40 | 0x200 | 0x400)) != 0;
    char host[576];
    resolve_path(path, wr, host, sizeof(host));
    int flags = _O_BINARY;
    if (wr) {
        flags |= (oflag & 2) ? _O_RDWR : _O_WRONLY;
        if (oflag & 0x40) flags |= _O_CREAT;
        if (oflag & 0x200) flags |= _O_TRUNC;
        if (oflag & 0x400) flags |= _O_APPEND;
    } else {
        flags |= _O_RDONLY;
    }
    int fd = _open(host, flags, 0644);
    const char *tr = getenv("FASTFIVE_VFS_TRACE");
    int tr_lvl = tr ? (tr[0] == '2' ? 2 : 1) : g_vfs_trace;
    if (tr_lvl && (fd < 0 || tr_lvl == 2)) {
        fprintf(stderr, "vfs_open_fd %s: '%s' (oflag=0x%x) -> '%s'\n", fd >= 0 ? "HIT" : "MISS", path, oflag, host);
    }
    if (fd < 0) return -1;
    return alloc_fd_slot(fd);
}

int vfs_read_fd(int gfd, void *buf, uint32_t count) {
    int fd = get_host_fd(gfd);
    return (fd >= 0 && buf) ? _read(fd, buf, count) : -1;
}

int vfs_pread_fd(int gfd, void *buf, uint32_t count, int32_t offset) {
    int fd = get_host_fd(gfd);
    if (fd < 0 || !buf) return -1;
    int64_t saved = _lseeki64(fd, 0, SEEK_CUR);
    if (saved < 0 || _lseeki64(fd, (int64_t)offset, SEEK_SET) < 0) return -1;
    int n = _read(fd, buf, count);
    _lseeki64(fd, saved, SEEK_SET);
    return n;
}

int vfs_write_fd(int gfd, const void *buf, uint32_t count) {
    int fd = get_host_fd(gfd);
    return (fd >= 0 && buf) ? _write(fd, buf, count) : -1;
}

int32_t vfs_lseek_fd(int gfd, int32_t off, int whence) {
    int fd = get_host_fd(gfd);
    return fd >= 0 ? (int32_t)_lseeki64(fd, (int64_t)off, whence) : -1;
}

int vfs_close_fd(int gfd) {
    if (gfd < VFS_FD_BASE || gfd >= VFS_FD_BASE + VFS_MAX_FILES) return -1;
    vfs_lock();
    int fd = g_fds[gfd - VFS_FD_BASE];
    if (fd <= 0) { vfs_unlock(); return -1; }
    g_fds[gfd - VFS_FD_BASE] = 0;
    vfs_unlock();
    return _close(fd);
}

static void write_android_stat(uint8_t *dst, const struct _stat64 *st) {
    if (!dst || !st) return;
    memset(dst, 0, 96);
    uint32_t mode = (st->st_mode & _S_IFDIR) ? 0040755u : 0100644u;
    uint32_t size = (uint32_t)st->st_size;
    memcpy(dst + 0x10u, &mode, 4);
    memcpy(dst + 0x2cu, &size, 4);
    uint32_t mtime = (uint32_t)st->st_mtime;
    memcpy(dst + 0x48u, &mtime, 4);
}

int vfs_stat(const char *path, void *stat_buf) {
    if (!path || !stat_buf) return -1;
    char host[576];
    resolve_path(path, 0, host, sizeof(host));
    struct _stat64 st;
    if (_stat64(host, &st) != 0) return -1;
    write_android_stat((uint8_t *)stat_buf, &st);
    return 0;
}

int vfs_fstat_fd(int gfd, void *stat_buf) {
    int fd = get_host_fd(gfd);
    if (fd < 0 || !stat_buf) return -1;
    struct _stat64 st;
    if (_fstat64(fd, &st) != 0) return -1;
    write_android_stat((uint8_t *)stat_buf, &st);
    return 0;
}

int vfs_mkdir(const char *path) {
    if (!path) return -1;
    char rel[512];
    normalize_rel(path, rel, sizeof(rel));
    if (!rel[0] || strstr(rel, "..")) return 0;
    char host[560];
    snprintf(host, sizeof(host), "%s/%s", userdata_root(), rel);
    ensure_parent_dirs(host);
    return mkdir_p(host) == 0 ? 0 : (errno == EEXIST ? 0 : -1);
}

int vfs_remove(const char *path) {
    if (!path) return -1;
    char rel[512];
    normalize_rel(path, rel, sizeof(rel));
    if (!rel[0] || strstr(rel, "..")) return -1;
    char host[560];
    snprintf(host, sizeof(host), "%s/%s", userdata_root(), rel);
    return remove(host);
}

int vfs_rename(const char *oldp, const char *newp) {
    if (!oldp || !newp) return -1;
    char r1[512], r2[512], h1[560], h2[560];
    normalize_rel(oldp, r1, sizeof(r1));
    normalize_rel(newp, r2, sizeof(r2));
    if (!r1[0] || !r2[0] || strstr(r1, "..") || strstr(r2, "..")) return -1;
    snprintf(h1, sizeof(h1), "%s/%s", userdata_root(), r1);
    snprintf(h2, sizeof(h2), "%s/%s", userdata_root(), r2);
    ensure_parent_dirs(h2);
    return rename(h1, h2);
}

void vfs_chdir(const char *path) {
    if (path && *path) {
        snprintf(g_cwd, sizeof(g_cwd), "%s", path);
    }
}

#ifdef _WIN32
typedef struct {
    intptr_t handle;
    struct _finddatai64_t data;
    int first;
    int in_use;
} VfsDir;
static VfsDir g_dirs[16];

uint32_t vfs_opendir(const char *path) {
    if (!path) return 0;
    char rel[512];
    normalize_rel(path, rel, sizeof(rel));
    char pat[560];
    const char *roots[6] = {
        userdata_root(),
        "GloftF5HP",
        "assets",
        "res/raw",
        "analysis/apk_extract/assets",
        "analysis/apk_extract/res/raw"
    };
    for (int r = 0; r < 6; r++) {
        if (rel[0]) snprintf(pat, sizeof(pat), "%s/%s/*", roots[r], rel);
        else snprintf(pat, sizeof(pat), "%s/*", roots[r]);
        struct _finddatai64_t fd;
        intptr_t h = _findfirsti64(pat, &fd);
        if (h != -1) {
            vfs_lock();
            for (int i = 0; i < 16; i++) {
                if (!g_dirs[i].in_use) {
                    g_dirs[i].handle = h;
                    g_dirs[i].data = fd;
                    g_dirs[i].first = 1;
                    g_dirs[i].in_use = 1;
                    vfs_unlock();
                    return 0x200u + (uint32_t)i;
                }
            }
            vfs_unlock();
            _findclose(h);
            return 0;
        }
    }
    return 0;
}

uint32_t vfs_readdir(uint32_t dirp, uint8_t *mem, uint32_t scratch_addr) {
    if (dirp < 0x200u || dirp >= 0x210u || !mem || !guest_ok(scratch_addr, 280u)) return 0;
    VfsDir *d = &g_dirs[dirp - 0x200u];
    if (!d->in_use) return 0;
    if (d->first) {
        d->first = 0;
    } else if (_findnexti64(d->handle, &d->data) != 0) {
        return 0;
    }
    memset(mem + scratch_addr, 0, 280u);
    uint16_t reclen = 276u;
    uint8_t dtype = (d->data.attrib & _A_SUBDIR) ? 4u : 8u;
    memcpy(mem + scratch_addr + 16u, &reclen, 2);
    mem[scratch_addr + 18u] = dtype;
    snprintf((char *)(mem + scratch_addr + 19u), 256u, "%s", d->data.name);
    return scratch_addr;
}

int vfs_closedir(uint32_t dirp) {
    if (dirp < 0x200u || dirp >= 0x210u) return -1;
    vfs_lock();
    VfsDir *d = &g_dirs[dirp - 0x200u];
    if (!d->in_use) { vfs_unlock(); return -1; }
    _findclose(d->handle);
    d->in_use = 0;
    vfs_unlock();
    return 0;
}
#else
uint32_t vfs_opendir(const char *path) { (void)path; return 0; }
uint32_t vfs_readdir(uint32_t dirp, uint8_t *mem, uint32_t s) { (void)dirp; (void)mem; (void)s; return 0; }
int vfs_closedir(uint32_t dirp) { (void)dirp; return -1; }
#endif

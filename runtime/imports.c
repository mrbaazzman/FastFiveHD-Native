/*
 * Dynamic import dispatch and C/POSIX/pthread/AEABI/wchar/math/VFS/GL runtime
 * for libFast5.so (Fast Five: The Movie 1.0.9).
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#endif

#include <ctype.h>
#include <wctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "cpu.h"
#include "imports_table.h"
#include "mem.h"
#ifdef _WIN32
#include "thread_win32.h"
#endif

#define GUEST_HEAP_BASE      0x02000000u
#define ADDR_TM_SCRATCH      0x00902600u
#define ADDR_STRERR_BUF      0x00902700u
#define ADDR_LOCALE_STR      0x00902780u
#define ADDR_READDIR_SCRATCH 0x00902800u
#define ADDR_UTSNAME_BUF     0x00902A00u
#define ADDR_GL_STR_BASE     0x00919000u
#define GUEST_FILE_BASE      0x00920000u
#define GUEST_FILE_END       0x00928000u

#define PLT_BASE             0x297D4Cu
#define PLT_STRIDE           12u

extern uint32_t g_errno;
void call_target(Cpu *c, uint8_t *mem, uint32_t target);

/* VFS functions (runtime/vfs.c) */
void     vfs_set_mem(uint8_t *mem);
uint32_t vfs_open(const char *path, const char *mode);
uint32_t vfs_read(uint32_t h, void *buf, uint32_t sz, uint32_t cnt);
uint32_t vfs_write(uint32_t h, const void *buf, uint32_t sz, uint32_t cnt);
int      vfs_close(uint32_t h);
int      vfs_seek(uint32_t h, int32_t off, int whence);
int32_t  vfs_tell(uint32_t h);
int      vfs_eof(uint32_t h);
int      vfs_error(uint32_t h);
int      vfs_getc(uint32_t h);
int      vfs_ungetc(int ch, uint32_t h);
int      vfs_putc(int ch, uint32_t h);
int      vfs_flush(uint32_t h);
void     vfs_rewind(uint32_t h);
char    *vfs_gets(char *dst, int n, uint32_t h);
int      vfs_puts(const char *s, uint32_t h);
int      vfs_fileno(uint32_t h);
uint32_t vfs_fdopen(int gfd, const char *mode);
int      vfs_open_fd(const char *path, int oflag);
int      vfs_read_fd(int gfd, void *buf, uint32_t count);
int      vfs_pread_fd(int gfd, void *buf, uint32_t count, int32_t offset);
int      vfs_write_fd(int gfd, const void *buf, uint32_t count);
int32_t  vfs_lseek_fd(int gfd, int32_t off, int whence);
int      vfs_close_fd(int gfd);
int      vfs_stat(const char *path, void *stat_buf);
int      vfs_fstat_fd(int gfd, void *stat_buf);
int      vfs_mkdir(const char *path);
int      vfs_remove(const char *path);
int      vfs_rename(const char *oldp, const char *newp);
void     vfs_chdir(const char *path);
uint32_t vfs_opendir(const char *path);
uint32_t vfs_readdir(uint32_t dirp, uint8_t *mem, uint32_t scratch_addr);
int      vfs_closedir(uint32_t dirp);

#ifndef M2_BOOT_STUB
typedef void (*GlHandlerFn)(Cpu *c, uint8_t *mem);
GlHandlerFn gl_bridge_lookup(const char *name);
int gl_bridge_call(Cpu *c, uint8_t *mem, const char *name);
int platform_width(void);
int platform_height(void);
void guest_dump_call_ring(void);
#else
typedef void (*GlHandlerFn)(Cpu *c, uint8_t *mem);
static inline GlHandlerFn gl_bridge_lookup(const char *name) { (void)name; return NULL; }
static inline int gl_bridge_call(Cpu *c, uint8_t *mem, const char *name) { (void)c; (void)mem; (void)name; return 0; }
static inline int platform_width(void) { return 1280; }
static inline int platform_height(void) { return 720; }
void guest_dump_call_ring(void);
#endif

static uint8_t *g_mem = NULL;
static uint8_t g_seen[IMPORT_COUNT];
static int g_verbose = -1;
static uint32_t g_gl_id = 100u;

static inline uint32_t r32(const uint8_t *m, uint32_t a) { return ld4(m, a); }
static inline void w32(uint8_t *m, uint32_t a, uint32_t v) { st4(m, a, v); }

static void put_str(uint8_t *m, uint32_t addr, const char *s) {
    size_t n = strlen(s) + 1u;
    if (addr + n <= guest_mem_size) memcpy(m + addr, s, n);
}

static inline void *hostp(uint32_t addr, uint32_t n) {
    if (__builtin_expect(!addr, 0)) return NULL;
    if (__builtin_expect(!g_mem, 0)) return NULL;
    if (__builtin_expect(addr > (GUEST_MEM_SIZE - n), 0)) {
        guest_fault(addr, 0);
        return NULL;
    }
    return g_mem + addr;
}

static uint32_t arg_u32(Cpu *c, const uint8_t *mem, unsigned idx,
                        const uint32_t *reg_args, unsigned n_reg_args) {
    if (idx < n_reg_args) return reg_args[idx];
    uint32_t sp_off = (idx - n_reg_args) * 4u;
    return r32(mem, c->sp + sp_off);
}

static uint64_t arg_u64(Cpu *c, const uint8_t *mem, unsigned *idx_io,
                        const uint32_t *reg_args, unsigned n_reg_args) {
    unsigned idx = *idx_io;
    if (n_reg_args > 0u) {
        while (idx < n_reg_args && (((4u - n_reg_args) + idx) & 1u)) idx++;
        if (idx < n_reg_args && idx + 1u >= n_reg_args) idx = n_reg_args;
    }
    if (idx >= n_reg_args) {
        uint32_t sp_addr = c->sp + (idx - n_reg_args) * 4u;
        if (sp_addr & 4u) idx++;
    }
    uint32_t lo = arg_u32(c, mem, idx, reg_args, n_reg_args);
    uint32_t hi = arg_u32(c, mem, idx + 1u, reg_args, n_reg_args);
    *idx_io = idx + 2u;
    return ((uint64_t)hi << 32) | lo;
}

static double arg_f64(Cpu *c, const uint8_t *mem, unsigned *idx_io,
                      const uint32_t *reg_args, unsigned n_reg_args) {
    uint64_t bits = arg_u64(c, mem, idx_io, reg_args, n_reg_args);
    double d;
    memcpy(&d, &bits, 8);
    return d;
}

static void format_va(char *dst, size_t cap, const char *fmt,
                      Cpu *c, const uint8_t *mem, const uint32_t *reg_args, unsigned n_reg) {
    size_t pos = 0;
    unsigned argi = 0;
    while (*fmt && pos + 1 < cap) {
        if (*fmt != '%') {
            dst[pos++] = *fmt++;
            continue;
        }
        const char *spec_start = fmt++;
        if (*fmt == '%') {
            dst[pos++] = '%';
            fmt++;
            continue;
        }
        while (*fmt && strchr("-+ #0", *fmt)) fmt++;
        int has_w_star = 0, w_star = 0;
        int has_p_star = 0, p_star = 0;
        if (*fmt == '*') { has_w_star = 1; w_star = (int)arg_u32(c, mem, argi++, reg_args, n_reg); fmt++; }
        else while (*fmt && isdigit((unsigned char)*fmt)) fmt++;
        if (*fmt == '.') {
            fmt++;
            if (*fmt == '*') { has_p_star = 1; p_star = (int)arg_u32(c, mem, argi++, reg_args, n_reg); fmt++; }
            else while (*fmt && isdigit((unsigned char)*fmt)) fmt++;
        }
        int is_ll = 0;
        while (*fmt == 'l' || *fmt == 'h' || *fmt == 'z' || *fmt == 't' || *fmt == 'j') {
            if (*fmt == 'l' && *(fmt + 1) == 'l') is_ll = 1;
            if (*fmt == 'j') is_ll = 1;
            fmt++;
        }
        char conv = *fmt ? *fmt++ : '\0';
        if (!conv) break;
        char spec[64];
        size_t slen = (size_t)(fmt - spec_start);
        if (slen >= sizeof(spec)) slen = sizeof(spec) - 1u;
        memcpy(spec, spec_start, slen);
        spec[slen] = '\0';

        char tmp[1024];
        tmp[0] = '\0';
        if (conv == 'f' || conv == 'F' || conv == 'e' || conv == 'E' ||
            conv == 'g' || conv == 'G' || conv == 'a' || conv == 'A') {
            double d = arg_f64(c, mem, &argi, reg_args, n_reg);
            if (has_w_star && has_p_star) snprintf(tmp, sizeof(tmp), spec, w_star, p_star, d);
            else if (has_w_star)          snprintf(tmp, sizeof(tmp), spec, w_star, d);
            else if (has_p_star)          snprintf(tmp, sizeof(tmp), spec, p_star, d);
            else                          snprintf(tmp, sizeof(tmp), spec, d);
        } else if (conv == 's') {
            uint32_t saddr = arg_u32(c, mem, argi++, reg_args, n_reg);
            const char *s = (saddr && saddr < guest_mem_size) ? (const char *)(mem + saddr) : "(null)";
            if (has_w_star && has_p_star) snprintf(tmp, sizeof(tmp), spec, w_star, p_star, s);
            else if (has_w_star)          snprintf(tmp, sizeof(tmp), spec, w_star, s);
            else if (has_p_star)          snprintf(tmp, sizeof(tmp), spec, p_star, s);
            else                          snprintf(tmp, sizeof(tmp), spec, s);
        } else if (is_ll) {
            uint64_t v64 = arg_u64(c, mem, &argi, reg_args, n_reg);
            if (has_w_star && has_p_star) snprintf(tmp, sizeof(tmp), spec, w_star, p_star, v64);
            else if (has_w_star)          snprintf(tmp, sizeof(tmp), spec, w_star, v64);
            else if (has_p_star)          snprintf(tmp, sizeof(tmp), spec, p_star, v64);
            else                          snprintf(tmp, sizeof(tmp), spec, v64);
        } else if (conv == 'p') {
            uintptr_t p = (uintptr_t)arg_u32(c, mem, argi++, reg_args, n_reg);
            snprintf(tmp, sizeof(tmp), spec, (void *)p);
        } else {
            uint32_t v32 = arg_u32(c, mem, argi++, reg_args, n_reg);
            if (has_w_star && has_p_star) snprintf(tmp, sizeof(tmp), spec, w_star, p_star, v32);
            else if (has_w_star)          snprintf(tmp, sizeof(tmp), spec, w_star, v32);
            else if (has_p_star)          snprintf(tmp, sizeof(tmp), spec, p_star, v32);
            else                          snprintf(tmp, sizeof(tmp), spec, v32);
        }
        size_t tlen = strlen(tmp);
        if (pos + tlen >= cap) tlen = cap - pos - 1u;
        memcpy(dst + pos, tmp, tlen);
        pos += tlen;
    }
    dst[pos] = '\0';
}

static void format_valist(char *dst, size_t cap, const char *fmt,
                          const uint8_t *mem, uint32_t va_addr) {
    Cpu fake;
    memset(&fake, 0, sizeof(fake));
    fake.sp = va_addr;
    format_va(dst, cap, fmt, &fake, mem, NULL, 0);
}

static int parse_int_base(const char *s, int base, int is_signed,
                          int width, int64_t *out, int *consumed) {
    int i = 0;
    while (s[i] && isspace((unsigned char)s[i])) i++;
    int start = i;
    int neg = 0;
    if (s[i] == '+' || s[i] == '-') {
        if (width > 0 && i - start >= width) return 0;
        neg = (s[i] == '-');
        i++;
    }
    if (base == 0) {
        if (s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X') &&
            (width <= 0 || i - start + 2 < width)) {
            base = 16; i += 2;
        } else if (s[i] == '0') {
            base = 8;
        } else {
            base = 10;
        }
    } else if (base == 16 && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
        if (width <= 0 || i - start + 2 < width) i += 2;
    }
    uint64_t val = 0;
    int digits = 0;
    while (s[i] && (width <= 0 || i - start < width)) {
        unsigned char ch = (unsigned char)s[i];
        int d = -1;
        if (ch >= '0' && ch <= '9') d = ch - '0';
        else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
        if (d < 0 || d >= base) break;
        val = val * (uint64_t)base + (uint64_t)d;
        digits++;
        i++;
    }
    if (!digits) return 0;
    (void)is_signed;
    *out = neg ? -(int64_t)val : (int64_t)val;
    *consumed = i;
    return 1;
}

static uint32_t guest_sscanf(Cpu *c, uint8_t *mem) {
    const char *src = (const char *)hostp(c->r0, 1);
    const char *fmt = (const char *)hostp(c->r1, 1);
    if (!src || !fmt) return 0xFFFFFFFFu;
    const uint32_t regs[2] = { c->r2, c->r3 };
    unsigned argi = 0;
    int matched = 0;
    const char *p = src;
    while (*fmt) {
        if (isspace((unsigned char)*fmt)) {
            while (isspace((unsigned char)*fmt)) fmt++;
            while (isspace((unsigned char)*p)) p++;
            continue;
        }
        if (*fmt != '%') {
            if (*p != *fmt) break;
            p++; fmt++;
            continue;
        }
        fmt++;
        if (*fmt == '%') {
            if (*p != '%') break;
            p++; fmt++;
            continue;
        }
        int suppress = 0;
        if (*fmt == '*') { suppress = 1; fmt++; }
        int width = 0;
        while (isdigit((unsigned char)*fmt)) { width = width * 10 + (*fmt - '0'); fmt++; }
        int is_long = 0, is_ll = 0, is_short = 0;
        while (*fmt == 'l' || *fmt == 'h' || *fmt == 'L') {
            if (*fmt == 'l') { if (is_long) is_ll = 1; is_long = 1; }
            else if (*fmt == 'L') is_ll = 1;
            else if (*fmt == 'h') is_short++;
            fmt++;
        }
        char conv = *fmt ? *fmt++ : '\0';
        if (!conv) break;

        if (conv == 'n') {
            if (!suppress) {
                uint32_t dst = arg_u32(c, mem, argi++, regs, 2);
                if (dst && guest_ok(dst, 4)) w32(mem, dst, (uint32_t)(p - src));
            }
            continue;
        }
        if (!*p) return matched ? (uint32_t)matched : 0xFFFFFFFFu;

        if (conv == 'c') {
            int cnt = width > 0 ? width : 1;
            uint32_t dst = suppress ? 0u : arg_u32(c, mem, argi++, regs, 2);
            for (int k = 0; k < cnt; k++) {
                if (!*p) return matched ? (uint32_t)matched : 0xFFFFFFFFu;
                if (!suppress && dst && guest_ok(dst + (uint32_t)k, 1)) mem[dst + (uint32_t)k] = (uint8_t)*p;
                p++;
            }
            if (!suppress) matched++;
        } else if (conv == 's') {
            while (isspace((unsigned char)*p)) p++;
            if (!*p) break;
            uint32_t dst = suppress ? 0u : arg_u32(c, mem, argi++, regs, 2);
            int k = 0;
            while (*p && !isspace((unsigned char)*p) && (width <= 0 || k < width)) {
                if (!suppress && dst && guest_ok(dst + (uint32_t)k + 1u, 1)) mem[dst + (uint32_t)k] = (uint8_t)*p;
                p++; k++;
            }
            if (!suppress && dst && guest_ok(dst + (uint32_t)k, 1)) mem[dst + (uint32_t)k] = '\0';
            if (!suppress) matched++;
        } else if (conv == '[') {
            int neg_set = 0;
            if (*fmt == '^') { neg_set = 1; fmt++; }
            const char *set_start = fmt;
            if (*fmt == ']') fmt++;
            while (*fmt && *fmt != ']') fmt++;
            size_t set_len = (size_t)(fmt - set_start);
            if (*fmt == ']') fmt++;
            uint32_t dst = suppress ? 0u : arg_u32(c, mem, argi++, regs, 2);
            int k = 0;
            while (*p && (width <= 0 || k < width)) {
                int in_set = (memchr(set_start, (unsigned char)*p, set_len) != NULL);
                if (neg_set ? in_set : !in_set) break;
                if (!suppress && dst && guest_ok(dst + (uint32_t)k + 1u, 1)) mem[dst + (uint32_t)k] = (uint8_t)*p;
                p++; k++;
            }
            if (k == 0) break;
            if (!suppress && dst && guest_ok(dst + (uint32_t)k, 1)) mem[dst + (uint32_t)k] = '\0';
            if (!suppress) matched++;
        } else if (conv == 'f' || conv == 'F' || conv == 'e' || conv == 'E' || conv == 'g' || conv == 'G') {
            while (isspace((unsigned char)*p)) p++;
            char buf[128];
            int ncopy = (width > 0 && width < (int)sizeof(buf) - 1) ? width : (int)sizeof(buf) - 1;
            strncpy(buf, p, (size_t)ncopy);
            buf[ncopy] = '\0';
            char *end = NULL;
            double v = strtod(buf, &end);
            if (!end || end == buf) break;
            p += (size_t)(end - buf);
            if (!suppress) {
                uint32_t dst = arg_u32(c, mem, argi++, regs, 2);
                if (dst) {
                    if (is_long) {
                        uint64_t dv;
                        memcpy(&dv, &v, 8);
                        if (guest_ok(dst, 8)) st8(mem, dst, dv);
                    } else {
                        float fv = (float)v;
                        uint32_t bits;
                        memcpy(&bits, &fv, 4);
                        if (guest_ok(dst, 4)) w32(mem, dst, bits);
                    }
                }
                matched++;
            }
        } else {
            int base = 10;
            int is_signed = 1;
            if (conv == 'u') { base = 10; is_signed = 0; }
            else if (conv == 'x' || conv == 'X' || conv == 'p') { base = 16; is_signed = 0; }
            else if (conv == 'o') { base = 8; is_signed = 0; }
            else if (conv == 'i') { base = 0; is_signed = 1; }
            else if (conv != 'd') break;
            int64_t val = 0;
            int cons = 0;
            if (!parse_int_base(p, base, is_signed, width, &val, &cons)) break;
            p += cons;
            if (!suppress) {
                uint32_t dst = arg_u32(c, mem, argi++, regs, 2);
                if (dst) {
                    if (is_ll && guest_ok(dst, 8)) st8(mem, dst, (uint64_t)val);
                    else if (is_short == 2 && guest_ok(dst, 1)) st1(mem, dst, (uint32_t)val);
                    else if (is_short == 1 && guest_ok(dst, 2)) st2(mem, dst, (uint32_t)val);
                    else if (guest_ok(dst, 4)) w32(mem, dst, (uint32_t)val);
                }
                matched++;
            }
        }
    }
    return (uint32_t)matched;
}

/* dlmalloc-style boundary-tag allocator in guest memory */
#define BLK_HDR       8u
#define BLK_USED      1u
#define BLK_PREV_USED 2u
#define BLK_ALIGN     7u
#define NBINS         32

typedef struct Block {
    uint32_t size;
    uint32_t prev_size;
} Block;

typedef struct FreeLinks {
    Block *next;
    Block *prev;
} FreeLinks;

#define BLK_MIN_PAYLOAD ((uint32_t)sizeof(FreeLinks))

static Block *g_bins[NBINS];
static Block *g_last;
static uint32_t g_top;
static uint32_t g_live;
static uint32_t g_peak_live;
#ifdef _WIN32
static CRITICAL_SECTION g_alloc_lock;
static INIT_ONCE g_alloc_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK alloc_init_once(PINIT_ONCE once, PVOID p, PVOID *ctx) {
    (void)once; (void)p; (void)ctx;
    InitializeCriticalSection(&g_alloc_lock);
    return TRUE;
}
static void lock_heap(void) {
    InitOnceExecuteOnce(&g_alloc_once, alloc_init_once, NULL, NULL);
    EnterCriticalSection(&g_alloc_lock);
}
static void unlock_heap(void) { LeaveCriticalSection(&g_alloc_lock); }
#else
static void lock_heap(void) {}
static void unlock_heap(void) {}
#endif

static inline uint32_t blk_size(const Block *b) { return b->size & ~7u; }
static inline int blk_used(const Block *b) { return (b->size & BLK_USED) != 0; }
static inline int blk_prev_used(const Block *b) { return (b->size & BLK_PREV_USED) != 0; }
static inline void blk_set(Block *b, uint32_t payload, int used, int prev_used) {
    b->size = payload | (used ? BLK_USED : 0u) | (prev_used ? BLK_PREV_USED : 0u);
}
static inline uint32_t blk_total(const Block *b) { return BLK_HDR + blk_size(b); }
static inline Block *blk_next(Block *b) { return (Block *)((uint8_t *)b + blk_total(b)); }
static inline Block *blk_prev(Block *b) { return (Block *)((uint8_t *)b - BLK_HDR - b->prev_size); }
static inline void *blk_payload(Block *b) { return (uint8_t *)b + BLK_HDR; }
static inline FreeLinks *blk_links(Block *b) { return (FreeLinks *)blk_payload(b); }

static int bin_index(uint32_t n) {
    int i = 0;
    uint32_t v = n >> 1;
    while (v) { v >>= 1; i++; }
    if (i >= NBINS) i = NBINS - 1;
    return i;
}

static void bin_insert(Block *b) {
    int i = bin_index(blk_size(b));
    FreeLinks *l = blk_links(b);
    l->prev = NULL;
    l->next = g_bins[i];
    if (g_bins[i]) blk_links(g_bins[i])->prev = b;
    g_bins[i] = b;
}

static void bin_remove(Block *b) {
    int i = bin_index(blk_size(b));
    FreeLinks *l = blk_links(b);
    if (l->prev) blk_links(l->prev)->next = l->next;
    else g_bins[i] = l->next;
    if (l->next) blk_links(l->next)->prev = l->prev;
    l->next = NULL;
    l->prev = NULL;
}

static Block *bin_find(uint32_t need) {
    for (int i = bin_index(need); i < NBINS; i++) {
        for (Block *b = g_bins[i]; b; b = blk_links(b)->next) {
            if (blk_size(b) >= need) return b;
        }
    }
    return NULL;
}

static Block *heap_extend(uint32_t need) {
    uint32_t want = need + BLK_HDR;
    uint32_t chunk = 256u * 1024u;
    if (want > chunk) chunk = (want + 0xFFFFu) & ~0xFFFFu;
    if (g_top == 0) g_top = GUEST_HEAP_BASE;

    if (g_last && !blk_used(g_last)) {
        Block *b = g_last;
        bin_remove(b);
        uint32_t grow = chunk;
        if (g_top + grow > guest_mem_size) grow = guest_mem_size - g_top;
        if (grow > 0) {
            blk_set(b, blk_size(b) + grow, 0, blk_prev_used(b));
            g_top += grow;
        }
        return blk_size(b) >= need ? b : NULL;
    }

    if (g_top + chunk > guest_mem_size) {
        chunk = guest_mem_size - g_top;
        if (chunk < want) return NULL;
    }
    Block *b = (Block *)(g_mem + g_top);
    blk_set(b, chunk - BLK_HDR, 0, g_last ? blk_used(g_last) : 1);
    b->prev_size = g_last ? blk_size(g_last) : 0;
    g_last = b;
    g_top += chunk;
    return b;
}

static void heap_free_block(Block *b) {
    uint32_t size = blk_size(b);
    if (g_last != b) {
        Block *n = blk_next(b);
        if (!blk_used(n)) {
            bin_remove(n);
            uint32_t merged = size + blk_total(n);
            blk_set(b, merged, 0, blk_prev_used(b));
            size = merged;
            if (g_last == n) g_last = b;
        }
    }
    if (!blk_prev_used(b)) {
        Block *p = blk_prev(b);
        bin_remove(p);
        uint32_t merged = blk_size(p) + blk_total(b);
        blk_set(p, merged, 0, blk_prev_used(p));
        if (g_last == b) g_last = p;
        b = p;
    }
    if (g_last != b) {
        Block *n = blk_next(b);
        n->prev_size = blk_size(b);
        n->size &= ~BLK_PREV_USED;
    }
    bin_insert(b);
}

static uint32_t gmalloc_locked(uint32_t n) {
    n = (n + BLK_ALIGN) & ~BLK_ALIGN;
    if (n < BLK_MIN_PAYLOAD) n = BLK_MIN_PAYLOAD;
    Block *b = bin_find(n);
    if (b) bin_remove(b);
    else {
        b = heap_extend(n);
        if (!b) return 0;
    }
    uint32_t size = blk_size(b);
    int prev_used = blk_prev_used(b);
    if (size >= n + BLK_HDR + BLK_MIN_PAYLOAD) {
        int was_last = (g_last == b);
        Block *rest = (Block *)((uint8_t *)b + BLK_HDR + n);
        blk_set(rest, size - n - BLK_HDR, 0, 1);
        rest->prev_size = n;
        blk_set(b, n, 1, prev_used);
        if (was_last) g_last = rest;
        else {
            Block *nn = blk_next(rest);
            nn->prev_size = blk_size(rest);
            nn->size &= ~BLK_PREV_USED;
        }
        bin_insert(rest);
    } else {
        blk_set(b, size, 1, prev_used);
        if (g_last != b) {
            Block *nn = blk_next(b);
            nn->prev_size = size;
            nn->size |= BLK_PREV_USED;
        }
    }
    g_live += blk_size(b);
    if (g_live > g_peak_live) g_peak_live = g_live;
    return (uint32_t)((uint8_t *)blk_payload(b) - g_mem);
}

static void gfree_locked(uint32_t p) {
    if (p < GUEST_HEAP_BASE || p >= g_top) return;
    Block *b = (Block *)(g_mem + p - BLK_HDR);
    if (!blk_used(b)) return;
    g_live -= blk_size(b);
    heap_free_block(b);
}

static uint32_t gmalloc(uint32_t n) {
    if (!g_mem) return 0;
    lock_heap();
    uint32_t r = gmalloc_locked(n);
    unlock_heap();
    return r;
}

static void gfree(uint32_t p) {
    if (!g_mem) return;
    lock_heap();
    gfree_locked(p);
    unlock_heap();
}

void imports_set_mem(uint8_t *mem) { g_mem = mem; vfs_set_mem(mem); }
uint32_t guest_malloc(uint32_t n) { return gmalloc(n); }
void guest_free(uint32_t p) { gfree(p); }

static uint32_t grealloc(uint32_t p, uint32_t n) {
    if (!p) return gmalloc(n);
    if (n == 0) { gfree(p); return 0; }
    lock_heap();
    uint32_t result = 0;
    uint32_t old_size = 0;
    if (p >= GUEST_HEAP_BASE && p < g_top) {
        Block *b = (Block *)(g_mem + p - BLK_HDR);
        if (blk_used(b)) old_size = blk_size(b);
    }
    if (old_size >= n) {
        result = p;
    } else {
        uint32_t q = gmalloc_locked(n);
        if (q) {
            uint32_t copy = old_size < n ? old_size : n;
            memcpy(g_mem + q, g_mem + p, copy);
            if (old_size) gfree_locked(p);
            result = q;
        }
    }
    unlock_heap();
    return result;
}

typedef struct {
    Cpu     *cpu;
    uint8_t *mem;
    uint32_t cmp_fn;
} GuestQsortCtx;

static void guest_swap_elem(uint8_t *a, uint8_t *b, uint32_t size) {
    uint8_t tmp[64];
    while (size > 0u) {
        uint32_t n = size > (uint32_t)sizeof(tmp) ? (uint32_t)sizeof(tmp) : size;
        memcpy(tmp, a, n);
        memcpy(a, b, n);
        memcpy(b, tmp, n);
        a += n;
        b += n;
        size -= n;
    }
}

static int guest_cmp_idx(const GuestQsortCtx *ctx, uint32_t base, uint32_t size,
                         uint32_t ia, uint32_t ib) {
    Cpu sub = *ctx->cpu;
    sub.r0 = base + ia * size;
    sub.r1 = base + ib * size;
    sub.lr = 0xDEADBEE0u;
    call_target(&sub, ctx->mem, ctx->cmp_fn);
    return (int)(int32_t)sub.r0;
}

static void guest_sift_down(const GuestQsortCtx *ctx, uint32_t base, uint32_t size,
                            uint32_t start, uint32_t count) {
    if (count < 2u) return;
    uint32_t root = start;
    while (root <= (count - 2u) / 2u) {
        uint32_t child = root * 2u + 1u;
        if (child + 1u < count &&
            guest_cmp_idx(ctx, base, size, child, child + 1u) < 0) {
            child++;
        }
        if (guest_cmp_idx(ctx, base, size, root, child) >= 0) {
            break;
        }
        guest_swap_elem(ctx->mem + base + root * size,
                        ctx->mem + base + child * size, size);
        root = child;
    }
}

static void guest_qsort(Cpu *c, uint8_t *mem, uint32_t base, uint32_t count,
                        uint32_t size, uint32_t cmp_fn) {
    GuestQsortCtx ctx = { c, mem, cmp_fn };
    for (uint32_t i = count / 2u; i > 0u; i--) {
        guest_sift_down(&ctx, base, size, i - 1u, count);
    }
    for (uint32_t end = count - 1u; end > 0u; end--) {
        guest_swap_elem(mem + base, mem + base + end * size, size);
        guest_sift_down(&ctx, base, size, 0u, end);
    }
}

static int streq(const char *a, const char *b) { return strcmp(a, b) == 0; }
static int is_prefix(const char *s, const char *p) { return strncmp(s, p, strlen(p)) == 0; }
static inline float f32_of(uint32_t bits) { float f; memcpy(&f, &bits, 4); return f; }
static inline uint32_t f32_bits(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
static double f64_of(uint32_t lo, uint32_t hi) {
    uint64_t b = ((uint64_t)hi << 32) | lo; double d; memcpy(&d, &b, 8); return d;
}
static void f64_to(double d, uint32_t *lo, uint32_t *hi) {
    uint64_t b; memcpy(&b, &d, 8); *lo = (uint32_t)b; *hi = (uint32_t)(b >> 32);
}

static void import_dispatch(Cpu *c, uint8_t *mem, const char *n) {
    /* --- C++ / unwind runtime --- */
    if (streq(n, "__cxa_atexit") || streq(n, "__aeabi_atexit") || streq(n, "__cxa_finalize")) {
        c->r0 = 0; return;
    }
    if (is_prefix(n, "_Unwind_") || is_prefix(n, "__gnu_unwind_") || is_prefix(n, "__gnu_Unwind_") || is_prefix(n, "__cxa_")) {
        c->r0 = 0; return;
    }

    /* --- ARM EABI soft-fp & division helpers --- */
    if (streq(n, "__aeabi_idiv")) {
        int32_t num = (int32_t)c->r0, den = (int32_t)c->r1;
        c->r0 = den ? (uint32_t)(num / den) : 0u;
        return;
    }
    if (streq(n, "__aeabi_idivmod")) {
        int32_t num = (int32_t)c->r0, den = (int32_t)c->r1;
        c->r0 = den ? (uint32_t)(num / den) : 0u;
        c->r1 = den ? (uint32_t)(num % den) : 0u;
        return;
    }
    if (streq(n, "__aeabi_uidiv")) {
        uint32_t num = c->r0, den = c->r1;
        c->r0 = den ? (num / den) : 0u;
        return;
    }
    if (streq(n, "__aeabi_uidivmod")) {
        uint32_t num = c->r0, den = c->r1;
        c->r0 = den ? (num / den) : 0u;
        c->r1 = den ? (num % den) : 0u;
        return;
    }
    if (streq(n, "__aeabi_uldivmod")) {
        uint64_t num = ((uint64_t)c->r1 << 32) | c->r0;
        uint64_t den = ((uint64_t)c->r3 << 32) | c->r2;
        uint64_t q = den ? (num / den) : 0ULL;
        uint64_t r = den ? (num % den) : 0ULL;
        c->r0 = (uint32_t)q; c->r1 = (uint32_t)(q >> 32);
        c->r2 = (uint32_t)r; c->r3 = (uint32_t)(r >> 32);
        return;
    }
    if (streq(n, "__aeabi_fadd"))  { c->r0 = f32_bits(f32_of(c->r0) + f32_of(c->r1)); return; }
    if (streq(n, "__aeabi_fmul"))  { c->r0 = f32_bits(f32_of(c->r0) * f32_of(c->r1)); return; }
    if (streq(n, "__aeabi_fdiv"))  { c->r0 = f32_bits(f32_of(c->r0) / f32_of(c->r1)); return; }
    if (streq(n, "__aeabi_fcmpeq")){ c->r0 = (f32_of(c->r0) == f32_of(c->r1)) ? 1u : 0u; return; }
    if (streq(n, "__aeabi_fcmpgt")){ c->r0 = (f32_of(c->r0) > f32_of(c->r1)) ? 1u : 0u; return; }
    if (streq(n, "__aeabi_f2d"))   { f64_to((double)f32_of(c->r0), &c->r0, &c->r1); return; }
    if (streq(n, "__aeabi_d2f"))   { c->r0 = f32_bits((float)f64_of(c->r0, c->r1)); return; }
    if (streq(n, "__aeabi_i2d"))   { f64_to((double)(int32_t)c->r0, &c->r0, &c->r1); return; }
    if (streq(n, "__aeabi_ul2d"))  { f64_to((double)(((uint64_t)c->r1 << 32) | c->r0), &c->r0, &c->r1); return; }
    if (streq(n, "__aeabi_d2iz"))  { c->r0 = (uint32_t)(int32_t)f64_of(c->r0, c->r1); return; }
    if (streq(n, "__aeabi_d2lz")) {
        int64_t v = (int64_t)f64_of(c->r0, c->r1);
        c->r0 = (uint32_t)(uint64_t)v;
        c->r1 = (uint32_t)((uint64_t)v >> 32);
        return;
    }
    if (streq(n, "__aeabi_dadd"))  { f64_to(f64_of(c->r0, c->r1) + f64_of(c->r2, c->r3), &c->r0, &c->r1); return; }
    if (streq(n, "__aeabi_dmul"))  { f64_to(f64_of(c->r0, c->r1) * f64_of(c->r2, c->r3), &c->r0, &c->r1); return; }
    if (streq(n, "__aeabi_dcmpeq")){ c->r0 = (f64_of(c->r0, c->r1) == f64_of(c->r2, c->r3)) ? 1u : 0u; return; }
    if (streq(n, "__aeabi_dcmpgt")){ c->r0 = (f64_of(c->r0, c->r1) > f64_of(c->r2, c->r3)) ? 1u : 0u; return; }

    /* --- Heap / memory / string --- */
    if (streq(n, "malloc")) { c->r0 = gmalloc(c->r0); return; }
    if (streq(n, "calloc")) {
        uint32_t total = c->r0 * c->r1;
        uint32_t p = gmalloc(total);
        if (p) memset(mem + p, 0, total);
        c->r0 = p;
        return;
    }
    if (streq(n, "realloc")) { c->r0 = grealloc(c->r0, c->r1); return; }
    if (streq(n, "free")) { gfree(c->r0); return; }
    if (streq(n, "memcpy")) { memcpy(hostp(c->r0, c->r2), hostp(c->r1, c->r2), c->r2); return; }
    if (streq(n, "memmove")) { memmove(hostp(c->r0, c->r2), hostp(c->r1, c->r2), c->r2); return; }
    if (streq(n, "memset")) { memset(hostp(c->r0, c->r2), (int)c->r1, c->r2); return; }
    if (streq(n, "memchr")) {
        void *p = memchr(hostp(c->r0, c->r2), (int)c->r1, c->r2);
        c->r0 = p ? (uint32_t)((uint8_t *)p - g_mem) : 0;
        return;
    }
    if (streq(n, "memcmp")) { c->r0 = (uint32_t)memcmp(hostp(c->r0, c->r2), hostp(c->r1, c->r2), c->r2); return; }
    if (streq(n, "strlen")) { c->r0 = (uint32_t)strlen((const char *)hostp(c->r0, 1)); return; }
    if (streq(n, "strcmp")) { c->r0 = (uint32_t)strcmp((const char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1)); return; }
    if (streq(n, "strncmp")) { c->r0 = (uint32_t)strncmp((const char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1), c->r2); return; }
    if (streq(n, "strcasecmp")) { c->r0 = (uint32_t)strcasecmp((const char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1)); return; }
    if (streq(n, "strcoll")) { c->r0 = (uint32_t)strcoll((const char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1)); return; }
    if (streq(n, "strxfrm")) {
        char *d = (char *)hostp(c->r0, 1);
        const char *s = (const char *)hostp(c->r1, 1);
        c->r0 = (s ? (uint32_t)strxfrm(d, s, c->r2) : 0u);
        return;
    }
    if (streq(n, "strchr")) {
        char *p = strchr((char *)hostp(c->r0, 1), (int)c->r1);
        c->r0 = p ? (uint32_t)(p - (char *)g_mem) : 0;
        return;
    }
    if (streq(n, "strrchr")) {
        char *p = strrchr((char *)hostp(c->r0, 1), (int)c->r1);
        c->r0 = p ? (uint32_t)(p - (char *)g_mem) : 0;
        return;
    }
    if (streq(n, "strstr")) {
        char *p = strstr((char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1));
        c->r0 = p ? (uint32_t)(p - (char *)g_mem) : 0;
        return;
    }
    if (streq(n, "strcpy")) { strcpy((char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1)); return; }
    if (streq(n, "strncpy")) { strncpy((char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1), c->r2); return; }
    if (streq(n, "strlcpy")) {
        char *d = (char *)hostp(c->r0, 1);
        const char *s = (const char *)hostp(c->r1, 1);
        size_t sz = c->r2, sl = s ? strlen(s) : 0;
        if (sz && d) {
            size_t copy = sl >= sz ? sz - 1 : sl;
            if (s) memcpy(d, s, copy);
            d[copy] = '\0';
        }
        c->r0 = (uint32_t)sl;
        return;
    }
    if (streq(n, "strcat")) { strcat((char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1)); return; }
    if (streq(n, "strncat")) {
        char *dst = (char *)hostp(c->r0, 1);
        const char *src = (const char *)hostp(c->r1, 1);
        size_t k = c->r2;
        char *p = dst + strlen(dst);
        while (k-- && *src) *p++ = *src++;
        *p = '\0';
        return;
    }
    if (streq(n, "strtok")) {
        char *s = c->r0 ? (char *)hostp(c->r0, 1) : NULL;
        const char *delim = (const char *)hostp(c->r1, 1);
        char *p = delim ? strtok(s, delim) : NULL;
        c->r0 = p ? (uint32_t)(p - (char *)g_mem) : 0;
        return;
    }
    if (streq(n, "sprintf")) {
        char buf[4096];
        const char *fmt = (const char *)hostp(c->r1, 1);
        if (!fmt) { c->r0 = 0; return; }
        format_va(buf, sizeof(buf), fmt, c, mem, (uint32_t[]){c->r2, c->r3}, 2);
        size_t len = strlen(buf);
        if (c->r0 + len + 1u <= guest_mem_size) memcpy(mem + c->r0, buf, len + 1u);
        c->r0 = (uint32_t)len;
        return;
    }
    if (streq(n, "snprintf")) {
        char buf[4096];
        const char *fmt = (const char *)hostp(c->r2, 1);
        if (!fmt) { c->r0 = 0; return; }
        format_va(buf, sizeof(buf), fmt, c, mem, (uint32_t[]){c->r3}, 1);
        size_t len = strlen(buf);
        if (c->r1 > 0 && c->r0 < guest_mem_size) {
            size_t copy = len >= c->r1 ? c->r1 - 1u : len;
            memcpy(mem + c->r0, buf, copy);
            mem[c->r0 + copy] = 0;
        }
        c->r0 = (uint32_t)len;
        return;
    }
    if (streq(n, "swprintf")) {
        uint32_t dst_w = c->r0;
        size_t max_w = c->r1;
        uint32_t fmt_w = c->r2;
        char fmt8[512];
        size_t fi = 0;
        while (fmt_w + fi * 4u + 4u <= guest_mem_size && fi + 1 < sizeof(fmt8)) {
            uint32_t ch = r32(mem, fmt_w + (uint32_t)fi * 4u);
            if (!ch) break;
            fmt8[fi++] = (ch < 0x80u) ? (char)ch : '?';
        }
        fmt8[fi] = '\0';
        char buf[4096];
        format_va(buf, sizeof(buf), fmt8, c, mem, (uint32_t[]){c->r3}, 1);
        size_t len = strlen(buf);
        if (max_w > 0 && dst_w && dst_w + max_w * 4u <= guest_mem_size) {
            size_t copy = len >= max_w ? max_w - 1u : len;
            for (size_t i = 0; i < copy; i++) w32(mem, dst_w + (uint32_t)i * 4u, (uint8_t)buf[i]);
            w32(mem, dst_w + (uint32_t)copy * 4u, 0u);
        }
        c->r0 = (len < max_w) ? (uint32_t)len : 0xFFFFFFFFu;
        return;
    }
    if (streq(n, "vsprintf")) {
        char buf[4096];
        const char *fmt = (const char *)hostp(c->r1, 1);
        if (!fmt) { c->r0 = 0; return; }
        format_valist(buf, sizeof(buf), fmt, mem, c->r2);
        size_t len = strlen(buf);
        if (c->r0 + len + 1u <= guest_mem_size) memcpy(mem + c->r0, buf, len + 1u);
        c->r0 = (uint32_t)len;
        return;
    }
    if (streq(n, "vsnprintf")) {
        char buf[4096];
        const char *fmt = (const char *)hostp(c->r2, 1);
        if (!fmt) { c->r0 = 0; return; }
        format_valist(buf, sizeof(buf), fmt, mem, c->r3);
        size_t len = strlen(buf);
        if (c->r1 > 0 && c->r0 < guest_mem_size) {
            size_t copy = len >= c->r1 ? c->r1 - 1u : len;
            memcpy(mem + c->r0, buf, copy);
            mem[c->r0 + copy] = 0;
        }
        c->r0 = (uint32_t)len;
        return;
    }
    if (streq(n, "sscanf")) { c->r0 = guest_sscanf(c, mem); return; }
    if (streq(n, "fscanf")) {
        char line[1024];
        if (!vfs_gets(line, sizeof(line), c->r0)) { c->r0 = 0xFFFFFFFFu; return; }
        const char *fmt = (const char *)hostp(c->r1, 1);
        if (!fmt) { c->r0 = 0xFFFFFFFFu; return; }
        if (guest_ok(ADDR_TM_SCRATCH + 128u, (uint32_t)sizeof(line))) {
            memcpy(mem + ADDR_TM_SCRATCH + 128u, line, sizeof(line));
            Cpu sub = *c;
            sub.r0 = ADDR_TM_SCRATCH + 128u;
            sub.r1 = c->r1;
            sub.r2 = c->r2;
            sub.r3 = c->r3;
            c->r0 = guest_sscanf(&sub, mem);
        } else {
            c->r0 = 0xFFFFFFFFu;
        }
        return;
    }
    if (streq(n, "atoi")) { const char *s = (const char *)hostp(c->r0, 1); c->r0 = s ? (uint32_t)(int32_t)atoi(s) : 0; return; }
    if (streq(n, "strtol")) {
        const char *s = (const char *)hostp(c->r0, 1);
        char *end = NULL;
        long v = s ? strtol(s, &end, (int)c->r2) : 0;
        if (c->r1) w32(mem, c->r1, end ? (uint32_t)((uint8_t *)end - g_mem) : 0);
        c->r0 = (uint32_t)(int32_t)v;
        return;
    }
    if (streq(n, "strtod")) {
        const char *s = (const char *)hostp(c->r0, 1);
        char *end = NULL;
        double v = s ? strtod(s, &end) : 0.0;
        if (c->r1) w32(mem, c->r1, end ? (uint32_t)((uint8_t *)end - g_mem) : 0);
        f64_to(v, &c->r0, &c->r1);
        return;
    }
    if (streq(n, "qsort")) {
        if (c->r1 > 1u && c->r2 > 0u && c->r3 &&
            (uint64_t)c->r0 + (uint64_t)c->r1 * (uint64_t)c->r2 <= (uint64_t)guest_mem_size) {
            guest_qsort(c, mem, c->r0, c->r1, c->r2, c->r3);
        }
        return;
    }
    if (streq(n, "basename")) {
        char *p = (char *)hostp(c->r0, 1);
        if (!p) { c->r0 = 0; return; }
        char *sl = strrchr(p, '/');
        c->r0 = sl ? (uint32_t)((sl + 1) - (char *)g_mem) : c->r0;
        return;
    }
    if (streq(n, "strerror")) {
        const char *msg = strerror((int)c->r0);
        put_str(mem, ADDR_STRERR_BUF, msg ? msg : "error");
        c->r0 = ADDR_STRERR_BUF;
        return;
    }

    /* --- ctype functions --- */
    if (streq(n, "isupper"))  { c->r0 = isupper((unsigned char)c->r0) ? 1u : 0u; return; }
    if (streq(n, "islower"))  { c->r0 = islower((unsigned char)c->r0) ? 1u : 0u; return; }
    if (streq(n, "isspace"))  { c->r0 = isspace((unsigned char)c->r0) ? 1u : 0u; return; }
    if (streq(n, "isxdigit")) { c->r0 = isxdigit((unsigned char)c->r0) ? 1u : 0u; return; }
    if (streq(n, "isalpha"))  { c->r0 = isalpha((unsigned char)c->r0) ? 1u : 0u; return; }
    if (streq(n, "isalnum"))  { c->r0 = isalnum((unsigned char)c->r0) ? 1u : 0u; return; }
    if (streq(n, "iscntrl"))  { c->r0 = iscntrl((unsigned char)c->r0) ? 1u : 0u; return; }
    if (streq(n, "isgraph"))  { c->r0 = isgraph((unsigned char)c->r0) ? 1u : 0u; return; }
    if (streq(n, "isprint"))  { c->r0 = isprint((unsigned char)c->r0) ? 1u : 0u; return; }
    if (streq(n, "ispunct"))  { c->r0 = ispunct((unsigned char)c->r0) ? 1u : 0u; return; }
    if (streq(n, "toupper"))  { c->r0 = (uint32_t)toupper((unsigned char)c->r0); return; }

    /* --- wide char (Android 32-bit wchar_t) --- */
    if (streq(n, "wcslen")) {
        uint32_t p = c->r0, len = 0;
        while (p + len * 4u + 4u <= guest_mem_size && r32(mem, p + len * 4u) != 0) len++;
        c->r0 = len;
        return;
    }
    if (streq(n, "wcscpy")) {
        uint32_t dst = c->r0, src = c->r1, i = 0;
        while (src + i * 4u + 4u <= guest_mem_size && dst + i * 4u + 4u <= guest_mem_size) {
            uint32_t ch = r32(mem, src + i * 4u);
            w32(mem, dst + i * 4u, ch);
            if (!ch) break;
            i++;
        }
        return;
    }
    if (streq(n, "wcscmp") || streq(n, "wcscoll")) {
        uint32_t a = c->r0, b = c->r1, i = 0;
        for (;; i++) {
            uint32_t ca = (a + i * 4u + 4u <= guest_mem_size) ? r32(mem, a + i * 4u) : 0;
            uint32_t cb = (b + i * 4u + 4u <= guest_mem_size) ? r32(mem, b + i * 4u) : 0;
            if (ca != cb) { c->r0 = (ca < cb) ? 0xFFFFFFFFu : 1u; return; }
            if (!ca) { c->r0 = 0; return; }
        }
    }
    if (streq(n, "wcsxfrm")) {
        uint32_t dst = c->r0, src = c->r1, nmax = c->r2, len = 0;
        while (src + len * 4u + 4u <= guest_mem_size && r32(mem, src + len * 4u) != 0) len++;
        if (dst && nmax > 0) {
            uint32_t copy = len < nmax ? len : (nmax - 1u);
            for (uint32_t i = 0; i < copy; i++) w32(mem, dst + i * 4u, r32(mem, src + i * 4u));
            w32(mem, dst + copy * 4u, 0u);
        }
        c->r0 = len;
        return;
    }
    if (streq(n, "wmemcpy")) {
        memcpy(hostp(c->r0, c->r2 * 4u), hostp(c->r1, c->r2 * 4u), c->r2 * 4u);
        return;
    }
    if (streq(n, "wmemmove")) {
        memmove(hostp(c->r0, c->r2 * 4u), hostp(c->r1, c->r2 * 4u), c->r2 * 4u);
        return;
    }
    if (streq(n, "wmemset")) {
        uint32_t dst = c->r0, ch = c->r1, cnt = c->r2;
        if (dst && guest_ok(dst, cnt * 4u)) {
            for (uint32_t i = 0; i < cnt; i++) w32(mem, dst + i * 4u, ch);
        }
        return;
    }
    if (streq(n, "wmemchr")) {
        uint32_t p = c->r0, ch = c->r1, cnt = c->r2;
        for (uint32_t i = 0; i < cnt; i++) {
            uint32_t a = p + i * 4u;
            if (!guest_ok(a, 4)) break;
            if (r32(mem, a) == ch) { c->r0 = a; return; }
        }
        c->r0 = 0;
        return;
    }
    if (streq(n, "wmemcmp")) {
        uint32_t a = c->r0, b = c->r1, cnt = c->r2;
        for (uint32_t i = 0; i < cnt; i++) {
            uint32_t va = r32(mem, a + i * 4u), vb = r32(mem, b + i * 4u);
            if (va != vb) { c->r0 = (va < vb) ? 0xFFFFFFFFu : 1u; return; }
        }
        c->r0 = 0;
        return;
    }
    if (streq(n, "towlower")) { c->r0 = (c->r0 < 256u) ? (uint32_t)tolower((int)c->r0) : c->r0; return; }
    if (streq(n, "towupper")) { c->r0 = (c->r0 < 256u) ? (uint32_t)toupper((int)c->r0) : c->r0; return; }
    if (streq(n, "btowc"))    { c->r0 = (c->r0 < 128u) ? c->r0 : 0xFFFFFFFFu; return; }
    if (streq(n, "wctob"))    { c->r0 = (c->r0 < 128u) ? c->r0 : 0xFFFFFFFFu; return; }
    if (streq(n, "wctype"))   { c->r0 = (uint32_t)wctype((const char *)hostp(c->r0, 1)); return; }
    if (streq(n, "iswctype")) { c->r0 = iswctype((wint_t)c->r0, (wctype_t)c->r1) ? 1u : 0u; return; }
    if (streq(n, "mbrtowc")) {
        uint32_t pwc = c->r0, saddr = c->r1, nmax = c->r2;
        if (!saddr) { c->r0 = 0; return; }
        if (nmax == 0) { c->r0 = 0xFFFFFFFEu; return; }
        uint8_t b = *(const uint8_t *)hostp(saddr, 1);
        if (pwc && guest_ok(pwc, 4)) w32(mem, pwc, (uint32_t)b);
        c->r0 = b ? 1u : 0u;
        return;
    }
    if (streq(n, "wcrtomb")) {
        uint32_t saddr = c->r0, wc = c->r1;
        if (!saddr) { c->r0 = 1u; return; }
        if (guest_ok(saddr, 1)) mem[saddr] = (wc < 256u) ? (uint8_t)wc : '?';
        c->r0 = 1u;
        return;
    }
    if (streq(n, "getwc"))   { c->r0 = (uint32_t)vfs_getc(c->r0); return; }
    if (streq(n, "ungetwc")) { c->r0 = (uint32_t)vfs_ungetc((int)c->r0, c->r1); return; }
    if (streq(n, "putwc"))   { c->r0 = (uint32_t)vfs_putc((int)c->r0, c->r1); return; }
    if (streq(n, "wcsftime")) {
        uint32_t dst_w = c->r0, max_w = c->r1, fmt_w = c->r2, src = c->r3;
        char fmt8[256], out8[512];
        size_t fi = 0;
        while (fmt_w + fi * 4u + 4u <= guest_mem_size && fi + 1 < sizeof(fmt8)) {
            uint32_t ch = r32(mem, fmt_w + (uint32_t)fi * 4u);
            if (!ch) break;
            fmt8[fi++] = (ch < 0x80u) ? (char)ch : '?';
        }
        fmt8[fi] = '\0';
        struct tm t;
        memset(&t, 0, sizeof(t));
        if (src && guest_ok(src, 36)) {
            t.tm_sec = (int)r32(mem, src + 0u); t.tm_min = (int)r32(mem, src + 4u);
            t.tm_hour = (int)r32(mem, src + 8u); t.tm_mday = (int)r32(mem, src + 12u);
            t.tm_mon = (int)r32(mem, src + 16u); t.tm_year = (int)r32(mem, src + 20u);
            t.tm_wday = (int)r32(mem, src + 24u); t.tm_yday = (int)r32(mem, src + 28u);
            t.tm_isdst = (int)r32(mem, src + 32u);
        }
        size_t nwritten = strftime(out8, sizeof(out8), fmt8, &t);
        if (nwritten && dst_w && nwritten < max_w && guest_ok(dst_w, (uint32_t)((nwritten + 1u) * 4u))) {
            for (size_t i = 0; i <= nwritten; i++) w32(mem, dst_w + (uint32_t)i * 4u, (uint8_t)out8[i]);
            c->r0 = (uint32_t)nwritten;
        } else {
            c->r0 = 0;
        }
        return;
    }

    /* --- 48-bit PRNG --- */
    {
        static uint64_t s48 = 0x1234ABCD330EULL;
        if (streq(n, "lrand48")) {
            s48 = (s48 * 0x5DEECE66DULL + 0xBULL) & 0xFFFFFFFFFFFFULL;
            c->r0 = (uint32_t)(s48 >> 17);
            return;
        }
        if (streq(n, "srand48")) {
            s48 = (((uint64_t)(uint32_t)c->r0) << 16) | 0x330EULL;
            return;
        }
    }

    /* --- time --- */
    if (streq(n, "gettimeofday")) {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        if (c->r0 && guest_ok(c->r0, 8)) {
            w32(mem, c->r0, (uint32_t)tv.tv_sec);
            w32(mem, c->r0 + 4u, (uint32_t)tv.tv_usec);
        }
        if (c->r1 && guest_ok(c->r1, 8)) { w32(mem, c->r1, 0); w32(mem, c->r1 + 4u, 0); }
        c->r0 = 0;
        return;
    }
    if (streq(n, "time")) {
        time_t t = time(NULL);
        if (c->r0 && guest_ok(c->r0, 4)) w32(mem, c->r0, (uint32_t)t);
        c->r0 = (uint32_t)t;
        return;
    }
    if (streq(n, "localtime_r") || streq(n, "gmtime")) {
        time_t tt = (time_t)(int32_t)r32(mem, c->r0);
        struct tm *p = streq(n, "gmtime") ? gmtime(&tt) : localtime(&tt);
        uint32_t dst = streq(n, "gmtime") ? ADDR_TM_SCRATCH : c->r1;
        if (p && dst && guest_ok(dst, 36)) {
            w32(mem, dst + 0u, (uint32_t)p->tm_sec);
            w32(mem, dst + 4u, (uint32_t)p->tm_min);
            w32(mem, dst + 8u, (uint32_t)p->tm_hour);
            w32(mem, dst + 12u, (uint32_t)p->tm_mday);
            w32(mem, dst + 16u, (uint32_t)p->tm_mon);
            w32(mem, dst + 20u, (uint32_t)p->tm_year);
            w32(mem, dst + 24u, (uint32_t)p->tm_wday);
            w32(mem, dst + 28u, (uint32_t)p->tm_yday);
            w32(mem, dst + 32u, (uint32_t)p->tm_isdst);
            c->r0 = dst;
        } else {
            c->r0 = 0;
        }
        return;
    }
    if (streq(n, "strftime")) {
        char *dst = (char *)hostp(c->r0, 1);
        const char *fmt = (const char *)hostp(c->r2, 1);
        uint32_t src = c->r3;
        if (!dst || !fmt || !src) { c->r0 = 0; return; }
        struct tm t;
        memset(&t, 0, sizeof(t));
        t.tm_sec   = (int)r32(mem, src + 0u);
        t.tm_min   = (int)r32(mem, src + 4u);
        t.tm_hour  = (int)r32(mem, src + 8u);
        t.tm_mday  = (int)r32(mem, src + 12u);
        t.tm_mon   = (int)r32(mem, src + 16u);
        t.tm_year  = (int)r32(mem, src + 20u);
        t.tm_wday  = (int)r32(mem, src + 24u);
        t.tm_yday  = (int)r32(mem, src + 28u);
        t.tm_isdst = (int)r32(mem, src + 32u);
        c->r0 = (uint32_t)strftime(dst, c->r1, fmt, &t);
        return;
    }

    /* --- stdio / POSIX / VFS --- */
    if (streq(n, "fopen")) {
        c->r0 = vfs_open((const char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1));
        return;
    }
    if (streq(n, "fread") || streq(n, "fwrite")) {
        uint64_t total = (uint64_t)c->r1 * c->r2;
        void *buf = hostp(c->r0, (uint32_t)total);
        if (!buf) { c->r0 = 0; return; }
        c->r0 = streq(n, "fread") ? vfs_read(c->r3, buf, c->r1, c->r2)
                                  : vfs_write(c->r3, buf, c->r1, c->r2);
        return;
    }
    if (streq(n, "fclose")) { c->r0 = (uint32_t)vfs_close(c->r0); return; }
    if (streq(n, "fseek"))  { c->r0 = (uint32_t)vfs_seek(c->r0, (int32_t)c->r1, (int)c->r2); return; }
    if (streq(n, "ftell"))  { c->r0 = (uint32_t)vfs_tell(c->r0); return; }
    if (streq(n, "fflush")) { c->r0 = (uint32_t)vfs_flush(c->r0); return; }
    if (streq(n, "getc"))   { c->r0 = (uint32_t)vfs_getc(c->r0); return; }
    if (streq(n, "ungetc")) { c->r0 = (uint32_t)vfs_ungetc((int)c->r0, c->r1); return; }
    if (streq(n, "fputc") || streq(n, "putc")) { c->r0 = (uint32_t)vfs_putc((int)c->r0, c->r1); return; }
    if (streq(n, "fputs")) {
        const char *s = (const char *)hostp(c->r0, 1);
        c->r0 = s ? (uint32_t)vfs_puts(s, c->r1) : 0;
        return;
    }
    if (streq(n, "fdopen"))   { c->r0 = vfs_fdopen((int)c->r0, (const char *)hostp(c->r1, 1)); return; }
    if (streq(n, "fileno"))   { c->r0 = (uint32_t)vfs_fileno(c->r0); return; }
    if (streq(n, "ioctl"))    { c->r0 = 0xFFFFFFFFu; return; }
    if (streq(n, "stat"))     { c->r0 = (uint32_t)vfs_stat((const char *)hostp(c->r0, 1), hostp(c->r1, 96)); return; }
    if (streq(n, "fstat"))    { c->r0 = (uint32_t)vfs_fstat_fd((int)c->r0, hostp(c->r1, 96)); return; }
    if (streq(n, "lseek"))    { c->r0 = (uint32_t)vfs_lseek_fd((int)c->r0, (int32_t)c->r1, (int)c->r2); return; }
    if (streq(n, "read")) {
        void *dst = hostp(c->r1, c->r2);
        c->r0 = dst ? (uint32_t)vfs_read_fd((int)c->r0, dst, c->r2) : 0xFFFFFFFFu;
        return;
    }
    if (streq(n, "write")) {
        const void *src = hostp(c->r1, c->r2);
        c->r0 = src ? (uint32_t)vfs_write_fd((int)c->r0, src, c->r2) : 0xFFFFFFFFu;
        return;
    }
    if (streq(n, "writev")) {
        int fd = (int)c->r0;
        uint32_t iov = c->r1, iovcnt = c->r2;
        uint32_t total = 0;
        for (uint32_t i = 0; i < iovcnt; i++) {
            uint32_t ptr = r32(mem, iov + i * 8u);
            uint32_t len = r32(mem, iov + i * 8u + 4u);
            const void *src = ptr ? hostp(ptr, len) : NULL;
            if (fd <= 2 && src && len) {
                fwrite(src, 1, len, stderr);
                total += len;
            } else if (src && len) {
                int w = vfs_write_fd(fd, src, len);
                if (w > 0) total += (uint32_t)w;
            }
        }
        c->r0 = total;
        return;
    }
    if (streq(n, "close"))  { c->r0 = (uint32_t)vfs_close_fd((int)c->r0); return; }
    if (streq(n, "chdir"))  { vfs_chdir((const char *)hostp(c->r0, 1)); c->r0 = 0; return; }
    if (streq(n, "setvbuf")) { c->r0 = 0; return; }
    if (streq(n, "fcntl"))   { c->r0 = 0; return; }
    if (streq(n, "uname")) {
        if (c->r0 && guest_ok(c->r0, 390)) {
            memset(mem + c->r0, 0, 390);
            put_str(mem, c->r0 + 0u,   "Linux");
            put_str(mem, c->r0 + 65u,  "localhost");
            put_str(mem, c->r0 + 130u, "2.6.35");
            put_str(mem, c->r0 + 195u, "#1");
            put_str(mem, c->r0 + 260u, "armv7l");
        }
        c->r0 = 0;
        return;
    }

    /* --- offline network failure stubs --- */
    if (streq(n, "socket") || streq(n, "connect") || streq(n, "bind") ||
        streq(n, "listen") || streq(n, "accept") || streq(n, "send") ||
        streq(n, "sendto") || streq(n, "recv") || streq(n, "recvfrom") ||
        streq(n, "setsockopt") || streq(n, "getsockopt") || streq(n, "getsockname") ||
        streq(n, "poll") || streq(n, "select") || streq(n, "getaddrinfo")) {
        if (g_errno && guest_ok(g_errno, 4)) w32(mem, g_errno, 111u);
        c->r0 = (streq(n, "getaddrinfo")) ? 0xFFFFFFFEu : 0xFFFFFFFFu;
        return;
    }
    if (streq(n, "freeaddrinfo")) { return; }
    if (streq(n, "gethostbyname")) { c->r0 = 0; return; }
    if (streq(n, "gethostname")) {
        char *dst = (char *)hostp(c->r0, c->r1);
        if (dst && c->r1 > 0) snprintf(dst, c->r1, "localhost");
        c->r0 = 0;
        return;
    }
    if (streq(n, "inet_addr")) { c->r0 = 0xFFFFFFFFu; return; }
    if (streq(n, "inet_ntoa")) { put_str(mem, ADDR_STRERR_BUF, "127.0.0.1"); c->r0 = ADDR_STRERR_BUF; return; }

    /* --- env / identity / misc POSIX --- */
    if (streq(n, "__errno"))   { c->r0 = g_errno; return; }
    if (streq(n, "getenv"))    { c->r0 = 0; return; }
    if (streq(n, "setlocale")) { put_str(mem, ADDR_LOCALE_STR, "C"); c->r0 = ADDR_LOCALE_STR; return; }
    if (streq(n, "sigaction") || streq(n, "setjmp") || streq(n, "longjmp")) { c->r0 = 0; return; }
    if (streq(n, "sched_yield")) {
#ifdef _WIN32
        SwitchToThread();
#endif
        c->r0 = 0; return;
    }
    if (streq(n, "exit") || streq(n, "abort") || streq(n, "__stack_chk_fail")) {
        fprintf(stderr, "import: %s(r0=0x%08x) sp=0x%08x lr=0x%08x -> terminating\n",
                n, c->r0, c->sp, c->lr);
        guest_dump_call_ring();
        exit(3);
    }

    /* --- pthread --- */
#ifdef _WIN32
    if (streq(n, "pthread_once")) {
        uint32_t once = c->r0, init_fn = c->r1;
        lock_heap();
        int run = (once && guest_ok(once, 4) && r32(mem, once) == 0);
        if (run) w32(mem, once, 1u);
        unlock_heap();
        if (run && init_fn) {
            Cpu sub = *c;
            sub.lr = 0xDEADBEE0u;
            call_target(&sub, mem, init_fn);
        }
        c->r0 = 0;
        return;
    }
    if (streq(n, "pthread_create")) { c->r0 = (uint32_t)thread_win32_create(mem, guest_mem_size, c->r0, c->r2, c->r3); return; }
    if (streq(n, "pthread_join"))   { c->r0 = (uint32_t)thread_win32_join(mem, c->r0, c->r1); return; }
    if (streq(n, "pthread_self"))   { c->r0 = thread_win32_self(); return; }
    if (streq(n, "pthread_exit"))   { ExitThread(0); return; }
    if (streq(n, "pthread_kill") || streq(n, "pthread_setschedparam")) { c->r0 = 0; return; }
    if (streq(n, "pthread_mutex_init"))    { c->r0 = (uint32_t)thread_win32_mutex_init(mem, guest_mem_size, c->r0); return; }
    if (streq(n, "pthread_mutex_lock"))    { c->r0 = (uint32_t)thread_win32_mutex_lock(mem, guest_mem_size, c->r0); return; }
    if (streq(n, "pthread_mutex_trylock")) { c->r0 = (uint32_t)thread_win32_mutex_trylock(mem, guest_mem_size, c->r0); return; }
    if (streq(n, "pthread_mutex_unlock"))  { c->r0 = (uint32_t)thread_win32_mutex_unlock(mem, guest_mem_size, c->r0); return; }
    if (streq(n, "pthread_mutex_destroy")) { c->r0 = (uint32_t)thread_win32_mutex_destroy(mem, guest_mem_size, c->r0); return; }
    if (streq(n, "pthread_cond_broadcast")) { c->r0 = (uint32_t)thread_win32_cond_broadcast(mem, guest_mem_size, c->r0); return; }
    if (streq(n, "pthread_cond_wait"))      { c->r0 = (uint32_t)thread_win32_cond_wait(mem, guest_mem_size, c->r0, c->r1); return; }
    if (streq(n, "pthread_key_create"))     { c->r0 = (uint32_t)thread_win32_key_create(mem, guest_mem_size, c->r0, c->r1); return; }
    if (streq(n, "pthread_key_delete"))     { c->r0 = (uint32_t)thread_win32_key_delete(c->r0); return; }
    if (streq(n, "pthread_getspecific"))    { c->r0 = thread_win32_getspecific(c->r0); return; }
    if (streq(n, "pthread_setspecific"))    { c->r0 = (uint32_t)thread_win32_setspecific(c->r0, c->r1); return; }
    if (streq(n, "usleep")) {
        uint32_t us = c->r0;
        if (us < 1000u) SwitchToThread();
        else Sleep((DWORD)((us + 999u) / 1000u));
        c->r0 = 0;
        return;
    }
    if (streq(n, "nanosleep")) {
        uint32_t req = c->r0;
        uint64_t us = 0;
        if (req && guest_ok(req, 8)) {
            us = (uint64_t)r32(mem, req) * 1000000u + (uint64_t)r32(mem, req + 4u) / 1000u;
        }
        if (us < 1000u) SwitchToThread();
        else Sleep((DWORD)((us + 999u) / 1000u));
        c->r0 = 0;
        return;
    }
#endif
    if (is_prefix(n, "pthread_")) { c->r0 = 0; return; }

    /* --- logging --- */
    if (streq(n, "__android_log_print")) {
        char buf[2048];
        const char *tag = (const char *)hostp(c->r1, 1);
        const char *fmt = (const char *)hostp(c->r2, 1);
        if (fmt) format_va(buf, sizeof(buf), fmt, c, mem, (uint32_t[]){c->r3}, 1);
        else buf[0] = '\0';
        fprintf(stderr, "[android] %s: %s\n", tag ? tag : "?", buf);
        c->r0 = 0;
        return;
    }
    if (streq(n, "printf")) {
        char buf[2048];
        const char *fmt = (const char *)hostp(c->r0, 1);
        if (fmt) { format_va(buf, sizeof(buf), fmt, c, mem, (uint32_t[]){c->r1, c->r2, c->r3}, 3); fputs(buf, stderr); }
        c->r0 = 0;
        return;
    }
    if (streq(n, "fprintf")) {
        char buf[2048];
        const char *fmt = (const char *)hostp(c->r1, 1);
        size_t len = 0;
        if (fmt) {
            format_va(buf, sizeof(buf), fmt, c, mem, (uint32_t[]){c->r2, c->r3}, 2);
            len = strlen(buf);
            if (c->r0 >= GUEST_FILE_BASE && c->r0 < GUEST_FILE_END) {
                vfs_write(c->r0, buf, 1u, (uint32_t)len);
            } else {
                fputs(buf, stderr);
            }
        }
        c->r0 = (uint32_t)len;
        return;
    }
    if (streq(n, "puts")) { const char *s = (const char *)hostp(c->r0, 1); if (s) fprintf(stderr, "%s\n", s); c->r0 = 0; return; }

    /* --- math --- */
    if (streq(n, "sin"))   { f64_to(sin(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "cos"))   { f64_to(cos(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "tan"))   { f64_to(tan(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "sinh"))  { f64_to(sinh(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "cosh"))  { f64_to(cosh(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "tanh"))  { f64_to(tanh(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "asin"))  { f64_to(asin(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "acos"))  { f64_to(acos(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "atan"))  { f64_to(atan(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "atan2")) { f64_to(atan2(f64_of(c->r0, c->r1), f64_of(c->r2, c->r3)), &c->r0, &c->r1); return; }
    if (streq(n, "sqrt"))  { f64_to(sqrt(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "pow"))   { f64_to(pow(f64_of(c->r0, c->r1), f64_of(c->r2, c->r3)), &c->r0, &c->r1); return; }
    if (streq(n, "exp"))   { f64_to(exp(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "log"))   { f64_to(log(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "log10")) { f64_to(log10(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "floor")) { f64_to(floor(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "ceil"))  { f64_to(ceil(f64_of(c->r0, c->r1)), &c->r0, &c->r1); return; }
    if (streq(n, "fmod"))  { f64_to(fmod(f64_of(c->r0, c->r1), f64_of(c->r2, c->r3)), &c->r0, &c->r1); return; }
    if (streq(n, "ldexp")) { f64_to(ldexp(f64_of(c->r0, c->r1), (int32_t)c->r2), &c->r0, &c->r1); return; }
    if (streq(n, "frexp")) {
        int exp_v = 0;
        double r = frexp(f64_of(c->r0, c->r1), &exp_v);
        if (c->r2 && guest_ok(c->r2, 4)) w32(mem, c->r2, (uint32_t)(int32_t)exp_v);
        f64_to(r, &c->r0, &c->r1);
        return;
    }
    if (streq(n, "modf")) {
        double iptr = 0.0;
        double r = modf(f64_of(c->r0, c->r1), &iptr);
        if (c->r2 && guest_ok(c->r2, 8)) {
            uint32_t lo, hi;
            f64_to(iptr, &lo, &hi);
            w32(mem, c->r2, lo);
            w32(mem, c->r2 + 4u, hi);
        }
        f64_to(r, &c->r0, &c->r1);
        return;
    }

    /* --- GLES2 bridge / M2 stubs --- */
    if (n[0] == 'g' && n[1] == 'l' && gl_bridge_call(c, mem, n)) return;
    if (streq(n, "glGetError")) { c->r0 = 0; return; }
    if (streq(n, "glGetString")) {
        uint32_t a = 0;
        switch (c->r0) {
        case 0x1F00: a = ADDR_GL_STR_BASE + 0x100u; put_str(g_mem, a, "Imagination Technologies"); break;
        case 0x1F01: a = ADDR_GL_STR_BASE + 0x200u; put_str(g_mem, a, "PowerVR SGX 540"); break;
        case 0x1F02: a = ADDR_GL_STR_BASE + 0x000u; put_str(g_mem, a, "OpenGL ES 2.0"); break;
        case 0x1F03: a = ADDR_GL_STR_BASE + 0x300u; put_str(g_mem, a,
            "GL_IMG_texture_compression_pvrtc GL_OES_texture_npot "
            "GL_OES_compressed_ETC1_RGB8_texture GL_AMD_compressed_ATC_texture "
            "GL_EXT_texture_compression_dxt1"); break;
        case 0x8B8C: a = ADDR_GL_STR_BASE + 0x400u; put_str(g_mem, a, "OpenGL ES GLSL ES 1.00"); break;
        default: break;
        }
        c->r0 = a;
        return;
    }
    if (streq(n, "glGetIntegerv")) {
        int sw = platform_width(), sh = platform_height();
        uint32_t pname = c->r0, dst = c->r1;
        if (pname == 0x0D3A) { w32(mem, dst, (uint32_t)sw); w32(mem, dst + 4u, (uint32_t)sh); }
        else if (pname == 0x0BA2 || pname == 0x0C10) {
            w32(mem, dst, 0); w32(mem, dst + 4u, 0);
            w32(mem, dst + 8u, (uint32_t)sw); w32(mem, dst + 12u, (uint32_t)sh);
        } else {
            w32(mem, dst, 2048u);
        }
        return;
    }
    if (streq(n, "glCreateShader") || streq(n, "glCreateProgram")) { c->r0 = g_gl_id++; return; }
    if (streq(n, "glGetShaderiv") || streq(n, "glGetProgramiv")) {
        w32(mem, c->r2, (c->r1 == 0x8B81 || c->r1 == 0x8B82) ? 1u : 0u);
        return;
    }
    if (streq(n, "glGetAttribLocation") || streq(n, "glGetUniformLocation")) { c->r0 = 0xFFFFFFFFu; return; }
    if (streq(n, "glGenBuffers") || streq(n, "glGenTextures") ||
        streq(n, "glGenFramebuffers") || streq(n, "glGenRenderbuffers")) {
        for (uint32_t i = 0; i < c->r0; i++) w32(mem, c->r1 + i * 4u, g_gl_id++);
        return;
    }
    if (streq(n, "glCheckFramebufferStatus")) { c->r0 = 0x8CD5u; return; }

    c->r0 = 0;
}

typedef void (*PltHandlerFn)(Cpu *c, uint8_t *mem);
static PltHandlerFn g_plt_fn[IMPORT_COUNT];
static uint8_t g_plt_state[IMPORT_COUNT];

static void plt_malloc(Cpu *c, uint8_t *m)  { (void)m; c->r0 = gmalloc(c->r0); }
static void plt_free(Cpu *c, uint8_t *m)    { (void)m; gfree(c->r0); }
static void plt_realloc(Cpu *c, uint8_t *m) { (void)m; c->r0 = grealloc(c->r0, c->r1); }
static void plt_memcpy(Cpu *c, uint8_t *m)  { (void)m; memcpy(hostp(c->r0, c->r2), hostp(c->r1, c->r2), c->r2); }
static void plt_memmove(Cpu *c, uint8_t *m) { (void)m; memmove(hostp(c->r0, c->r2), hostp(c->r1, c->r2), c->r2); }
static void plt_memset(Cpu *c, uint8_t *m)  { (void)m; memset(hostp(c->r0, c->r2), (int)c->r1, c->r2); }
static void plt_memcmp(Cpu *c, uint8_t *m)  { (void)m; c->r0 = (uint32_t)memcmp(hostp(c->r0, c->r2), hostp(c->r1, c->r2), c->r2); }
static void plt_strlen(Cpu *c, uint8_t *m)  { (void)m; c->r0 = (uint32_t)strlen((const char *)hostp(c->r0, 1)); }
static void plt_strcmp(Cpu *c, uint8_t *m)  { (void)m; c->r0 = (uint32_t)strcmp((const char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1)); }
static void plt_strncmp(Cpu *c, uint8_t *m) { (void)m; c->r0 = (uint32_t)strncmp((const char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1), c->r2); }
static void plt_strcasecmp(Cpu *c, uint8_t *m) { (void)m; c->r0 = (uint32_t)strcasecmp((const char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1)); }
static void plt_strcpy(Cpu *c, uint8_t *m)  { (void)m; strcpy((char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1)); }
static void plt_strncpy(Cpu *c, uint8_t *m) { (void)m; strncpy((char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1), c->r2); }
static void plt_strchr(Cpu *c, uint8_t *m)  { (void)m; char *p = strchr((char *)hostp(c->r0, 1), (int)c->r1); c->r0 = p ? (uint32_t)(p - (char *)g_mem) : 0; }
static void plt_strrchr(Cpu *c, uint8_t *m) { (void)m; char *p = strrchr((char *)hostp(c->r0, 1), (int)c->r1); c->r0 = p ? (uint32_t)(p - (char *)g_mem) : 0; }
static void plt_strstr(Cpu *c, uint8_t *m)  { (void)m; char *p = strstr((char *)hostp(c->r0, 1), (const char *)hostp(c->r1, 1)); c->r0 = p ? (uint32_t)(p - (char *)g_mem) : 0; }
static void plt_atoi(Cpu *c, uint8_t *m)    { (void)m; const char *s = (const char *)hostp(c->r0, 1); c->r0 = s ? (uint32_t)(int32_t)atoi(s) : 0; }
static void plt_errno(Cpu *c, uint8_t *m)   { (void)m; c->r0 = g_errno; }
static void plt_aeabi_idiv(Cpu *c, uint8_t *m)   { (void)m; int32_t d = (int32_t)c->r1; c->r0 = d ? (uint32_t)((int32_t)c->r0 / d) : 0u; }
static void plt_aeabi_uidiv(Cpu *c, uint8_t *m)  { (void)m; uint32_t d = c->r1; c->r0 = d ? (c->r0 / d) : 0u; }
static void plt_aeabi_idivmod(Cpu *c, uint8_t *m){ (void)m; int32_t n = (int32_t)c->r0, d = (int32_t)c->r1; c->r0 = d ? (uint32_t)(n / d) : 0u; c->r1 = d ? (uint32_t)(n % d) : 0u; }
static void plt_aeabi_uidivmod(Cpu *c, uint8_t *m){ (void)m; uint32_t n = c->r0, d = c->r1; c->r0 = d ? (n / d) : 0u; c->r1 = d ? (n % d) : 0u; }
static void plt_gettimeofday(Cpu *c, uint8_t *m) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    if (c->r0 && guest_ok(c->r0, 8)) {
        w32(m, c->r0, (uint32_t)tv.tv_sec);
        w32(m, c->r0 + 4u, (uint32_t)tv.tv_usec);
    }
    if (c->r1 && guest_ok(c->r1, 8)) { w32(m, c->r1, 0); w32(m, c->r1 + 4u, 0); }
    c->r0 = 0;
}

#ifdef _WIN32
static void plt_pthread_self(Cpu *c, uint8_t *m)  { (void)m; c->r0 = thread_win32_self(); }
static void plt_mutex_lock(Cpu *c, uint8_t *m)    { c->r0 = (uint32_t)thread_win32_mutex_lock(m, guest_mem_size, c->r0); }
static void plt_mutex_trylock(Cpu *c, uint8_t *m) { c->r0 = (uint32_t)thread_win32_mutex_trylock(m, guest_mem_size, c->r0); }
static void plt_mutex_unlock(Cpu *c, uint8_t *m)  { c->r0 = (uint32_t)thread_win32_mutex_unlock(m, guest_mem_size, c->r0); }
static void plt_getspecific(Cpu *c, uint8_t *m)   { (void)m; c->r0 = thread_win32_getspecific(c->r0); }
static void plt_setspecific(Cpu *c, uint8_t *m)   { (void)m; c->r0 = (uint32_t)thread_win32_setspecific(c->r0, c->r1); }
#endif

#define DEF_PLT_F64_1(fn) static void plt_##fn(Cpu *c, uint8_t *m) { (void)m; f64_to(fn(f64_of(c->r0, c->r1)), &c->r0, &c->r1); }
#define DEF_PLT_F64_2(fn) static void plt_##fn(Cpu *c, uint8_t *m) { (void)m; f64_to(fn(f64_of(c->r0, c->r1), f64_of(c->r2, c->r3)), &c->r0, &c->r1); }

DEF_PLT_F64_1(sqrt)   DEF_PLT_F64_1(sin)   DEF_PLT_F64_1(cos)   DEF_PLT_F64_1(tan)
DEF_PLT_F64_1(exp)    DEF_PLT_F64_1(log)   DEF_PLT_F64_1(log10)
DEF_PLT_F64_1(floor)  DEF_PLT_F64_1(ceil)
DEF_PLT_F64_2(atan2)  DEF_PLT_F64_2(pow)   DEF_PLT_F64_2(fmod)

static PltHandlerFn resolve_plt_direct(const char *n) {
    if (n[0] == 'g' && n[1] == 'l') {
        GlHandlerFn glfn = gl_bridge_lookup(n);
        if (glfn) return glfn;
    }
    static const struct { const char *name; PltHandlerFn fn; } k_fast[] = {
        { "__errno",             plt_errno },
        { "__aeabi_idiv",        plt_aeabi_idiv },
        { "__aeabi_uidiv",       plt_aeabi_uidiv },
        { "__aeabi_idivmod",     plt_aeabi_idivmod },
        { "__aeabi_uidivmod",    plt_aeabi_uidivmod },
        { "malloc",              plt_malloc },
        { "realloc",             plt_realloc },
        { "free",                plt_free },
        { "memcpy",              plt_memcpy },
        { "memmove",             plt_memmove },
        { "memset",              plt_memset },
        { "memcmp",              plt_memcmp },
        { "strlen",              plt_strlen },
        { "strcmp",              plt_strcmp },
        { "strncmp",             plt_strncmp },
        { "strcasecmp",          plt_strcasecmp },
        { "strcpy",              plt_strcpy },
        { "strncpy",             plt_strncpy },
        { "strchr",              plt_strchr },
        { "strrchr",             plt_strrchr },
        { "strstr",              plt_strstr },
        { "atoi",                plt_atoi },
        { "gettimeofday",        plt_gettimeofday },
#ifdef _WIN32
        { "pthread_self",          plt_pthread_self },
        { "pthread_mutex_lock",    plt_mutex_lock },
        { "pthread_mutex_trylock", plt_mutex_trylock },
        { "pthread_mutex_unlock",  plt_mutex_unlock },
        { "pthread_getspecific",   plt_getspecific },
        { "pthread_setspecific",   plt_setspecific },
#endif
        { "sqrt",   plt_sqrt },   { "sin",    plt_sin },    { "cos",    plt_cos },   { "tan",   plt_tan },
        { "exp",    plt_exp },    { "log",    plt_log },    { "log10",  plt_log10 },
        { "atan2",  plt_atan2 },  { "pow",    plt_pow },    { "floor",  plt_floor }, { "ceil",  plt_ceil },
        { "fmod",   plt_fmod },
    };
    size_t count = sizeof(k_fast) / sizeof(k_fast[0]);
    for (size_t i = 0; i < count; i++) {
        if (streq(k_fast[i].name, n)) return k_fast[i].fn;
    }
    return NULL;
}

static __attribute__((noinline)) void call_import_resolve(Cpu *c, uint8_t *mem, uint32_t idx, uint32_t plt) {
    const ImportEntry *e = &k_import_table[idx];
    if (!g_seen[idx]) {
        g_seen[idx] = 1;
        if (g_verbose < 0) g_verbose = getenv("FASTFIVE_IMPORT_TRACE") != NULL;
        if (g_verbose) {
            fprintf(stderr, "import: %s (0x%08x) r0=%08x r1=%08x\n",
                    e->name, plt, c->r0, c->r1);
        }
    }
    PltHandlerFn direct = resolve_plt_direct(e->name);
    if (direct) {
        g_plt_fn[idx] = direct;
        g_plt_state[idx] = 1u;
        direct(c, mem);
        return;
    }
    g_plt_state[idx] = 2u;
    import_dispatch(c, mem, e->name);
}

void call_import(Cpu *c, uint8_t *mem, uint32_t plt) {
    g_mem = mem;
    if (__builtin_expect(plt >= PLT_BASE, 1)) {
        uint32_t off = plt - PLT_BASE;
        if (__builtin_expect((off % PLT_STRIDE) == 0u, 1)) {
            uint32_t idx = off / PLT_STRIDE;
            if (__builtin_expect(idx < IMPORT_COUNT, 1)) {
                uint8_t st = g_plt_state[idx];
                if (__builtin_expect(st == 1u, 1)) {
                    g_plt_fn[idx](c, mem);
                    return;
                }
                if (st == 2u) {
                    import_dispatch(c, mem, k_import_table[idx].name);
                    return;
                }
                if (k_import_table[idx].plt == plt) {
                    call_import_resolve(c, mem, idx, plt);
                    return;
                }
            }
        }
    }
    fprintf(stderr, "import: unknown PLT 0x%08x\n", plt);
    c->r0 = 0;
}

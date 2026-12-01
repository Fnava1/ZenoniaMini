#include "loader/bionic_bridge.h"
#include "gles/gles1_shim.h"

#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Android Bionic ARM32 __sF: 3 FILE structs of 84 bytes each (stdin, stdout, stderr) */
static uint8_t g_bionic_sF[3 * 84];
static uintptr_t g_bionic_stack_chk_guard = 0xDEADBEEFU;

static FILE *translate_file(FILE *f) {
    uintptr_t p = (uintptr_t)f;
    uintptr_t base = (uintptr_t)g_bionic_sF;
    if (p == base) return stdin;
    if (p == base + 84) return stdout;
    if (p == base + 168) return stderr;
    return f;
}

static int *bionic_errno(void) {
    return &errno;
}

static int bionic_android_log_print(int prio, const char *tag, const char *fmt, ...) {
    if (tag && strcmp(tag, "INFO") == 0) return 0; /* silence noisy MCknl alloc logs */
    va_list ap;
    fprintf(stderr, "[ANDROID/%d %s] ", prio, tag ? tag : "");
    va_start(ap, fmt);
    int r = vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    return r;
}

static void bionic_stack_chk_fail(void) {
    fprintf(stderr, "[bionic_bridge] FATAL: __stack_chk_fail triggered!\n");
    abort();
}

static void bionic_cxa_pure_virtual(void) {
    fprintf(stderr, "[bionic_bridge] FATAL: pure virtual function called!\n");
    abort();
}

static void bionic_assert2(const char *file, int line, const char *func, const char *msg) {
    fprintf(stderr, "[bionic_bridge] ASSERT FAILED %s:%d (%s): %s\n",
            file ? file : "?", line, func ? func : "?", msg ? msg : "?");
    abort();
}

static void *bionic_memcpy_chk(void *dst, const void *src, size_t n, size_t dst_len) {
    (void)dst_len;
    return memcpy(dst, src, n);
}

static void *bionic_memmove_chk(void *dst, const void *src, size_t n, size_t dst_len) {
    (void)dst_len;
    return memmove(dst, src, n);
}

static void *bionic_memset_chk(void *dst, int c, size_t n, size_t dst_len) {
    (void)dst_len;
    return memset(dst, c, n);
}

static char *bionic_strcat_chk(char *dst, const char *src, size_t dst_len) {
    (void)dst_len;
    return strcat(dst, src);
}

static char *bionic_strchr_chk(const char *s, int c, size_t s_len) {
    (void)s_len;
    return strchr(s, c);
}

static char *bionic_strcpy_chk(char *dst, const char *src, size_t dst_len) {
    (void)dst_len;
    return strcpy(dst, src);
}

static size_t bionic_strlcpy_chk(char *dst, const char *src, size_t size, size_t dst_len) {
    (void)dst_len;
    size_t slen = strlen(src);
    if (size > 0) {
        size_t copy = slen < size - 1 ? slen : size - 1;
        memcpy(dst, src, copy);
        dst[copy] = '\0';
    }
    return slen;
}

static size_t bionic_strlen_chk(const char *s, size_t s_len) {
    (void)s_len;
    return strlen(s);
}

static char *bionic_strncat_chk(char *dst, const char *src, size_t n, size_t dst_len) {
    (void)dst_len;
    return strncat(dst, src, n);
}

static char *bionic_strncpy_chk(char *dst, const char *src, size_t n, size_t dst_len) {
    (void)dst_len;
    return strncpy(dst, src, n);
}

static char *bionic_strncpy_chk2(char *dst, const char *src, size_t n, size_t dst_len, size_t src_len) {
    (void)dst_len;
    (void)src_len;
    return strncpy(dst, src, n);
}

static int bionic_vsprintf_chk(char *dst, int flags, size_t dst_len, const char *fmt, va_list ap) {
    (void)flags;
    (void)dst_len;
    return vsprintf(dst, fmt, ap);
}

static int bionic_cxa_atexit(void (*func)(void *), void *arg, void *dso) {
    (void)func;
    (void)arg;
    (void)dso;
    return 0;
}

static void bionic_cxa_finalize(void *dso) {
    (void)dso;
}

static int bionic_cxa_guard_acquire(uint32_t *guard) {
    return (*guard & 1U) == 0;
}

static void bionic_cxa_guard_release(uint32_t *guard) {
    *guard |= 1U;
}

static int bionic_register_atfork(void (*prepare)(void), void (*parent)(void),
                                  void (*child)(void), void *dso) {
    (void)prepare;
    (void)parent;
    (void)child;
    (void)dso;
    return 0;
}

static void *bionic_gnu_unwind_find_exidx(void *pc, int *pcount) {
    (void)pc;
    if (pcount) *pcount = 0;
    return NULL;
}

/* ARM EABI memory helpers: note argument order differences vs libc! */
static void *bionic_aeabi_memcpy(void *dst, const void *src, size_t n) {
    return memcpy(dst, src, n);
}

static void *bionic_aeabi_memmove(void *dst, const void *src, size_t n) {
    return memmove(dst, src, n);
}

static void *bionic_aeabi_memset(void *dst, size_t n, int c) {
    return memset(dst, c, n);
}

static void *bionic_aeabi_memclr(void *dst, size_t n) {
    return memset(dst, 0, n);
}

static FILE *bionic_fopen(const char *path, const char *mode) {
    FILE *fp = fopen(path, mode);
    if (!fp) {
        fprintf(stderr, "[bionic_fopen] MISS path='%s' mode='%s'\n",
                path ? path : "(null)", mode ? mode : "");
    } else {
        fprintf(stderr, "[bionic_fopen] HIT  path='%s' mode='%s'\n",
                path ? path : "(null)", mode ? mode : "");
    }
    return fp;
}

static int bionic_fclose(FILE *f) {
    return fclose(translate_file(f));
}

static size_t bionic_fread(void *ptr, size_t size, size_t nmemb, FILE *f) {
    return fread(ptr, size, nmemb, translate_file(f));
}

static size_t bionic_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *f) {
    return fwrite(ptr, size, nmemb, translate_file(f));
}

static int bionic_fflush(FILE *f) {
    return fflush(f ? translate_file(f) : NULL);
}

static int bionic_feof(FILE *f) {
    return feof(translate_file(f));
}

static int bionic_fprintf(FILE *f, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vfprintf(translate_file(f), fmt, ap);
    va_end(ap);
    return r;
}

/* Android Bionic ARM32 struct stat (104 bytes) */
typedef struct {
    uint64_t st_dev;
    uint8_t  __pad0[4];
    uint32_t __st_ino;
    uint32_t st_mode;
    uint32_t st_nlink;
    uint32_t st_uid;
    uint32_t st_gid;
    uint64_t st_rdev;
    uint8_t  __pad3[4];
    uint32_t __pad_align;
    int64_t  st_size;
    uint32_t st_blksize;
    uint32_t __pad_blk;
    uint64_t st_blocks;
    uint32_t st_atime_sec;
    uint32_t st_atime_nsec;
    uint32_t st_mtime_sec;
    uint32_t st_mtime_nsec;
    uint32_t st_ctime_sec;
    uint32_t st_ctime_nsec;
    uint64_t st_ino;
} BionicStat32;

static int bionic_access(const char *path, int mode) {
    int rc = access(path, mode);
    if (rc != 0) {
        fprintf(stderr, "[bionic_access] MISS path='%s' mode=%d\n", path ? path : "(null)", mode);
    }
    return rc;
}

static int bionic_stat(const char *path, BionicStat32 *bst) {
    struct stat gst;
    int rc = stat(path, &gst);
    if (rc != 0) {
        fprintf(stderr, "[bionic_stat] MISS path='%s'\n", path ? path : "(null)");
        return rc;
    }
    if (!bst) return 0;
    memset(bst, 0, sizeof(*bst));
    bst->st_dev = (uint64_t)gst.st_dev;
    bst->__st_ino = (uint32_t)gst.st_ino;
    bst->st_mode = (uint32_t)gst.st_mode;
    bst->st_nlink = (uint32_t)gst.st_nlink;
    bst->st_uid = (uint32_t)gst.st_uid;
    bst->st_gid = (uint32_t)gst.st_gid;
    bst->st_rdev = (uint64_t)gst.st_rdev;
    bst->st_size = (int64_t)gst.st_size;
    bst->st_blksize = (uint32_t)gst.st_blksize;
    bst->st_blocks = (uint64_t)gst.st_blocks;
    bst->st_atime_sec = (uint32_t)gst.st_atime;
    bst->st_mtime_sec = (uint32_t)gst.st_mtime;
    bst->st_ctime_sec = (uint32_t)gst.st_ctime;
    bst->st_ino = (uint64_t)gst.st_ino;
    return 0;
}

static void bionic_exit(int status) {
    fprintf(stderr, "[bionic_bridge] libgameDSO requested exit(%d)\n", status);
    exit(status);
}

static void bionic_abort(void) {
    fprintf(stderr, "[bionic_bridge] libgameDSO requested abort()\n");
    abort();
}

typedef struct {
    const char *name;
    void *addr;
} SymEntry;

static const SymEntry g_sym_table[] = {
    /* Bionic / ABI internals */
    { "__sF", (void *)g_bionic_sF },
    { "__errno", (void *)bionic_errno },
    { "__stack_chk_guard", (void *)&g_bionic_stack_chk_guard },
    { "__stack_chk_fail", (void *)bionic_stack_chk_fail },
    { "__android_log_print", (void *)bionic_android_log_print },
    { "__cxa_atexit", (void *)bionic_cxa_atexit },
    { "__cxa_finalize", (void *)bionic_cxa_finalize },
    { "__cxa_guard_acquire", (void *)bionic_cxa_guard_acquire },
    { "__cxa_guard_release", (void *)bionic_cxa_guard_release },
    { "__cxa_pure_virtual", (void *)bionic_cxa_pure_virtual },
    { "__register_atfork", (void *)bionic_register_atfork },
    { "__gnu_Unwind_Find_exidx", (void *)bionic_gnu_unwind_find_exidx },
    { "__aeabi_memcpy", (void *)bionic_aeabi_memcpy },
    { "__aeabi_memcpy4", (void *)bionic_aeabi_memcpy },
    { "__aeabi_memmove", (void *)bionic_aeabi_memmove },
    { "__aeabi_memset", (void *)bionic_aeabi_memset },
    { "__aeabi_memclr", (void *)bionic_aeabi_memclr },
    { "__aeabi_memclr4", (void *)bionic_aeabi_memclr },

    /* Stdio / File / Memory / String */
    { "fopen", (void *)bionic_fopen },
    { "fclose", (void *)bionic_fclose },
    { "fread", (void *)bionic_fread },
    { "fwrite", (void *)bionic_fwrite },
    { "fflush", (void *)bionic_fflush },
    { "feof", (void *)bionic_feof },
    { "fprintf", (void *)bionic_fprintf },
    { "printf", (void *)printf },
    { "vprintf", (void *)vprintf },
    { "sprintf", (void *)sprintf },
    { "snprintf", (void *)snprintf },
    { "vsprintf", (void *)vsprintf },
    { "atoi", (void *)atoi },
    { "labs", (void *)labs },
    { "malloc", (void *)malloc },
    { "free", (void *)free },
    { "access", (void *)bionic_access },
    { "stat", (void *)bionic_stat },
    { "rename", (void *)rename },
    { "unlink", (void *)unlink },
    { "time", (void *)time },
    { "localtime", (void *)localtime },
    { "gmtime", (void *)gmtime },
    { "dladdr", (void *)dladdr },
    { "exit", (void *)bionic_exit },
    { "abort", (void *)bionic_abort },
    { "raise", (void *)raise },
    { "strcpy", (void *)strcpy },
    { "strncpy", (void *)strncpy },
    { "strcat", (void *)strcat },
    { "strncat", (void *)strncat },
    { "strcmp", (void *)strcmp },
    { "strncmp", (void *)strncmp },
    { "strchr", (void *)strchr },
    { "strstr", (void *)strstr },
    { "strlen", (void *)strlen },

    /* Time & assert */
    { "clock_gettime", (void *)clock_gettime },
    { "__assert2", (void *)bionic_assert2 },

    /* FORTIFY_SOURCE _chk wrappers (NDK Clang) */
    { "__memcpy_chk", (void *)bionic_memcpy_chk },
    { "__memmove_chk", (void *)bionic_memmove_chk },
    { "__memset_chk", (void *)bionic_memset_chk },
    { "__strcat_chk", (void *)bionic_strcat_chk },
    { "__strchr_chk", (void *)bionic_strchr_chk },
    { "__strcpy_chk", (void *)bionic_strcpy_chk },
    { "__strlcpy_chk", (void *)bionic_strlcpy_chk },
    { "__strlen_chk", (void *)bionic_strlen_chk },
    { "__strncat_chk", (void *)bionic_strncat_chk },
    { "__strncpy_chk", (void *)bionic_strncpy_chk },
    { "__strncpy_chk2", (void *)bionic_strncpy_chk2 },
    { "__vsprintf_chk", (void *)bionic_vsprintf_chk },

    /* Sockets */
    { "socket", (void *)socket },
    { "connect", (void *)connect },
    { "sendto", (void *)sendto },
    { "recvfrom", (void *)recvfrom },
    { "shutdown", (void *)shutdown },
    { "inet_addr", (void *)inet_addr },
};

void *bionic_resolve_symbol(const char *name) {
    for (size_t i = 0; i < sizeof(g_sym_table) / sizeof(g_sym_table[0]); i++) {
        if (strcmp(g_sym_table[i].name, name) == 0) {
            return g_sym_table[i].addr;
        }
    }
    return gles1_resolve_symbol(name);
}

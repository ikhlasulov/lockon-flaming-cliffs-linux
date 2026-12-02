/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * fs_cache.c - LD_PRELOAD кэш файловых операций для Lock On под Wine.
 *
 * Зачем: игра при загрузке/движении по миссии многократно перечисляет
 * большие каталоги (Bazar/world/Shapes — 1000+ файлов,
 * Bazar/Terrain/Structures/High — 700+). Wine на каждый FindFirstFile
 * заново делает getdents64, lstat и два getxattr на каждый файл.
 * Получается ~100 тысяч syscall'ов в секунду и фризы.
 *
 * Эта библиотека перехватывает opendir/readdir, __xstat/__lxstat/__fxstatat
 * и getxattr/lgetxattr/fgetxattr. Содержимое каталогов и метаданные
 * кэшируются в памяти; каталог перечитывается только если изменился его
 * mtime/size. Физически ничего не переименовывается.
 *
 * Сборка: gcc -shared -fPIC -O2 -o fs_cache.so fs_cache.c -ldl -pthread
 * Использование: LD_PRELOAD=/path/fs_cache.so LOCKON_FSCACHE_ROOT=/path/to/game
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <wchar.h>
#include <wctype.h>

/* ------------------------------------------------------------------ */
/* real libc functions                                                 */
/* ------------------------------------------------------------------ */

static int (*real_xstat)(int, const char *, struct stat *);
static int (*real_lxstat)(int, const char *, struct stat *);
static int (*real_fxstatat)(int, int, const char *, struct stat *, int);
static DIR *(*real_opendir)(const char *);
static DIR *(*real_fdopendir)(int);
static struct dirent *(*real_readdir)(DIR *);
static int (*real_closedir)(DIR *);
static void (*real_rewinddir)(DIR *);
static void (*real_seekdir)(DIR *, long);
static long (*real_telldir)(DIR *);
static ssize_t (*real_getxattr)(const char *, const char *, void *, size_t);
static ssize_t (*real_lgetxattr)(const char *, const char *, void *, size_t);
static ssize_t (*real_fgetxattr)(int, const char *, void *, size_t);
static int (*real_chdir)(const char *);
static int (*real_fchdir)(int);
static int (*real_ioctl)(int, unsigned long, ...);
static int (*real_open)(const char *, int, ...);
static int (*real_openat)(int, const char *, int, ...);
static off_t (*real_lseek)(int, off_t, int);
static FILE *(*real_fopen)(const char *, const char *);
static FILE *(*real_fopen64)(const char *, const char *);
static ssize_t (*real_readlink)(const char *, char *, size_t);

static pthread_once_t real_once = PTHREAD_ONCE_INIT;

static void init_reals(void)
{
    real_xstat     = dlsym(RTLD_NEXT, "__xstat");
    real_lxstat    = dlsym(RTLD_NEXT, "__lxstat");
    real_fxstatat  = dlsym(RTLD_NEXT, "__fxstatat");
    real_opendir   = dlsym(RTLD_NEXT, "opendir");
    real_fdopendir = dlsym(RTLD_NEXT, "fdopendir");
    real_readdir   = dlsym(RTLD_NEXT, "readdir");
    real_closedir  = dlsym(RTLD_NEXT, "closedir");
    real_rewinddir = dlsym(RTLD_NEXT, "rewinddir");
    real_seekdir   = dlsym(RTLD_NEXT, "seekdir");
    real_telldir   = dlsym(RTLD_NEXT, "telldir");
    real_getxattr  = dlsym(RTLD_NEXT, "getxattr");
    real_lgetxattr = dlsym(RTLD_NEXT, "lgetxattr");
    real_fgetxattr = dlsym(RTLD_NEXT, "fgetxattr");
    real_chdir     = dlsym(RTLD_NEXT, "chdir");
    real_fchdir    = dlsym(RTLD_NEXT, "fchdir");
    real_ioctl     = dlsym(RTLD_NEXT, "ioctl");
    real_open      = dlsym(RTLD_NEXT, "open");
    real_openat    = dlsym(RTLD_NEXT, "openat");
    real_lseek     = dlsym(RTLD_NEXT, "lseek");
    real_fopen     = dlsym(RTLD_NEXT, "fopen");
    real_fopen64   = dlsym(RTLD_NEXT, "fopen64");
    real_readlink  = dlsym(RTLD_NEXT, "readlink");
}

/* ------------------------------------------------------------------ */
/* configuration                                                       */
/* ------------------------------------------------------------------ */

/* Кэшируем только пути внутри этого корня. Всё остальное — passthrough. */
static char *g_root;
static size_t g_root_len;
/* Регистр исправляем только внутри папки игры, а не во всём drive_c. */
static char *g_resolve_root;
static size_t g_resolve_root_len;

/* Сколько секунд считать метаданные файла актуальными. Каталоги
 * проверяются по mtime/size, а не по таймеру. */
#define STAT_TTL   1.0
#define XATTR_TTL  15.0
#define RESOLVE_NEG_TTL 30.0

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static unsigned long g_stat_hit, g_stat_miss;
static unsigned long g_xattr_hit, g_xattr_miss;
static unsigned long g_dir_build, g_dir_hit;
static unsigned long g_vfat64, g_vfat32;
static unsigned long g_resolve_try, g_resolve_cache, g_resolve_neg, g_resolve_ok, g_resolve_fail;
static unsigned long g_resolve_ns, g_resolve_max_ns;
static unsigned long g_index_entries, g_index_build_ms, g_index_fast_fail;
static unsigned long g_fail_short;
static unsigned long g_skip_static;
static unsigned long g_resolve_log_lines;
static int g_resolve_log_fd = -2;

static struct { const char *name; unsigned long value; } g_fail_ext[] = {
    {"lom", 0}, {"cmd", 0}, {"ogg", 0}, {"tga", 0}, {"dds", 0}, {"bmp", 0},
    {"res", 0}, {"cfg", 0}, {"ini", 0}, {"lua", 0}, {"dll", 0}, {"wav", 0},
    {"trk", 0}, {"mis", 0}, {"dat", 0}, {"txt", 0}, {"other", 0}
};

static struct { const char *name; unsigned long value; } g_fail_top[] = {
    {"Bazar", 0}, {"Sounds", 0}, {"Config", 0}, {"Temp", 0},
    {"Missions", 0}, {"Network", 0}, {"Scripts", 0}, {"root", 0}, {"other", 0}
};

__attribute__((destructor)) static void dump_stats(void)
{
    if (!getenv("LOCKON_FSCACHE_DEBUG")) return;
    fprintf(stderr,
            "fs_cache: pid=%d stat hit=%lu miss=%lu; xattr hit=%lu miss=%lu; dir build=%lu hit=%lu; vfat64=%lu vfat32=%lu\n",
            (int)getpid(), g_stat_hit, g_stat_miss, g_xattr_hit, g_xattr_miss,
            g_dir_build, g_dir_hit, g_vfat64, g_vfat32);
    fprintf(stderr, "fs_cache: resolve try=%lu cache=%lu neg=%lu ok=%lu fail=%lu time=%lums max=%lums\n",
            g_resolve_try, g_resolve_cache, g_resolve_neg, g_resolve_ok, g_resolve_fail,
            g_resolve_ns / 1000000UL, g_resolve_max_ns / 1000000UL);
    fprintf(stderr, "fs_cache: index entries=%lu build=%lums fastfail=%lu skip_static=%lu\n",
            g_index_entries, g_index_build_ms, g_index_fast_fail, g_skip_static);
    fprintf(stderr, "fs_cache: fail ext:");
    for (size_t i = 0; i < sizeof(g_fail_ext) / sizeof(g_fail_ext[0]); i++)
        if (g_fail_ext[i].value) fprintf(stderr, " %s=%lu", g_fail_ext[i].name, g_fail_ext[i].value);
    fprintf(stderr, "\nfs_cache: fail top:");
    for (size_t i = 0; i < sizeof(g_fail_top) / sizeof(g_fail_top[0]); i++)
        if (g_fail_top[i].value) fprintf(stderr, " %s=%lu", g_fail_top[i].name, g_fail_top[i].value);
    fprintf(stderr, " short83=%lu\n", g_fail_short);
}

static void dump_stats_signal(int sig)
{
    (void)sig;
    dump_stats();
}

static void *stats_thread(void *arg);

__attribute__((constructor)) static void init_root(void)
{
    if (getenv("LOCKON_FSCACHE_DEBUG")) signal(SIGUSR1, dump_stats_signal);
    const char *r = getenv("LOCKON_FSCACHE_ROOT");
    if (!r || !*r) return;
    g_root = strdup(r);
    if (!g_root) return;
    g_root_len = strlen(g_root);
    while (g_root_len > 1 && g_root[g_root_len - 1] == '/')
        g_root[--g_root_len] = 0;

    const char *rr = getenv("LOCKON_RESOLVE_ROOT");
    if (rr && *rr)
    {
        g_resolve_root = strdup(rr);
        if (g_resolve_root)
        {
            g_resolve_root_len = strlen(g_resolve_root);
            while (g_resolve_root_len > 1 && g_resolve_root[g_resolve_root_len - 1] == '/')
                g_resolve_root[--g_resolve_root_len] = 0;
        }
    }
    if (!g_resolve_root)
    {
        g_resolve_root = strdup(g_root);
        g_resolve_root_len = g_root_len;
    }
    if (getenv("LOCKON_FSCACHE_DEBUG"))
        fprintf(stderr, "fs_cache: root=%s resolve_root=%s\n", g_root,
                g_resolve_root ? g_resolve_root : "(none)");

    const char *stats = getenv("LOCKON_FSCACHE_STATS");
    if (stats && *stats)
    {
        char *copy = strdup(stats);
        pthread_t tid;
        if (copy && !pthread_create(&tid, NULL, stats_thread, copy))
            pthread_detach(tid);
    }
}

/* Раз в секунду пишем счётчики в файл: по нему видно, сколько времени
 * резолвер съел именно в секунду рывка. Включается LOCKON_FSCACHE_STATS. */
static void *stats_thread(void *arg)
{
    const char *path = arg;
    pthread_once(&real_once, init_reals);
    int fd = real_open ? real_open(path, O_WRONLY | O_CREAT | O_APPEND, 0644) : -1;
    if (fd >= 0)
    {
        const char *hdr = "wall_ms pid stat_hit stat_miss dir_build dir_hit vfat64 "
                          "resolve_try fail ok fastfail resolve_us max_us\n";
        ssize_t w = write(fd, hdr, strlen(hdr));
        (void)w;
    }

    for (;;)
    {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        char buf[512];
        int n = snprintf(buf, sizeof(buf),
                         "%ld.%03ld %d %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu\n",
                         (long)ts.tv_sec, ts.tv_nsec / 1000000, (int)getpid(),
                         g_stat_hit, g_stat_miss, g_dir_build, g_dir_hit, g_vfat64,
                         g_resolve_try, g_resolve_fail, g_resolve_ok, g_index_fast_fail,
                         g_resolve_ns / 1000UL, g_resolve_max_ns / 1000UL);
        if (fd >= 0 && n > 0)
        {
            ssize_t w = write(fd, buf, (size_t)n);
            (void)w;
        }
        sleep(1);
    }
    return NULL;
}

static double now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* ------------------------------------------------------------------ */
/* path helpers                                                        */
/* ------------------------------------------------------------------ */

/* cwd общий для всего процесса, а Wine постоянно делает fchdir() вокруг
 * обхода каталогов. Кэшировать его в thread-local нельзя: другой поток
 * успевает сменить cwd, и мы соберём неверный абсолютный путь. Один
 * getcwd() на stat — это дёшево по сравнению с ошибками резолва. */
static __thread char t_cwd[PATH_MAX];

static const char *get_cwd_cached(void)
{
    if (!getcwd(t_cwd, sizeof(t_cwd)))
        t_cwd[0] = 0;
    return t_cwd;
}

static void invalidate_cwd(void)
{
}

/* Wine обращается к файлам в двух видах:
 *   <prefix>/drive_c/Games/LockOn/...
 *   <prefix>/dosdevices/c:/Games/LockOn/...
 * Второй идёт через симлинк dosdevices/c: -> ../drive_c. Если не привести
 * его к каноническому виду, in_root()/in_resolve_root() не срабатывают и
 * весь кэш/резолвер молча выключается. Разрешаем ссылку один раз на поток. */
struct dosdev_cache
{
    char link[PATH_MAX];
    char target[PATH_MAX];
    int used;
};

static __thread struct dosdev_cache t_dosdev[4];
static __thread unsigned int t_dosdev_next;

static void normalize_dosdev(char *abs, size_t outsz)
{
    char *p = strstr(abs, "/dosdevices/");
    if (!p) return;

    char *drive = p + strlen("/dosdevices/");
    if (!drive[0] || drive[1] != ':') return;

    size_t link_len = (size_t)((drive + 2) - abs);
    if (link_len >= sizeof(t_dosdev[0].link)) return;

    char *target = NULL;
    for (int i = 0; i < 4; i++)
    {
        if (t_dosdev[i].used &&
            !strncmp(t_dosdev[i].link, abs, link_len) &&
            t_dosdev[i].link[link_len] == 0)
        {
            target = t_dosdev[i].target;
            break;
        }
    }

    if (!target)
    {
        char link[PATH_MAX];
        memcpy(link, abs, link_len);
        link[link_len] = 0;

        char resolved[PATH_MAX];
        if (!realpath(link, resolved)) return;

        struct dosdev_cache *slot = &t_dosdev[t_dosdev_next++ % 4];
        snprintf(slot->link, sizeof(slot->link), "%s", link);
        snprintf(slot->target, sizeof(slot->target), "%s", resolved);
        slot->used = 1;
        target = slot->target;
    }

    char canonical[PATH_MAX];
    int n = snprintf(canonical, sizeof(canonical), "%s%s", target, drive + 2);
    if (n > 0 && (size_t)n < sizeof(canonical) && (size_t)n < outsz)
        memcpy(abs, canonical, (size_t)n + 1);
}

/* Собирает абсолютный путь (без realpath — это было бы дороже кэша). */
static int make_abs(int dirfd, const char *path, char *out, size_t outsz)
{
    if (!path || !*path) return 0;

    if (path[0] == '/')
    {
        if (strlen(path) + 1 > outsz) return 0;
        strcpy(out, path);
        normalize_dosdev(out, outsz);
        return 1;
    }

    if (dirfd == AT_FDCWD)
    {
        const char *cwd = get_cwd_cached();
        if (!cwd || !*cwd) return 0;
        int n = snprintf(out, outsz, "%s/%s", cwd, path);
        if (n <= 0 || (size_t)n >= outsz) return 0;
        normalize_dosdev(out, outsz);
        return 1;
    }

    char proc[64];
    snprintf(proc, sizeof(proc), "/proc/self/fd/%d", dirfd);
    ssize_t n = readlink(proc, out, outsz - 1);
    if (n < 0) return 0;
    out[n] = 0;
    if (!strcmp(path, "."))
    {
        normalize_dosdev(out, outsz);
        return 1;
    }
    size_t l = strlen(out);
    int m = snprintf(out + l, outsz - l, "/%s", path);
    if (m <= 0 || (size_t)m >= outsz - l) return 0;
    normalize_dosdev(out, outsz);
    return 1;
}

static int in_root(const char *abs)
{
    if (!g_root || !g_root_len) return 0;
    if (strncmp(abs, g_root, g_root_len)) return 0;
    return abs[g_root_len] == '/' || abs[g_root_len] == 0;
}

static int in_resolve_root(const char *abs)
{
    if (!g_resolve_root || !g_resolve_root_len) return 0;
    if (strncmp(abs, g_resolve_root, g_resolve_root_len)) return 0;
    return abs[g_resolve_root_len] == '/' || abs[g_resolve_root_len] == 0;
}

/* ------------------------------------------------------------------ */
/* 8.3 short names                                                     */
/* ------------------------------------------------------------------ */

/* Wine на каждый обход каталога заново считает короткие имена для всех
 * файлов (hash_short_file_name / is_legal_8dot3_name). Это заметная часть
 * загрузки карты. Мы считаем их один раз при построении снимка каталога и
 * отдаём Wine через VFAT-ioctl, как это делает vfat-драйвер. */

#define VFAT_NAME_LEN 255

typedef struct
{
    long d_ino;
    long d_off;
    unsigned short d_reclen;
    char d_name[256];
} kernel_dirent;

/* 32-битный layout: игра — 32-битный PE под wow64, её ntdll использует
 * KERNEL_DIRENT с 32-битными long, поэтому номер ioctl и раскладка другие. */
typedef struct
{
    int32_t d_ino;
    int32_t d_off;
    unsigned short d_reclen;
    char d_name[256];
} kernel_dirent32;

#define VFAT_IOCTL_READDIR_BOTH   _IOR('r', 1, kernel_dirent[2])
#define VFAT_IOCTL_READDIR_BOTH32 _IOR('r', 1, kernel_dirent32[2])

static const wchar_t invalid_83_chars[] = {
    L'*', L'?', L'<', L'>', L'|', L'"', L'+', L'=', L',', L';',
    L'[', L']', L' ', 0xE5, L':', L'/', L'\\', 0
};

static const wchar_t invalid_short_chars[] = {
    L'*', L'?', L'<', L'>', L'|', L'"', L'+', L'=', L',', L';',
    L'[', L']', L' ', 0xE5, L'~', L'.', 0
};

static int is_legal_8dot3_name_w(const wchar_t *name, int len)
{
    int i, dot = -1;

    if (len > 12) return 0;
    if (len > 0 && name[0] == '.')
        return (len == 1 || (len == 2 && name[1] == '.'));

    for (i = 0; i < len; i++)
    {
        if (name[i] > 0x7f) return 0;
        if (wcschr(invalid_83_chars, name[i])) return 0;
        if (name[i] == '.')
        {
            if (dot != -1) return 0;
            dot = i;
        }
    }
    if (dot == -1) return len <= 8;
    if (dot > 8) return 0;
    return (len - dot > 1 && len - dot < 5);
}

static int is_invalid_short_char(wchar_t ch)
{
    if (ch > 0x7f) return 1;
    return wcschr(invalid_short_chars, ch) != NULL;
}

static int hash_short_file_name_w(const wchar_t *name, int length, wchar_t *buffer)
{
    static const char hash_chars[32] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345";
    const wchar_t *p, *ext, *end = name + length;
    wchar_t *dst;
    unsigned short hash;
    int i;

    for (p = name, hash = 0xbeef; p < end - 1; p++)
        hash = (hash << 3) ^ (hash >> 5) ^ towlower(*p) ^ (towlower(p[1]) << 8);
    hash = (hash << 3) ^ (hash >> 5) ^ towlower(*p);

    p = name;
    while (*p == '.') ++p;
    for (p = p + 1, ext = NULL; p < end - 1; p++)
        if (*p == '.') ext = p;

    for (i = 4, p = name, dst = buffer; i > 0; p++)
    {
        if (p == end || p == ext) break;
        if (*p == '.') continue;
        *dst++ = is_invalid_short_char(*p) ? L'_' : *p;
        i--;
    }
    while (i-- >= 0) *dst++ = L'~';

    *dst++ = (wchar_t)hash_chars[(hash >> 10) & 0x1f];
    *dst++ = (wchar_t)hash_chars[(hash >> 5) & 0x1f];
    *dst++ = (wchar_t)hash_chars[hash & 0x1f];

    if (ext)
    {
        *dst++ = L'.';
        for (i = 3, ext++; (i > 0) && ext < end; i--, ext++)
            *dst++ = is_invalid_short_char(*ext) ? L'_' : *ext;
    }
    return (int)(dst - buffer);
}

static void make_short_name(const char *name, char out[13])
{
    wchar_t wname[256], wshort[16];

    out[0] = 0;
    size_t n = mbstowcs(wname, name, 255);
    if (n == (size_t)-1 || n == 0 || n > VFAT_NAME_LEN) return;
    wname[n] = 0;

    if (is_legal_8dot3_name_w(wname, (int)n)) return;

    int sl = hash_short_file_name_w(wname, (int)n, wshort);
    wshort[sl] = 0;
    size_t m = wcstombs(out, wshort, 12);
    if (m == (size_t)-1) out[0] = 0;
    else out[m] = 0;
}

/* ------------------------------------------------------------------ */
/* directory cache                                                     */
/* ------------------------------------------------------------------ */

struct dir_cache
{
    struct dir_cache *next;
    dev_t dev;
    ino_t ino;
    struct timespec mtim;
    off_t size;
    struct dirent *ents;
    char (*short_names)[13];
    int *name_buckets;
    int *name_next;
    unsigned int name_bucket_count;
    size_t count;
    int refs;       /* сколько открытых DIR* используют этот снимок */
    int in_table;
};

struct dir_state
{
    DIR *dir;
    struct dir_cache *cache;   /* NULL => passthrough */
    size_t pos;
    struct dir_state *next;
};

#define DIR_BUCKETS 2048
static struct dir_cache *dir_table[DIR_BUCKETS];
static struct dir_state *dir_states;

static unsigned int hash_u64(uint64_t x)
{
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    return (unsigned int)x;
}

static unsigned int dir_bucket(dev_t dev, ino_t ino)
{
    return hash_u64((uint64_t)dev * 0x9e3779b97f4a7c15ULL + (uint64_t)ino) % DIR_BUCKETS;
}

static void dir_cache_free(struct dir_cache *dc)
{
    free(dc->ents);
    free(dc->short_names);
    free(dc->name_buckets);
    free(dc->name_next);
    free(dc);
}

static unsigned int hash_ci(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s)
    {
        unsigned char c = (unsigned char)*s++;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

/* ------------------------------------------------------------------ */
/* полный индекс путей игры                                            */
/* ------------------------------------------------------------------ */
/* Вместо обхода компонентов и stat'а каждого префикса держим один
 * хэш: путь в нижнем регистре -> реальный путь. Индекс строится один
 * раз при первом резолве (321 каталог / 6574 файла — это десятки мс),
 * включает длинные и 8.3-имена. Для статических деревьев (Bazar,
 * Sounds, ...) промах индекса означает «файла нет» и резолв
 * завершается сразу, без перебора. */

#define PATH_INDEX_BUCKETS 16384

struct path_index_entry
{
    struct path_index_entry *next;
    char *key;      /* путь в нижнем регистре */
    char *actual;   /* реальный путь на диске */
    int is_dir;
    dev_t dev;
    ino_t ino;
    struct timespec mtim;
    off_t size;
};

static struct path_index_entry *path_index[PATH_INDEX_BUCKETS];
static pthread_once_t path_index_once = PTHREAD_ONCE_INIT;
static int path_index_ready;   /* под g_lock */

static void lower_copy(const char *in, char *out, size_t outsz)
{
    size_t i = 0;
    for (; in[i] && i + 1 < outsz; i++)
    {
        char c = in[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        out[i] = c;
    }
    out[i] = 0;
}

static void path_index_add(const char *actual, const char *key_override,
                           int is_dir, const struct stat *st)
{
    char key[PATH_MAX];
    if (key_override) lower_copy(key_override, key, sizeof(key));
    else             lower_copy(actual, key, sizeof(key));

    struct path_index_entry *e = malloc(sizeof(*e));
    if (!e) return;
    e->key = strdup(key);
    e->actual = strdup(actual);
    if (!e->key || !e->actual)
    {
        free(e->key);
        free(e->actual);
        free(e);
        return;
    }
    e->is_dir = is_dir;
    e->dev = st ? st->st_dev : 0;
    e->ino = st ? st->st_ino : 0;
    e->size = st ? st->st_size : 0;
    if (st) e->mtim = st->st_mtim;
    else   e->mtim.tv_sec = e->mtim.tv_nsec = 0;

    unsigned int b = hash_ci(key) % PATH_INDEX_BUCKETS;
    pthread_mutex_lock(&g_lock);
    e->next = path_index[b];
    path_index[b] = e;
    g_index_entries++;
    pthread_mutex_unlock(&g_lock);
}

/* Набор имён существующих .skins. Игра пробует .skins для каждого
 * объекта, но реальных скинов всего несколько; промах по имени,
 * которого нет нигде, можно отдавать сразу. */
#define STATIC_BUCKETS 256

struct static_entry
{
    struct static_entry *next;
    char *name;
};

static struct static_entry *static_table[STATIC_BUCKETS];

static int has_ext_ci(const char *name, const char *ext)
{
    size_t n = strlen(name), e = strlen(ext);
    return n >= e && !strcasecmp(name + n - e, ext);
}

static int is_static_ext(const char *name)
{
    return has_ext_ci(name, ".skins") || has_ext_ci(name, ".lom") ||
           has_ext_ci(name, ".cmd")  || has_ext_ci(name, ".wav") ||
           has_ext_ci(name, ".ogg");
}

static void static_add(const char *base)
{
    if (!is_static_ext(base)) return;
    char key[512];
    lower_copy(base, key, sizeof(key));

    unsigned int b = hash_ci(key) % STATIC_BUCKETS;
    pthread_mutex_lock(&g_lock);
    for (struct static_entry *e = static_table[b]; e; e = e->next)
    {
        if (!strcmp(e->name, key))
        {
            pthread_mutex_unlock(&g_lock);
            return;
        }
    }
    struct static_entry *e = malloc(sizeof(*e));
    if (e && (e->name = strdup(key)) != NULL)
    {
        e->next = static_table[b];
        static_table[b] = e;
    }
    else
    {
        free(e);
    }
    pthread_mutex_unlock(&g_lock);
}

static int static_has(const char *base)
{
    char key[512];
    lower_copy(base, key, sizeof(key));

    unsigned int b = hash_ci(key) % STATIC_BUCKETS;
    int found = 0;
    pthread_mutex_lock(&g_lock);
    for (struct static_entry *e = static_table[b]; e; e = e->next)
        if (!strcmp(e->name, key)) { found = 1; break; }
    pthread_mutex_unlock(&g_lock);
    return found;
}

/* Быстрый отказ для статических ассетов: если файла с таким именем
 * и расширением нет нигде в индексе, игра всё равно его не найдёт.
 * Проверяется до stat/open, поэтому пробы .skins/.lom/.cmd почти
 * ничего не стоят. */
static int static_asset_missing(const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *bslash = strrchr(path, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
    const char *base = slash ? slash + 1 : path;

    if (!is_static_ext(base)) return 0;
    if (!path_index_ready) return 0;
    if (static_has(base)) return 0;

    __sync_fetch_and_add(&g_skip_static, 1);
    return 1;
}

static void path_index_walk(const char *dir, int depth)
{
    if (depth > 32) return;
    DIR *d = real_opendir ? real_opendir(dir) : NULL;
    if (!d) return;

    struct dirent *de;
    while ((de = real_readdir(d)))
    {
        if (!de->d_name[0] || !strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        if (strlen(dir) + strlen(de->d_name) + 2 >= PATH_MAX) continue;

        char actual[PATH_MAX];
        snprintf(actual, sizeof(actual), "%s/%s", dir, de->d_name);

        struct stat st;
        int have = real_lxstat && real_lxstat(1, actual, &st) == 0;
        int is_dir = have && S_ISDIR(st.st_mode);
        path_index_add(actual, NULL, is_dir, have ? &st : NULL);
        static_add(de->d_name);

        char short_name[13];
        make_short_name(de->d_name, short_name);
        if (short_name[0])
        {
            char short_key[PATH_MAX];
            int n = snprintf(short_key, sizeof(short_key), "%s/%s", dir, short_name);
            if (n > 0 && (size_t)n < sizeof(short_key))
                path_index_add(actual, short_key, 0, NULL);
        }

        if (is_dir)
            path_index_walk(actual, depth + 1);
    }
    if (real_closedir) real_closedir(d);
}

static void path_index_build(void)
{
    pthread_once(&real_once, init_reals);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    if (g_resolve_root && *g_resolve_root)
    {
        struct stat st;
        if (real_xstat && real_xstat(1, g_resolve_root, &st) == 0)
            path_index_add(g_resolve_root, NULL, S_ISDIR(st.st_mode), &st);
        path_index_walk(g_resolve_root, 0);
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);
    g_index_build_ms = (unsigned long)((t1.tv_sec - t0.tv_sec) * 1000L +
                                       (t1.tv_nsec - t0.tv_nsec) / 1000000L);

    pthread_mutex_lock(&g_lock);
    path_index_ready = 1;
    pthread_mutex_unlock(&g_lock);
}

/* 1 = нашли, 0 = файла нет в индексе, -1 = индекс недоступен. */
static int path_index_lookup(const char *abs, char *out, size_t outsz)
{
    pthread_once(&path_index_once, path_index_build);
    if (!path_index_ready) return -1;

    char key[PATH_MAX];
    if (strlen(abs) + 1 > sizeof(key)) return -1;
    lower_copy(abs, key, sizeof(key));

    unsigned int b = hash_ci(key) % PATH_INDEX_BUCKETS;
    int found = 0;
    pthread_mutex_lock(&g_lock);
    for (struct path_index_entry *e = path_index[b]; e; e = e->next)
    {
        if (!strcmp(e->key, key))
        {
            snprintf(out, outsz, "%s", e->actual);
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return found;
}

/* Безопасный быстрый отказ: файла нет в индексе, но это можно считать
 * окончательным только если его родительский каталог не менялся с момента
 * построения индекса. Игра создаёт файлы после старта (кэши/текстуры), и
 * тогда mtime каталога меняется — уходим в обычный обход компонентов. */
static int path_index_parent_unchanged(const char *abs)
{
    if (!path_index_ready) return 0;

    const char *slash = strrchr(abs, '/');
    if (!slash || slash == abs) return 0;
    size_t plen = (size_t)(slash - abs);
    if (plen >= PATH_MAX) return 0;

    char parent[PATH_MAX];
    memcpy(parent, abs, plen);
    parent[plen] = 0;

    char key[PATH_MAX];
    lower_copy(parent, key, sizeof(key));

    char actual[PATH_MAX] = {0};
    dev_t dev = 0;
    ino_t ino = 0;
    off_t size = 0;
    struct timespec mtim = {0, 0};
    int found = 0;

    unsigned int b = hash_ci(key) % PATH_INDEX_BUCKETS;
    pthread_mutex_lock(&g_lock);
    for (struct path_index_entry *e = path_index[b]; e; e = e->next)
    {
        if (e->is_dir && !strcmp(e->key, key))
        {
            snprintf(actual, sizeof(actual), "%s", e->actual);
            dev = e->dev;
            ino = e->ino;
            size = e->size;
            mtim = e->mtim;
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
    if (!found) return 0;

    struct stat st;
    if (!real_xstat || real_xstat(1, actual, &st) != 0) return 0;
    return st.st_dev == dev && st.st_ino == ino && st.st_size == size &&
           st.st_mtim.tv_sec == mtim.tv_sec && st.st_mtim.tv_nsec == mtim.tv_nsec;
}

static int path_index_fastfail_enabled(void)
{
    /* Только явный opt-in: «нет в индексе» ≠ «нет на диске» — игра
     * создаёт файлы после старта. LOCKON_INDEX_FASTFAIL=1 включает. */
    static int cached = -1;
    if (cached < 0)
    {
        const char *v = getenv("LOCKON_INDEX_FASTFAIL");
        cached = (v && strcmp(v, "0") != 0) ? 1 : 0;
    }
    return cached;
}

static void note_resolve_fail(const char *abs)
{
    const char *base = strrchr(abs, '/');
    base = base ? base + 1 : abs;
    const char *dot = strrchr(base, '.');

    if (strchr(base, '~'))
        __sync_fetch_and_add(&g_fail_short, 1);

    size_t i;
    for (i = 0; i + 1 < sizeof(g_fail_ext) / sizeof(g_fail_ext[0]); i++)
    {
        if (dot && !strcasecmp(dot + 1, g_fail_ext[i].name))
        {
            __sync_fetch_and_add(&g_fail_ext[i].value, 1);
            break;
        }
    }
    if (i + 1 == sizeof(g_fail_ext) / sizeof(g_fail_ext[0]))
        __sync_fetch_and_add(&g_fail_ext[i].value, 1);

    const char *rel = abs + g_resolve_root_len;
    while (*rel == '/') rel++;
    const char *slash = strchr(rel, '/');
    size_t comp_len = slash ? (size_t)(slash - rel) : strlen(rel);

    size_t j;
    for (j = 0; j + 1 < sizeof(g_fail_top) / sizeof(g_fail_top[0]); j++)
    {
        if (strlen(g_fail_top[j].name) == comp_len &&
            !strncasecmp(rel, g_fail_top[j].name, comp_len))
        {
            __sync_fetch_and_add(&g_fail_top[j].value, 1);
            break;
        }
    }
    if (j + 1 == sizeof(g_fail_top) / sizeof(g_fail_top[0]))
    {
        size_t idx = (slash || !*rel) ? sizeof(g_fail_top) / sizeof(g_fail_top[0]) - 1
                                      : sizeof(g_fail_top) / sizeof(g_fail_top[0]) - 2;
        __sync_fetch_and_add(&g_fail_top[idx].value, 1);
    }
}

static void resolve_log_fail(const char *abs, const char *orig, int idx, int allow)
{
    if (g_resolve_log_fd == -2)
    {
        const char *p = getenv("LOCKON_RESOLVE_LOG");
        g_resolve_log_fd = (p && *p)
            ? (int)syscall(SYS_openat, AT_FDCWD, p,
                           O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644)
            : -1;
    }
    if (g_resolve_log_fd < 0) return;
    if (__sync_fetch_and_add(&g_resolve_log_lines, 1) >= 200000) return;

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    char buf[PATH_MAX * 2 + 160];
    int n = snprintf(buf, sizeof(buf), "%ld.%03ld pid=%d idx=%d allow=%d abs=%s orig=%s\n",
                     (long)ts.tv_sec, ts.tv_nsec / 1000000, (int)getpid(),
                     idx, allow, abs, orig ? orig : "");
    if (n > 0)
    {
        ssize_t w = write(g_resolve_log_fd, buf, (size_t)n);
        (void)w;
    }
}

static void dir_cache_build_name_index(struct dir_cache *dc)
{
    unsigned int buckets = 64;
    while (buckets < dc->count * 2) buckets <<= 1;

    dc->name_buckets = calloc(buckets, sizeof(int));
    dc->name_next = malloc((dc->count ? dc->count : 1) * sizeof(int));
    if (!dc->name_buckets || !dc->name_next)
    {
        free(dc->name_buckets);
        free(dc->name_next);
        dc->name_buckets = NULL;
        dc->name_next = NULL;
        return;
    }
    /* -1 = пустая корзина. Без этого 0 считался бы валидным индексом
     * и цепочка зацикливалась бы на первом элементе. */
    memset(dc->name_buckets, 0xff, buckets * sizeof(int));
    dc->name_bucket_count = buckets;
    for (size_t i = 0; i < dc->count; i++)
    {
        unsigned int b = hash_ci(dc->ents[i].d_name) & (buckets - 1);
        dc->name_next[i] = dc->name_buckets[b];
        dc->name_buckets[b] = (int)i;
    }
}

/* Вызывать под g_lock. */
static int dir_cache_lookup_name_locked(struct dir_cache *dc, const char *name)
{
    if (!dc->name_buckets || !dc->name_bucket_count) return -1;
    unsigned int b = hash_ci(name) & (dc->name_bucket_count - 1);
    for (int i = dc->name_buckets[b]; i >= 0; i = dc->name_next[i])
        if (!strcasecmp(dc->ents[i].d_name, name)) return i;
    return -1;
}

/* вызывать под g_lock */
static void dir_cache_unlink_locked(struct dir_cache *dc)
{
    unsigned int b = dir_bucket(dc->dev, dc->ino);
    struct dir_cache **pp = &dir_table[b];
    while (*pp && *pp != dc) pp = &(*pp)->next;
    if (*pp == dc)
    {
        *pp = dc->next;
        dc->in_table = 0;
    }
}

/* вызывать под g_lock */
static void dir_cache_unref_locked(struct dir_cache *dc)
{
    if (!dc) return;
    if (--dc->refs <= 0 && !dc->in_table)
        dir_cache_free(dc);
}

/* Возвращает снимок каталога с refs++, либо NULL. Вызывать под g_lock. */
static struct dir_cache *dir_cache_find_locked(dev_t dev, ino_t ino,
                                               const struct timespec *mtim, off_t size)
{
    unsigned int b = dir_bucket(dev, ino);
    struct dir_cache *dc = dir_table[b];

    while (dc)
    {
        if (dc->dev == dev && dc->ino == ino)
        {
            if (dc->mtim.tv_sec == mtim->tv_sec &&
                dc->mtim.tv_nsec == mtim->tv_nsec &&
                dc->size == size)
            {
                dc->refs++;
                return dc;
            }
            /* Каталог изменился. Убираем старый снимок из таблицы. */
            dir_cache_unlink_locked(dc);
            if (dc->refs == 0)
            {
                struct dir_cache *next = dc->next;
                dir_cache_free(dc);
                dc = next;
                continue;
            }
        }
        dc = dc->next;
    }
    return NULL;
}

/* Строит снимок каталога, используя уже открытый DIR*. */
static struct dir_cache *dir_cache_build(DIR *dir, dev_t dev, ino_t ino,
                                         const struct timespec *mtim, off_t size)
{
    struct dirent *de;
    struct dirent *ents = NULL;
    char (*short_names)[13] = NULL;
    size_t count = 0, cap = 0;

    while ((de = real_readdir(dir)) != NULL)
    {
        if (count == cap)
        {
            size_t ncap = cap ? cap * 2 : 128;
            struct dirent *n = realloc(ents, ncap * sizeof(*n));
            if (!n)
            {
                free(ents);
                free(short_names);
                return NULL;
            }
            ents = n;
            char (*sn)[13] = realloc(short_names, ncap * sizeof(*sn));
            if (!sn)
            {
                free(ents);
                free(short_names);
                return NULL;
            }
            short_names = sn;
            cap = ncap;
        }
        ents[count] = *de;
        make_short_name(de->d_name, short_names[count]);
        count++;
    }

    struct dir_cache *dc = calloc(1, sizeof(*dc));
    if (!dc)
    {
        free(ents);
        free(short_names);
        return NULL;
    }
    dc->dev = dev;
    dc->ino = ino;
    dc->mtim = *mtim;
    dc->size = size;
    dc->ents = ents;
    dc->short_names = short_names;
    dc->count = count;
    dir_cache_build_name_index(dc);
    dc->refs = 1;       /* ссылка для dir_state */
    dc->in_table = 1;

    pthread_mutex_lock(&g_lock);
    /* Удаляем прежний снимок этого каталога, если он был. */
    unsigned int b = dir_bucket(dev, ino);
    struct dir_cache *old = dir_table[b];
    while (old)
    {
        if (old->dev == dev && old->ino == ino)
        {
            dir_cache_unlink_locked(old);
            if (old->refs == 0) dir_cache_free(old);
            break;
        }
        old = old->next;
    }
    dc->next = dir_table[b];
    dir_table[b] = dc;
    pthread_mutex_unlock(&g_lock);

    return dc;
}

/* Открывает DIR и регистрирует состояние; при необходимости — кэш. */
static void register_dir_state(DIR *dir)
{
    struct stat st;
    int fd = dirfd(dir);
    if (fd < 0)
    {
        struct dir_state *state = calloc(1, sizeof(*state));
        if (!state) return;
        state->dir = dir;
        pthread_mutex_lock(&g_lock);
        state->next = dir_states;
        dir_states = state;
        pthread_mutex_unlock(&g_lock);
        return;
    }

    if (fstat(fd, &st) != 0) return;

    struct dir_state *state = calloc(1, sizeof(*state));
    if (!state) return;
    state->dir = dir;

    /* Проверяем корень по уже открытому fd (path ".." может быть
     * относительным, поэтому используем /proc/self/fd). */
    char abs[PATH_MAX];
    int cacheable = 0;
    char proc[64];
    snprintf(proc, sizeof(proc), "/proc/self/fd/%d", fd);
    ssize_t n = readlink(proc, abs, sizeof(abs) - 1);
    if (n > 0)
    {
        abs[n] = 0;
        cacheable = in_root(abs);
    }

    if (cacheable)
    {
        pthread_mutex_lock(&g_lock);
        struct dir_cache *dc = dir_cache_find_locked(st.st_dev, st.st_ino, &st.st_mtim, st.st_size);
        pthread_mutex_unlock(&g_lock);

        if (dc) __sync_fetch_and_add(&g_dir_hit, 1);
        else
        {
            __sync_fetch_and_add(&g_dir_build, 1);
            dc = dir_cache_build(dir, st.st_dev, st.st_ino, &st.st_mtim, st.st_size);
            /* Если не хватило памяти, возвращаем DIR* в начало, чтобы
             * passthrough-режим отдал те же файлы. */
            if (!dc && real_rewinddir) real_rewinddir(dir);
        }

        state->cache = dc;
        state->pos = 0;
    }

    pthread_mutex_lock(&g_lock);
    state->next = dir_states;
    dir_states = state;
    pthread_mutex_unlock(&g_lock);
}

/* ------------------------------------------------------------------ */
/* регистронезависимое разрешение путей (замена симлинков)             */
/* ------------------------------------------------------------------ */

static struct dir_cache *dir_cache_get_by_path(const char *path)
{
    struct stat st;
    if (!real_xstat || real_xstat(1, path, &st) != 0 || !S_ISDIR(st.st_mode))
        return NULL;

    pthread_mutex_lock(&g_lock);
    struct dir_cache *dc = dir_cache_find_locked(st.st_dev, st.st_ino,
                                                 &st.st_mtim, st.st_size);
    pthread_mutex_unlock(&g_lock);
    if (dc) return dc;

    DIR *dir = real_opendir ? real_opendir(path) : NULL;
    if (!dir) return NULL;
    dc = dir_cache_build(dir, st.st_dev, st.st_ino, &st.st_mtim, st.st_size);
    if (real_closedir) real_closedir(dir);
    return dc;
}

struct resolve_entry
{
    struct resolve_entry *next;
    char *in;
    char *out;
    double expires;
};

#define RESOLVE_BUCKETS 4096
static struct resolve_entry *resolve_table[RESOLVE_BUCKETS];

static int resolve_cache_get(const char *in, char *out, size_t outsz, double now)
{
    unsigned int b = hash_ci(in) % RESOLVE_BUCKETS;
    int found = 0;

    pthread_mutex_lock(&g_lock);
    for (struct resolve_entry *e = resolve_table[b]; e; e = e->next)
    {
        if (!strcmp(e->in, in) && now < e->expires)
        {
            strncpy(out, e->out, outsz - 1);
            out[outsz - 1] = 0;
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return found;
}

static void resolve_cache_put(const char *in, const char *out, double ttl)
{
    unsigned int b = hash_ci(in) % RESOLVE_BUCKETS;
    double now = now_sec();

    pthread_mutex_lock(&g_lock);
    struct resolve_entry *e = resolve_table[b];
    while (e && strcmp(e->in, in)) e = e->next;
    if (!e)
    {
        e = calloc(1, sizeof(*e));
        if (!e)
        {
            pthread_mutex_unlock(&g_lock);
            return;
        }
        e->in = strdup(in);
        if (!e->in)
        {
            free(e);
            pthread_mutex_unlock(&g_lock);
            return;
        }
        e->next = resolve_table[b];
        resolve_table[b] = e;
    }
    char *copy = strdup(out);
    if (!copy)
    {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    free(e->out);
    e->out = copy;
    e->expires = now + ttl;
    pthread_mutex_unlock(&g_lock);
}

/* ------------------------------------------------------------------ */
/* кэш уже разрешённых родительских путей                              */
/* ------------------------------------------------------------------ */
/* Для отсутствующих файлов не нужно каждый раз заново stat'ить все
 * компоненты. Родитель, который уже один раз разрешён, запоминаем;
 * дальше проверяем только последний компонент. Это безопасно: мы
 * никогда не объявляем файл отсутствующим без реального stat'а. */

#define PREFIX_BUCKETS 4096

struct prefix_entry
{
    struct prefix_entry *next;
    char *key;
    char *actual;
};

static struct prefix_entry *prefix_table[PREFIX_BUCKETS];

static int prefix_lookup(const char *path, char *out, size_t outsz)
{
    char key[PATH_MAX];
    if (strlen(path) + 1 > sizeof(key)) return 0;
    lower_copy(path, key, sizeof(key));

    unsigned int b = hash_ci(key) % PREFIX_BUCKETS;
    int found = 0;
    pthread_mutex_lock(&g_lock);
    for (struct prefix_entry *e = prefix_table[b]; e; e = e->next)
    {
        if (!strcmp(e->key, key))
        {
            snprintf(out, outsz, "%s", e->actual);
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return found;
}

static void prefix_put(const char *actual)
{
    char key[PATH_MAX];
    if (strlen(actual) + 1 > sizeof(key)) return;
    lower_copy(actual, key, sizeof(key));

    unsigned int b = hash_ci(key) % PREFIX_BUCKETS;
    pthread_mutex_lock(&g_lock);
    for (struct prefix_entry *e = prefix_table[b]; e; e = e->next)
    {
        if (!strcmp(e->key, key))
        {
            pthread_mutex_unlock(&g_lock);
            return;
        }
    }

    struct prefix_entry *e = malloc(sizeof(*e));
    if (!e)
    {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    e->key = strdup(key);
    e->actual = strdup(actual);
    if (!e->key || !e->actual)
    {
        free(e->key);
        free(e->actual);
        free(e);
        pthread_mutex_unlock(&g_lock);
        return;
    }
    e->next = prefix_table[b];
    prefix_table[b] = e;
    pthread_mutex_unlock(&g_lock);
}

static int resolve_last_component(const char *parent, const char *base,
                                  char *out, size_t outsz, int allow_missing_last)
{
    char candidate[PATH_MAX];
    int n = snprintf(candidate, sizeof(candidate), "%s/%s", parent, base);
    if (n <= 0 || (size_t)n >= sizeof(candidate)) return 0;

    struct stat st;
    if (real_xstat && real_xstat(1, candidate, &st) == 0)
    {
        snprintf(out, outsz, "%s", candidate);
        return 1;
    }

    struct dir_cache *dc = dir_cache_get_by_path(parent);
    if (!dc)
    {
        if (allow_missing_last)
        {
            snprintf(out, outsz, "%s", candidate);
            return 1;
        }
        return 0;
    }

    char actual[256];
    int idx;
    pthread_mutex_lock(&g_lock);
    idx = dir_cache_lookup_name_locked(dc, base);
    if (idx >= 0)
    {
        strncpy(actual, dc->ents[idx].d_name, sizeof(actual) - 1);
        actual[sizeof(actual) - 1] = 0;
    }
    pthread_mutex_unlock(&g_lock);

    pthread_mutex_lock(&g_lock);
    dir_cache_unref_locked(dc);
    pthread_mutex_unlock(&g_lock);

    if (idx < 0)
    {
        if (allow_missing_last)
        {
            snprintf(out, outsz, "%s", candidate);
            return 1;
        }
        return 0;
    }

    snprintf(out, outsz, "%s/%s", parent, actual);
    return 1;
}

static int resolve_abs_path(const char *abs, char *out, size_t outsz,
                            int allow_missing_last)
{
    char cur[PATH_MAX];
    size_t len = 0;
    const char *p = abs;

    if (strpbrk(abs, "*?<>|\"") || strchr(abs, '\\')) return 0;

    /* Если родитель уже разрешён — проверяем только последний компонент. */
    int plain = !strstr(abs, "/.") && !strstr(abs, "//");
    if (plain)
    {
        const char *slash = strrchr(abs, '/');
        if (slash && slash != abs && slash[1])
        {
            size_t plen = (size_t)(slash - abs);
            char parent[PATH_MAX];
            char cached[PATH_MAX];
            if (plen < sizeof(parent))
            {
                memcpy(parent, abs, plen);
                parent[plen] = 0;
                if (prefix_lookup(parent, cached, sizeof(cached)))
                    return resolve_last_component(cached, slash + 1, out, outsz,
                                                  allow_missing_last);
            }
        }
    }

    cur[0] = 0;
    if (*p == '/') p++;

    while (*p)
    {
        const char *slash = strchr(p, '/');
        size_t n = slash ? (size_t)(slash - p) : strlen(p);
        int is_last = slash == NULL;

        if (n == 0 || (n == 1 && p[0] == '.'))
        {
            p += n;
            if (*p == '/') p++;
            continue;
        }
        if (n >= 256) return 0;

        char comp[256];
        memcpy(comp, p, n);
        comp[n] = 0;

        if (n == 2 && comp[0] == '.' && comp[1] == '.')
        {
            if (len + 3 >= sizeof(cur)) return 0;
            cur[len++] = '/';
            cur[len++] = '.';
            cur[len++] = '.';
            cur[len] = 0;
        }
        else
        {
            char candidate[PATH_MAX];
            int cn = snprintf(candidate, sizeof(candidate), "%s/%s",
                              len ? cur : "", comp);
            if (cn <= 0 || (size_t)cn >= sizeof(candidate)) return 0;

            struct stat st;
            const char *actual = comp;
            char actual_buf[256];

            if (real_xstat && real_xstat(1, candidate, &st) == 0)
            {
                actual = comp;
            }
            else
            {
                struct dir_cache *dc = dir_cache_get_by_path(len ? cur : "/");
                if (!dc)
                {
                    if (is_last && allow_missing_last) actual = comp;
                    else return 0;
                }
                else
                {
                    pthread_mutex_lock(&g_lock);
                    int idx = dir_cache_lookup_name_locked(dc, comp);
                    if (idx >= 0)
                    {
                        strncpy(actual_buf, dc->ents[idx].d_name, sizeof(actual_buf) - 1);
                        actual_buf[sizeof(actual_buf) - 1] = 0;
                        actual = actual_buf;
                    }
                    pthread_mutex_unlock(&g_lock);

                    pthread_mutex_lock(&g_lock);
                    dir_cache_unref_locked(dc);
                    pthread_mutex_unlock(&g_lock);

                    if (idx < 0)
                    {
                        /* O_CREAT: последнего компонента может ещё не быть —
                         * оставляем его как есть, но родителя уже исправили. */
                        if (is_last && allow_missing_last) actual = comp;
                        else return 0;
                    }
                }
            }

            int an = snprintf(cur + len, sizeof(cur) - len, "/%s", actual);
            if (an <= 0 || (size_t)an >= sizeof(cur) - len) return 0;
            len += (size_t)an;
            if (len) prefix_put(cur);
        }

        p += n;
        if (*p == '/') p++;
    }

    if (len == 0) snprintf(out, outsz, "/");
    else snprintf(out, outsz, "%s", cur);
    return 1;
}

/* Возвращает 1 и правильный регистр; 0 — если разрешить нельзя.
 * Неудачи тоже кэшируются, чтобы игра не долбила один и тот же путь.
 * allow_missing_last — для open(O_CREAT): последний компонент может быть
 * новым, но регистр всех родителей всё равно нужно исправить. */
static int resolve_for_path_impl(int dirfd, const char *path, char *out, size_t outsz,
                                 int allow_missing_last)
{
    char abs[PATH_MAX];
    if (!make_abs(dirfd, path, abs, sizeof(abs))) return 0;
    if (!in_resolve_root(abs)) return 0;

    __sync_fetch_and_add(&g_resolve_try, 1);
    double now = now_sec();
    if (!allow_missing_last && resolve_cache_get(abs, out, outsz, now))
    {
        if (out[0]) __sync_fetch_and_add(&g_resolve_cache, 1);
        else        __sync_fetch_and_add(&g_resolve_neg, 1);
        return out[0] != 0;
    }

    /* Статические ассеты (.skins/.lom/.cmd/.wav/.ogg), которых нет
     * нигде в индексе, отсекаем сразу — игра их всё равно не найдёт. */
    if (!allow_missing_last && static_asset_missing(abs))
    {
        resolve_cache_put(abs, "", RESOLVE_NEG_TTL);
        return 0;
    }

    /* Полный индекс: один хэш-поиск вместо stat'а каждого компонента.
     * Пути с ".."/"." и двойными слэшами не индексируем — для них
     * остаётся старый обход компонентов. */
    int use_index = !strstr(abs, "/.") && !strstr(abs, "//");
    int idx = use_index ? path_index_lookup(abs, out, outsz) : -1;
    if (idx > 0)
    {
        __sync_fetch_and_add(&g_resolve_ok, 1);
        if (!allow_missing_last) resolve_cache_put(abs, out, 60.0);
        return 1;
    }
    if (idx == 0 && !allow_missing_last && path_index_fastfail_enabled() &&
        path_index_parent_unchanged(abs))
    {
        __sync_fetch_and_add(&g_index_fast_fail, 1);
        __sync_fetch_and_add(&g_resolve_fail, 1);
        note_resolve_fail(abs);
        resolve_log_fail(abs, path, idx, allow_missing_last);
        resolve_cache_put(abs, "", RESOLVE_NEG_TTL);
        return 0;
    }

    if (!resolve_abs_path(abs, out, outsz, allow_missing_last))
    {
        __sync_fetch_and_add(&g_resolve_fail, 1);
        note_resolve_fail(abs);
        resolve_log_fail(abs, path, idx, allow_missing_last);
        if (!allow_missing_last) resolve_cache_put(abs, "", RESOLVE_NEG_TTL);
        return 0;
    }
    __sync_fetch_and_add(&g_resolve_ok, 1);
    if (!allow_missing_last) resolve_cache_put(abs, out, 60.0);
    return 1;
}

/* Таймер вокруг резолва: по нему видно, сколько реально стоит слой. */
static int resolve_for_path(int dirfd, const char *path, char *out, size_t outsz,
                            int allow_missing_last)
{
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int ret = resolve_for_path_impl(dirfd, path, out, outsz, allow_missing_last);
    clock_gettime(CLOCK_MONOTONIC, &t1);

    unsigned long ns = (unsigned long)((t1.tv_sec - t0.tv_sec) * 1000000000L +
                                       (t1.tv_nsec - t0.tv_nsec));
    __sync_fetch_and_add(&g_resolve_ns, ns);

    unsigned long old = g_resolve_max_ns;
    while (ns > old && !__sync_bool_compare_and_swap(&g_resolve_max_ns, old, ns))
        old = g_resolve_max_ns;
    return ret;
}

/* VFAT-совместимый readdir: отдаём Wine уже готовые короткие имена,
 * чтобы он не пересчитывал их на каждом обходе. */
struct vfat_state
{
    int fd;
    dev_t dev;
    ino_t ino;
    struct dir_cache *dc;
    size_t pos;
    struct vfat_state *next;
};

static struct vfat_state *vfat_states;
static __thread struct vfat_state *t_vfat_state;

static struct dir_cache *vfat_get_dc_for_fd(const struct stat *st,
                                            const char *path)
{
    pthread_mutex_lock(&g_lock);
    struct dir_cache *dc = dir_cache_find_locked(st->st_dev, st->st_ino,
                                                 &st->st_mtim, st->st_size);
    if (dc) __sync_fetch_and_add(&g_dir_hit, 1);
    pthread_mutex_unlock(&g_lock);
    if (dc) return dc;

    DIR *dir = real_opendir ? real_opendir(path) : NULL;
    if (!dir) return NULL;
    __sync_fetch_and_add(&g_dir_build, 1);
    dc = dir_cache_build(dir, st->st_dev, st->st_ino, &st->st_mtim, st->st_size);
    if (real_closedir) real_closedir(dir);
    return dc;
}

/* Возвращает 1, если запрос обработан, 0 — если это не наш каталог. */
static int vfat_emit_locked(struct vfat_state *state, void *arg, int is32)
{
    kernel_dirent *de = arg;
    kernel_dirent32 *de32 = arg;

    if (!state->dc) return 0;

    if (is32)
    {
        de32[0].d_reclen = 0;
        de32[0].d_name[0] = 0;
        de32[1].d_reclen = 0;
        de32[1].d_name[0] = 0;
    }
    else
    {
        de[0].d_reclen = 0;
        de[0].d_name[0] = 0;
        de[1].d_reclen = 0;
        de[1].d_name[0] = 0;
    }

    if (state->pos >= state->dc->count) return 1;

    struct dirent *e = &state->dc->ents[state->pos];
    const char *short_name = state->dc->short_names[state->pos];

    if (is32)
    {
        if (short_name[0])
        {
            strncpy(de32[0].d_name, short_name, VFAT_NAME_LEN);
            de32[0].d_name[VFAT_NAME_LEN] = 0;
            strncpy(de32[1].d_name, e->d_name, VFAT_NAME_LEN);
            de32[1].d_name[VFAT_NAME_LEN] = 0;
        }
        else
        {
            strncpy(de32[0].d_name, e->d_name, VFAT_NAME_LEN);
            de32[0].d_name[VFAT_NAME_LEN] = 0;
            /* Для легального 8.3 короткое имя совпадает с длинным.
             * Отдаём его явно, чтобы Wine не вызывал
             * is_legal_8dot3_name()/hash_short_file_name(). */
            strncpy(de32[1].d_name, e->d_name, VFAT_NAME_LEN);
            de32[1].d_name[VFAT_NAME_LEN] = 0;
        }
        de32[0].d_ino = (int32_t)e->d_ino;
        de32[0].d_off = (int32_t)(state->pos + 1);
        de32[0].d_reclen = 1;
    }
    else
    {
        if (short_name[0])
        {
            strncpy(de[0].d_name, short_name, VFAT_NAME_LEN);
            de[0].d_name[VFAT_NAME_LEN] = 0;
            strncpy(de[1].d_name, e->d_name, VFAT_NAME_LEN);
            de[1].d_name[VFAT_NAME_LEN] = 0;
        }
        else
        {
            strncpy(de[0].d_name, e->d_name, VFAT_NAME_LEN);
            de[0].d_name[VFAT_NAME_LEN] = 0;
            strncpy(de[1].d_name, e->d_name, VFAT_NAME_LEN);
            de[1].d_name[VFAT_NAME_LEN] = 0;
        }
        de[0].d_ino = e->d_ino;
        de[0].d_off = (long)(state->pos + 1);
        de[0].d_reclen = 1;
    }
    state->pos++;
    return 1;
}

static int vfat_readdir(int fd, void *arg, int is32)
{
    struct stat st;
    char path[PATH_MAX];
    char proc[64];
    struct vfat_state *state = NULL;

    if (!arg) return 0;

    /* Горячий путь: те же fd/каталог, что и в прошлый раз, позиция не
     * сброшена lseek'ом. Ни мьютекса, ни поиска по списку. */
    struct vfat_state *ts = t_vfat_state;
    if (ts && ts->fd == fd && ts->dc && ts->pos > 0)
        return vfat_emit_locked(ts, arg, is32);

    if (fstat(fd, &st) != 0) return 0;

    snprintf(proc, sizeof(proc), "/proc/self/fd/%d", fd);
    ssize_t n = readlink(proc, path, sizeof(path) - 1);
    if (n <= 0) return 0;
    path[n] = 0;
    if (!in_root(path))
    {
        if (getenv("LOCKON_FSCACHE_DEBUG") && strstr(path, "LockOn"))
            fprintf(stderr, "fs_cache: vfat skip %s\n", path);
        return 0;
    }

    pthread_mutex_lock(&g_lock);
    for (struct vfat_state *s = vfat_states; s; s = s->next)
    {
        if (s->fd != fd) continue;

        int same_dir = s->dev == st.st_dev && s->ino == st.st_ino;
        int fresh = s->dc &&
                    s->dc->mtim.tv_sec == st.st_mtim.tv_sec &&
                    s->dc->mtim.tv_nsec == st.st_mtim.tv_nsec &&
                    s->dc->size == st.st_size;

        if (same_dir && fresh)
        {
            state = s;
            break;
        }

        /* fd переиспользован или каталог изменился — снимок невалиден. */
        dir_cache_unref_locked(s->dc);
        s->dc = NULL;
        s->pos = 0;
        s->dev = st.st_dev;
        s->ino = st.st_ino;
        state = s;
        break;
    }
    pthread_mutex_unlock(&g_lock);

    if (!state)
    {
        struct vfat_state *ns = calloc(1, sizeof(*ns));
        if (!ns) return 0;
        ns->fd = fd;
        ns->dev = st.st_dev;
        ns->ino = st.st_ino;

        pthread_mutex_lock(&g_lock);
        for (struct vfat_state *s = vfat_states; s; s = s->next)
            if (s->fd == fd) { state = s; break; }
        if (!state)
        {
            ns->next = vfat_states;
            vfat_states = ns;
            state = ns;
            ns = NULL;
        }
        pthread_mutex_unlock(&g_lock);
        free(ns);
    }

    if (!state->dc)
    {
        struct dir_cache *dc = vfat_get_dc_for_fd(&st, path);
        if (!dc) return 0;

        pthread_mutex_lock(&g_lock);
        if (!state->dc)
        {
            state->dc = dc;
            state->pos = 0;
            dc = NULL;
        }
        if (dc) dir_cache_unref_locked(dc);
        pthread_mutex_unlock(&g_lock);
    }

    t_vfat_state = state;
    pthread_mutex_lock(&g_lock);
    if (state->pos == 0 && state->dc->count > 100 && getenv("LOCKON_FSCACHE_DEBUG"))
        fprintf(stderr, "fs_cache: vfat handle %s (%zu entries)\n", path, state->dc->count);
    int r = vfat_emit_locked(state, arg, is32);
    pthread_mutex_unlock(&g_lock);
    return r;
}

int ioctl(int fd, unsigned long request, ...)
{
    pthread_once(&real_once, init_reals);

    va_list ap;
    va_start(ap, request);
    void *arg = va_arg(ap, void *);
    va_end(ap);

    if (request == VFAT_IOCTL_READDIR_BOTH)
    {
        __sync_fetch_and_add(&g_vfat64, 1);
        if (vfat_readdir(fd, arg, 0)) return 0;
    }
    else if (request == VFAT_IOCTL_READDIR_BOTH32)
    {
        __sync_fetch_and_add(&g_vfat32, 1);
        if (vfat_readdir(fd, arg, 1)) return 0;
    }

    return real_ioctl ? real_ioctl(fd, request, arg) : -1;
}

/* Wine выставляет каталог в начало через lseek(fd, 0, SEEK_SET) перед
 * каждым обходом. Сбрасываем позицию VFAT-состояния, чтобы обход
 * начинался с первой записи, а не с середины/конца. */
off_t lseek(int fd, off_t offset, int whence)
{
    pthread_once(&real_once, init_reals);
    off_t ret = real_lseek ? real_lseek(fd, offset, whence) : (off_t)-1;
    if (ret >= 0 && offset == 0 && whence == SEEK_SET)
    {
        pthread_mutex_lock(&g_lock);
        for (struct vfat_state *s = vfat_states; s; s = s->next)
            if (s->fd == fd) { s->pos = 0; break; }
        pthread_mutex_unlock(&g_lock);
    }
    return ret;
}

static struct dir_state *find_dir_state_locked(DIR *dir)
{
    struct dir_state *s = dir_states;
    while (s && s->dir != dir) s = s->next;
    return s;
}

DIR *opendir(const char *name)
{
    pthread_once(&real_once, init_reals);
    if (!real_opendir) return NULL;
    {
        char abs[PATH_MAX];
        if (make_abs(AT_FDCWD, name, abs, sizeof(abs)) && in_resolve_root(abs) &&
            static_asset_missing(abs))
        {
            errno = ENOENT;
            return NULL;
        }
    }
    DIR *d = real_opendir(name);
    if (!d && errno == ENOENT)
    {
        char resolved[PATH_MAX];
        if (resolve_for_path(AT_FDCWD, name, resolved, sizeof(resolved), 0))
            d = real_opendir(resolved);
    }
    if (d) register_dir_state(d);
    return d;
}

DIR *fdopendir(int fd)
{
    pthread_once(&real_once, init_reals);
    if (!real_fdopendir) return NULL;
    DIR *d = real_fdopendir(fd);
    if (d) register_dir_state(d);
    return d;
}

static struct dirent *cached_readdir(DIR *dir)
{
    struct dir_state *state;
    struct dirent *ret = NULL;

    pthread_mutex_lock(&g_lock);
    state = find_dir_state_locked(dir);
    if (state && state->cache)
    {
        if (state->pos < state->cache->count)
            ret = &state->cache->ents[state->pos++];
        else
            errno = 0;
        pthread_mutex_unlock(&g_lock);
        return ret;
    }
    pthread_mutex_unlock(&g_lock);

    return real_readdir ? real_readdir(dir) : NULL;
}

struct dirent *readdir(DIR *dir)
{
    pthread_once(&real_once, init_reals);
    return cached_readdir(dir);
}

struct dirent64 *readdir64(DIR *dir)
{
    pthread_once(&real_once, init_reals);
    return (struct dirent64 *)cached_readdir(dir);
}

int closedir(DIR *dir)
{
    pthread_once(&real_once, init_reals);
    struct dir_state *state = NULL;

    pthread_mutex_lock(&g_lock);
    struct dir_state **pp = &dir_states;
    while (*pp && (*pp)->dir != dir) pp = &(*pp)->next;
    if (*pp)
    {
        state = *pp;
        *pp = state->next;
    }
    if (state && state->cache)
        dir_cache_unref_locked(state->cache);
    pthread_mutex_unlock(&g_lock);

    free(state);
    return real_closedir ? real_closedir(dir) : -1;
}

void rewinddir(DIR *dir)
{
    pthread_once(&real_once, init_reals);
    pthread_mutex_lock(&g_lock);
    struct dir_state *state = find_dir_state_locked(dir);
    if (state && state->cache)
    {
        state->pos = 0;
        pthread_mutex_unlock(&g_lock);
        return;
    }
    pthread_mutex_unlock(&g_lock);
    if (real_rewinddir) real_rewinddir(dir);
}

void seekdir(DIR *dir, long loc)
{
    pthread_once(&real_once, init_reals);
    pthread_mutex_lock(&g_lock);
    struct dir_state *state = find_dir_state_locked(dir);
    if (state && state->cache)
    {
        state->pos = loc < 0 ? 0 : (size_t)loc;
        if (state->pos > state->cache->count) state->pos = state->cache->count;
        pthread_mutex_unlock(&g_lock);
        return;
    }
    pthread_mutex_unlock(&g_lock);
    if (real_seekdir) real_seekdir(dir, loc);
}

long telldir(DIR *dir)
{
    pthread_once(&real_once, init_reals);
    pthread_mutex_lock(&g_lock);
    struct dir_state *state = find_dir_state_locked(dir);
    if (state && state->cache)
    {
        long pos = (long)state->pos;
        pthread_mutex_unlock(&g_lock);
        return pos;
    }
    pthread_mutex_unlock(&g_lock);
    return real_telldir ? real_telldir(dir) : 0;
}

/* ------------------------------------------------------------------ */
/* stat cache                                                          */
/* ------------------------------------------------------------------ */

struct stat_entry
{
    struct stat_entry *next;
    char *key;
    unsigned int hash;
    int follow;
    int ret;
    int err;
    struct stat st;
    double expires;
};

#define STAT_BUCKETS 8192
static struct stat_entry *stat_table[STAT_BUCKETS];

static unsigned int str_hash(const char *s)
{
    uint64_t h = 1469598103934665603ULL;
    while (*s)
    {
        h ^= (unsigned char)*s++;
        h *= 1099511628211ULL;
    }
    return (unsigned int)(h ^ (h >> 32));
}

/* follow: 1 = stat, 0 = lstat. Ключ включает тип, т.к. symlink
 * разрешается по-разному. Вызывать под g_lock. */
static int stat_cache_get_locked(const char *key, int follow, struct stat *st,
                                 double now, int *ret_out, int *err_out)
{
    unsigned int b = str_hash(key) % STAT_BUCKETS;
    for (struct stat_entry *e = stat_table[b]; e; e = e->next)
    {
        if (e->follow == follow && !strcmp(e->key, key))
        {
            if (now < e->expires)
            {
                if (e->ret == 0 && st) *st = e->st;
                *ret_out = e->ret;
                *err_out = e->err;
                return 1;
            }
            return 0;
        }
    }
    return 0;
}

static void stat_cache_put(const char *key, int follow, int ret,
                           const struct stat *st, int err, double expires)
{
    unsigned int b = str_hash(key) % STAT_BUCKETS;
    struct stat_entry *e = stat_table[b];
    while (e)
    {
        if (e->follow == follow && !strcmp(e->key, key)) break;
        e = e->next;
    }
    if (!e)
    {
        e = calloc(1, sizeof(*e));
        if (!e) return;
        e->key = strdup(key);
        if (!e->key)
        {
            free(e);
            return;
        }
        e->next = stat_table[b];
        stat_table[b] = e;
    }
    e->follow = follow;
    e->ret = ret;
    e->err = err;
    e->expires = expires;
    if (st) e->st = *st;
}

static int cached_stat(int ver, int dirfd, const char *path, struct stat *st, int follow)
{
    pthread_once(&real_once, init_reals);

    char abs[PATH_MAX];
    if (!make_abs(dirfd, path, abs, sizeof(abs)) || !in_root(abs))
    {
        if (follow) return real_xstat ? real_xstat(ver, path, st) : -1;
        return real_lxstat ? real_lxstat(ver, path, st) : -1;
    }

    /* Пробы отсутствующих статических ассетов отсекаем до stat. */
    if (in_resolve_root(abs) && static_asset_missing(abs))
    {
        errno = ENOENT;
        return -1;
    }

    char key[PATH_MAX + 2];
    snprintf(key, sizeof(key), "%c%s", follow ? 'S' : 'L', abs);

    double now = now_sec();
    int cret = 0, cerr = 0;

    pthread_mutex_lock(&g_lock);
    int hit = stat_cache_get_locked(key, follow, st, now, &cret, &cerr);
    if (hit) __sync_fetch_and_add(&g_stat_hit, 1);
    else     __sync_fetch_and_add(&g_stat_miss, 1);
    pthread_mutex_unlock(&g_lock);
    if (hit)
    {
        errno = cerr;
        return cret;
    }

    int ret, err;
    if (dirfd == AT_FDCWD)
    {
        if (follow) ret = real_xstat ? real_xstat(ver, path, st) : -1;
        else        ret = real_lxstat ? real_lxstat(ver, path, st) : -1;
    }
    else
    {
        int flags = follow ? 0 : AT_SYMLINK_NOFOLLOW;
        ret = real_fxstatat ? real_fxstatat(ver, dirfd, path, st, flags) : -1;
    }
    err = errno;

    if (ret == -1 && err == ENOENT)
    {
        char resolved[PATH_MAX];
        if (resolve_for_path(dirfd, path, resolved, sizeof(resolved), 0) &&
            strcmp(resolved, abs) != 0)
        {
            int r2 = follow ? real_xstat ? real_xstat(ver, resolved, st) : -1
                            : real_lxstat ? real_lxstat(ver, resolved, st) : -1;
            if (r2 == 0)
            {
                ret = 0;
                err = 0;
            }
        }
    }

    pthread_mutex_lock(&g_lock);
    stat_cache_put(key, follow, ret, ret == 0 ? st : NULL, err, now + STAT_TTL);
    pthread_mutex_unlock(&g_lock);

    errno = err;
    return ret;
}

int __xstat(int ver, const char *path, struct stat *st)
{
    return cached_stat(ver, AT_FDCWD, path, st, 1);
}

int __lxstat(int ver, const char *path, struct stat *st)
{
    return cached_stat(ver, AT_FDCWD, path, st, 0);
}

int __fxstatat(int ver, int dirfd, const char *path, struct stat *st, int flags)
{
    return cached_stat(ver, dirfd, path, st, !(flags & AT_SYMLINK_NOFOLLOW));
}

int open(const char *path, int flags, ...)
{
    pthread_once(&real_once, init_reals);
    mode_t mode = 0;
    if (flags & (O_CREAT
#ifdef O_TMPFILE
                 | O_TMPFILE
#endif
                ))
    {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }

    int creating = (flags & O_CREAT) != 0;
#ifdef O_TMPFILE
    if (flags & O_TMPFILE) creating = 1;
#endif
    if (!creating)
    {
        char abs[PATH_MAX];
        if (make_abs(AT_FDCWD, path, abs, sizeof(abs)) && in_resolve_root(abs) &&
            static_asset_missing(abs))
        {
            errno = ENOENT;
            return -1;
        }
    }

    int fd = real_open(path, flags, mode);
    if (fd < 0 && errno == ENOENT)
    {
        char resolved[PATH_MAX];
        int allow_missing = (flags & O_CREAT) != 0;
        if (resolve_for_path(AT_FDCWD, path, resolved, sizeof(resolved), allow_missing) &&
            strcmp(resolved, path) != 0)
            fd = real_open(resolved, flags, mode);
    }
    return fd;
}

int openat(int dirfd, const char *path, int flags, ...)
{
    pthread_once(&real_once, init_reals);
    mode_t mode = 0;
    if (flags & (O_CREAT
#ifdef O_TMPFILE
                 | O_TMPFILE
#endif
                ))
    {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }

    int creating = (flags & O_CREAT) != 0;
#ifdef O_TMPFILE
    if (flags & O_TMPFILE) creating = 1;
#endif
    if (!creating)
    {
        char abs[PATH_MAX];
        if (make_abs(dirfd, path, abs, sizeof(abs)) && in_resolve_root(abs) &&
            static_asset_missing(abs))
        {
            errno = ENOENT;
            return -1;
        }
    }

    int fd = real_openat(dirfd, path, flags, mode);
    if (fd < 0 && errno == ENOENT)
    {
        char resolved[PATH_MAX];
        int allow_missing = (flags & O_CREAT) != 0;
        if (resolve_for_path(dirfd, path, resolved, sizeof(resolved), allow_missing) &&
            strcmp(resolved, path) != 0)
            fd = real_openat(AT_FDCWD, resolved, flags, mode);
    }
    return fd;
}

FILE *fopen(const char *path, const char *mode)
{
    pthread_once(&real_once, init_reals);
    FILE *f = real_fopen ? real_fopen(path, mode) : NULL;
    if (!f && errno == ENOENT)
    {
        char resolved[PATH_MAX];
        if (resolve_for_path(AT_FDCWD, path, resolved, sizeof(resolved), 0) &&
            strcmp(resolved, path) != 0)
            f = real_fopen ? real_fopen(resolved, mode) : NULL;
    }
    return f;
}

FILE *fopen64(const char *path, const char *mode)
{
    pthread_once(&real_once, init_reals);
    FILE *f = real_fopen64 ? real_fopen64(path, mode) : NULL;
    if (!f && errno == ENOENT)
    {
        char resolved[PATH_MAX];
        if (resolve_for_path(AT_FDCWD, path, resolved, sizeof(resolved), 0) &&
            strcmp(resolved, path) != 0)
            f = real_fopen64 ? real_fopen64(resolved, mode) : NULL;
    }
    return f;
}

ssize_t readlink(const char *path, char *buf, size_t bufsiz)
{
    pthread_once(&real_once, init_reals);
    ssize_t ret = real_readlink ? real_readlink(path, buf, bufsiz) : -1;
    if (ret < 0 && errno == ENOENT)
    {
        char resolved[PATH_MAX];
        if (resolve_for_path(AT_FDCWD, path, resolved, sizeof(resolved), 0) &&
            strcmp(resolved, path) != 0)
            ret = real_readlink ? real_readlink(resolved, buf, bufsiz) : -1;
    }
    return ret;
}

int chdir(const char *path)
{
    pthread_once(&real_once, init_reals);
    invalidate_cwd();
    int ret = real_chdir ? real_chdir(path) : -1;
    if (ret < 0 && errno == ENOENT)
    {
        char resolved[PATH_MAX];
        if (resolve_for_path(AT_FDCWD, path, resolved, sizeof(resolved), 0) &&
            strcmp(resolved, path) != 0)
            ret = real_chdir ? real_chdir(resolved) : -1;
    }
    return ret;
}

int fchdir(int fd)
{
    pthread_once(&real_once, init_reals);
    invalidate_cwd();
    return real_fchdir ? real_fchdir(fd) : -1;
}

/* ------------------------------------------------------------------ */
/* xattr cache                                                         */
/* ------------------------------------------------------------------ */

struct xattr_entry
{
    struct xattr_entry *next;
    char *key;
    int ret;
    int err;
    void *data;
    size_t len;
    double expires;
};

#define XATTR_BUCKETS 4096
static struct xattr_entry *xattr_table[XATTR_BUCKETS];

static ssize_t cached_xattr(int dirfd, const char *path, const char *name,
                            void *value, size_t size, int mode)
{
    /* mode: 0 = getxattr, 1 = lgetxattr, 2 = fgetxattr */
    pthread_once(&real_once, init_reals);

    /* Запрос длины не кэшируем — он редкий. */
    if (!value || !size)
    {
        if (mode == 2) return real_fgetxattr ? real_fgetxattr(dirfd, name, value, size) : -1;
        if (mode == 1) return real_lgetxattr ? real_lgetxattr(path, name, value, size) : -1;
        return real_getxattr ? real_getxattr(path, name, value, size) : -1;
    }

    char abs[PATH_MAX];
    if (!make_abs(dirfd, path, abs, sizeof(abs)) || !in_root(abs))
    {
        if (mode == 2) return real_fgetxattr ? real_fgetxattr(dirfd, name, value, size) : -1;
        if (mode == 1) return real_lgetxattr ? real_lgetxattr(path, name, value, size) : -1;
        return real_getxattr ? real_getxattr(path, name, value, size) : -1;
    }

    char key[PATH_MAX + 256];
    int n = snprintf(key, sizeof(key), "%c\n%s\n%s", mode == 2 ? 'F' : (mode == 1 ? 'L' : 'G'), abs, name);
    if (n <= 0 || (size_t)n >= sizeof(key))
    {
        if (mode == 2) return real_fgetxattr ? real_fgetxattr(dirfd, name, value, size) : -1;
        if (mode == 1) return real_lgetxattr ? real_lgetxattr(path, name, value, size) : -1;
        return real_getxattr ? real_getxattr(path, name, value, size) : -1;
    }

    double now = now_sec();
    unsigned int b = str_hash(key) % XATTR_BUCKETS;

    pthread_mutex_lock(&g_lock);
    for (struct xattr_entry *e = xattr_table[b]; e; e = e->next)
    {
        if (!strcmp(e->key, key) && now < e->expires)
        {
            if (e->ret < 0)
            {
                errno = e->err;
                __sync_fetch_and_add(&g_xattr_hit, 1);
                pthread_mutex_unlock(&g_lock);
                return -1;
            }
            if ((size_t)e->ret > size)
            {
                errno = ERANGE;
                pthread_mutex_unlock(&g_lock);
                return -1;
            }
            memcpy(value, e->data, e->ret);
            ssize_t r = e->ret;
            __sync_fetch_and_add(&g_xattr_hit, 1);
            pthread_mutex_unlock(&g_lock);
            return r;
        }
    }
    __sync_fetch_and_add(&g_xattr_miss, 1);
    pthread_mutex_unlock(&g_lock);

    ssize_t ret;
    int err;
    if (mode == 2) ret = real_fgetxattr ? real_fgetxattr(dirfd, name, value, size) : -1;
    else if (mode == 1) ret = real_lgetxattr ? real_lgetxattr(path, name, value, size) : -1;
    else ret = real_getxattr ? real_getxattr(path, name, value, size) : -1;
    err = errno;

    if (ret >= 0 || err != ERANGE)
    {
        pthread_mutex_lock(&g_lock);
        struct xattr_entry *e = xattr_table[b];
        while (e && strcmp(e->key, key)) e = e->next;
        if (!e)
        {
            e = calloc(1, sizeof(*e));
            if (e)
            {
                e->key = strdup(key);
                if (!e->key)
                {
                    free(e);
                    e = NULL;
                }
                else
                {
                    e->next = xattr_table[b];
                    xattr_table[b] = e;
                }
            }
        }
        if (e)
        {
            free(e->data);
            e->data = NULL;
            e->len = 0;
            e->ret = (int)ret;
            e->err = err;
            e->expires = now + XATTR_TTL;
            if (ret > 0)
            {
                e->data = malloc((size_t)ret);
                if (e->data)
                {
                    memcpy(e->data, value, (size_t)ret);
                    e->len = (size_t)ret;
                }
                else
                {
                    e->ret = -1;
                    e->err = ENOMEM;
                }
            }
        }
        pthread_mutex_unlock(&g_lock);
    }

    errno = err;
    return ret;
}

ssize_t getxattr(const char *path, const char *name, void *value, size_t size)
{
    return cached_xattr(AT_FDCWD, path, name, value, size, 0);
}

ssize_t lgetxattr(const char *path, const char *name, void *value, size_t size)
{
    return cached_xattr(AT_FDCWD, path, name, value, size, 1);
}

ssize_t fgetxattr(int fd, const char *name, void *value, size_t size)
{
    return cached_xattr(fd, "", name, value, size, 2);
}

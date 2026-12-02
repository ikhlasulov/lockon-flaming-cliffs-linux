/*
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
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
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
}

/* ------------------------------------------------------------------ */
/* configuration                                                       */
/* ------------------------------------------------------------------ */

/* Кэшируем только пути внутри этого корня. Всё остальное — passthrough. */
static char *g_root;
static size_t g_root_len;

/* Сколько секунд считать метаданные файла актуальными. Каталоги
 * проверяются по mtime/size, а не по таймеру. */
#define STAT_TTL   1.0
#define XATTR_TTL  15.0

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static unsigned long g_stat_hit, g_stat_miss;
static unsigned long g_xattr_hit, g_xattr_miss;
static unsigned long g_dir_build, g_dir_hit;
static unsigned long g_vfat64, g_vfat32;

__attribute__((destructor)) static void dump_stats(void)
{
    if (!getenv("LOCKON_FSCACHE_DEBUG")) return;
    fprintf(stderr,
            "fs_cache: stat hit=%lu miss=%lu; xattr hit=%lu miss=%lu; dir build=%lu hit=%lu; vfat64=%lu vfat32=%lu\n",
            g_stat_hit, g_stat_miss, g_xattr_hit, g_xattr_miss, g_dir_build, g_dir_hit,
            g_vfat64, g_vfat32);
}

static void dump_stats_signal(int sig)
{
    (void)sig;
    dump_stats();
}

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
    if (getenv("LOCKON_FSCACHE_DEBUG"))
        fprintf(stderr, "fs_cache: root=%s\n", g_root);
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

static __thread char t_cwd[PATH_MAX];
static __thread int t_cwd_valid;

static const char *get_cwd_cached(void)
{
    if (!t_cwd_valid)
    {
        if (!getcwd(t_cwd, sizeof(t_cwd)))
            t_cwd[0] = 0;
        t_cwd_valid = 1;
    }
    return t_cwd;
}

static void invalidate_cwd(void)
{
    t_cwd_valid = 0;
}

/* Собирает абсолютный путь (без realpath — это было бы дороже кэша). */
static int make_abs(int dirfd, const char *path, char *out, size_t outsz)
{
    if (!path || !*path) return 0;

    if (path[0] == '/')
    {
        if (strlen(path) + 1 > outsz) return 0;
        strcpy(out, path);
        return 1;
    }

    if (dirfd == AT_FDCWD)
    {
        const char *cwd = get_cwd_cached();
        if (!cwd || !*cwd) return 0;
        int n = snprintf(out, outsz, "%s/%s", cwd, path);
        return n > 0 && (size_t)n < outsz;
    }

    char proc[64];
    snprintf(proc, sizeof(proc), "/proc/self/fd/%d", dirfd);
    ssize_t n = readlink(proc, out, outsz - 1);
    if (n < 0) return 0;
    out[n] = 0;
    if (!strcmp(path, ".")) return 1;
    size_t l = strlen(out);
    int m = snprintf(out + l, outsz - l, "/%s", path);
    return m > 0 && (size_t)m < outsz - l;
}

static int in_root(const char *abs)
{
    if (!g_root || !g_root_len) return 0;
    if (strncmp(abs, g_root, g_root_len)) return 0;
    return abs[g_root_len] == '/' || abs[g_root_len] == 0;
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
    free(dc);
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
static int vfat_readdir(int fd, void *arg, int is32)
{
    struct stat st;
    char path[PATH_MAX];
    char proc[64];
    kernel_dirent *de = arg;
    kernel_dirent32 *de32 = arg;

    if (!arg) return 0;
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

    struct vfat_state *state = NULL;

    pthread_mutex_lock(&g_lock);
    for (struct vfat_state *s = vfat_states; s; s = s->next)
    {
        if (s->fd != fd) continue;
        if (s->dev == st.st_dev && s->ino == st.st_ino)
        {
            state = s;
            break;
        }
        /* fd переиспользован для другого каталога */
        dir_cache_unref_locked(s->dc);
        s->dev = st.st_dev;
        s->ino = st.st_ino;
        s->dc = NULL;
        s->pos = 0;
        state = s;
        break;
    }
    pthread_mutex_unlock(&g_lock);

    if (!state)
    {
        struct dir_cache *dc = vfat_get_dc_for_fd(&st, path);
        if (!dc) return 0;

        pthread_mutex_lock(&g_lock);
        for (struct vfat_state *s = vfat_states; s; s = s->next)
            if (s->fd == fd) { state = s; break; }
        if (state)
        {
            dir_cache_unref_locked(dc);
        }
        else
        {
            state = calloc(1, sizeof(*state));
            if (!state)
            {
                dir_cache_unref_locked(dc);
                pthread_mutex_unlock(&g_lock);
                return 0;
            }
            state->fd = fd;
            state->dev = st.st_dev;
            state->ino = st.st_ino;
            state->dc = dc;
            state->next = vfat_states;
            vfat_states = state;
        }
        pthread_mutex_unlock(&g_lock);
    }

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

    pthread_mutex_lock(&g_lock);
    if (!state->dc)
    {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    if (state->pos == 0 && state->dc->count > 100 && getenv("LOCKON_FSCACHE_DEBUG"))
        fprintf(stderr, "fs_cache: vfat handle %s (%zu entries)\n", path, state->dc->count);
    if (state->pos < state->dc->count)
    {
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
            }
            de[0].d_ino = e->d_ino;
            de[0].d_off = (long)(state->pos + 1);
            de[0].d_reclen = 1;
        }
        state->pos++;
    }
    pthread_mutex_unlock(&g_lock);
    return 1;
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
    DIR *d = real_opendir(name);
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

int chdir(const char *path)
{
    pthread_once(&real_once, init_reals);
    invalidate_cwd();
    return real_chdir ? real_chdir(path) : -1;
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

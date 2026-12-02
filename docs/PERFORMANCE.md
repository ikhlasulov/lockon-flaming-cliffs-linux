# Performance: the file-operation cache

`scripts/fs_cache.c` is an `LD_PRELOAD` library for the 64-bit Wine process.
It does not rename, copy or modify game files. This document describes what
it caches, the measurements behind it and what remains outside its scope.

## What `fs_cache` does

- **Directory cache** (`opendir`/`readdir`): keeps a directory snapshot in
  memory and rereads it only when the directory's `mtime` or size changes.
- **Metadata cache** (`__xstat`/`__lxstat`/`__fxstatat`, `getxattr`): reduces
  repeated `stat` and `xattr` calls on hot paths.
- **VFAT 8.3 names** (`VFAT_IOCTL_READDIR_BOTH`): computes short names once
  per snapshot and exposes them the way the vfat driver does, removing
  `hash_short_file_name` and `is_legal_8dot3_name` from the startup profile.
- **Game path index** (built lazily, about 10.5k entries in ~50 ms):
  case-insensitive lookup of existing files without walking every path
  component.
- **Parent path cache**: for a missing file, checks only the last component
  instead of the whole path.
- **Static asset short-circuit**: if a file with a given name and extension
  (`.skins`, `.lom`, `.cmd`, `.wav`, `.ogg`) does not exist anywhere in the
  index, the lookup is rejected before `stat`/`open`. Real assets are still
  found through the index or the directory cache.
- **Fast-fail by index is disabled.** Treating "not in the index" as "not on
  disk" broke textures because the game creates some files after startup.
  Enable it only for experiments with `LOCKON_INDEX_FASTFAIL=1`.

Case symlinks are not used. Wine and `fs_cache` handle case-insensitive
lookups without them.

## Measurements

| Check | Before | After |
|---|---:|---:|
| `dir /s C:\Games\LockOn\Bazar` | 1.10 s | 0.55 s |
| Resolve misses per session | 63,987 | ~1,000 |
| CPU samples during first load (`perf`, `cpu-clock`) | 3,862 | 2,240 |
| `hash_short_file_name` in the load profile | ~12% | 0 |
| `is_legal_8dot3_name` in the load profile | ~6% | 0 |
| Resolver time per session | 1.3 s | ~0.07 s |

The load profile after the optimizations is roughly: kernel 25%, ntdll 21%,
libc 13%, msvcrt 8%, `fs_cache` 7%, Wine name handling (`utf8_mbstowcs`,
`append_entry`, `match_filename_part`) 16%, game DLLs 9%.

## What remains

The first mission still loads noticeably longer than subsequent missions,
and stutter can occur when new models or textures appear for the first time.
Profiling shows that the remaining time is spent in Wine's per-entry
directory handling, wineserver and the game's on-demand asset loading, not in
the file-operation cache.

- The main thread is busy in Wine and game code, not in `fs_cache`.
- `wineserver` uses 15–45% of one core during load; off-CPU stacks show short
  `pipe_read`/`read_reply_data` calls.
- The GPU is idle during the loading screen and becomes busy afterwards.
- Disabling `fs_cache` makes loading worse.
- `preload_types = {"map", "world"}`, `TextureLevel = 1` and `WINEESYNC=1`
  did not remove the stutter.
- A native 32-bit Wine build has not been tested; the current build is
  wow64-only.

Further improvement would require a Wine patch or build (for example a
`dir_data` cache keyed by directory and mask) or game-side settings.

## Diagnostics

`run.sh` is quiet by default. For debugging:

```bash
LOCKON_FSCACHE_DEBUG=1 ~/Games/LockOn/run.sh              # final counters
LOCKON_FSCACHE_STATS=/tmp/fs.csv ~/Games/LockOn/run.sh    # once per second
LOCKON_RESOLVE_LOG=/tmp/resolve.log ~/Games/LockOn/run.sh # failed lookups
LOCKON_NO_FSCACHE=1 ~/Games/LockOn/run.sh                 # disable the layer
```

The CPU/off-CPU profile was collected with `perf record -F 99 -g -e
cpu-clock -e sched:sched_switch -p <LOCKON.EXE> -p <wineserver>`.

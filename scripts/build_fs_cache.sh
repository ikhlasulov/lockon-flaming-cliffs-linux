#!/usr/bin/env bash
# Собирает LD_PRELOAD-кэш файловых операций для Wine.
# Использование: build_fs_cache.sh [выходной_файл]
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="${1:-$HERE/fs_cache.so}"

CC="${CC:-}"
if [[ -z "$CC" ]]; then
    for c in cc gcc clang; do
        if command -v "$c" >/dev/null 2>&1; then
            CC="$c"
            break
        fi
    done
fi
[[ -n "$CC" ]] || { echo "Не найден компилятор C (cc/gcc/clang)" >&2; exit 1; }

"$CC" -shared -fPIC -O2 -o "$OUT" "$HERE/fs_cache.c" -ldl -pthread
echo "  собрано: $OUT"

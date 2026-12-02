#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Build the LD_PRELOAD file-operation cache for Wine.
# Usage: build_fs_cache.sh [output]
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="${1:-$HERE/fs_cache.so}"

CC="${CC:-}"
if [[ -z "$CC" ]]; then
    for candidate in cc gcc clang; do
        if command -v "$candidate" >/dev/null 2>&1; then
            CC="$candidate"
            break
        fi
    done
fi
[[ -n "$CC" ]] || { echo "No C compiler found (cc/gcc/clang)" >&2; exit 1; }

"$CC" -shared -fPIC -O2 -Wall -Wextra -o "$OUT" "$HERE/fs_cache.c" -ldl -pthread
echo "  built: $OUT"

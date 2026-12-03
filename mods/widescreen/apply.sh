#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Convenience wrapper for the widescreen editor.  Run it from the
# lockon-flaming-cliffs repository:
#
#   mods/widescreen/apply.sh /path/to/LockOn [--resolution WxH]
#                            [--aspect A] [--fov hor+|off] [--restore]
#
set -e

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="$REPO/scripts/fix_graphics.py"

if [[ $# -lt 1 ]]; then
    echo "usage: $0 /path/to/LockOn [--resolution WxH] [--aspect A] [--fov hor+|off] [--restore]" >&2
    exit 2
fi

GAME="$1"
shift

if [[ ! -f "$EDITOR" ]]; then
    echo "error: $EDITOR not found" >&2
    echo "Run this script from a lockon-flaming-cliffs checkout." >&2
    exit 1
fi

exec python3 "$EDITOR" --game "$GAME" "$@"

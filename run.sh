#!/usr/bin/env bash
# Lock On: Горячие скалы 1.1 (1C) + патч 1.12b + No-CD
# Wine 9.21 staging (Kron4ek) + DXVK + нативные MSXML/d3dxof
set -e

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

export WINEPREFIX="$HERE/prefix"
export LANG=ru_RU.UTF-8
export LC_ALL=ru_RU.UTF-8

cd "$WINEPREFIX/drive_c/Games/LockOn"
exec "$HERE/lib/wine/bin/wine" explorer /desktop=lockon,1024x768 'C:\Games\LockOn\LOCKON.EXE'

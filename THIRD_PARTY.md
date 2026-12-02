# Third-party notices

This project would not work without the following components. None of them
are stored in this repository; Wine, DXVK and winetricks are downloaded
during installation.

## Wine

- Upstream: https://github.com/Kron4ek/Wine-Builds
- Version used by the installer: Wine 9.21 staging, wow64
- Licence: GNU Lesser General Public License 2.1 or later

Wine is a compatibility layer; it is not part of this project.

## DXVK

- Upstream: https://github.com/doitsujin/dxvk
- Version used by the installer: 2.7.1
- Licence: zlib

## winetricks

- Upstream: https://github.com/Winetricks/winetricks
- Version used by the installer: 20260125
- Licence: GNU Lesser General Public License 2.1 or later

winetricks installs native Microsoft runtime components (`vcrun6`,
`d3dxof`) into the local Wine prefix.

## Lock On: Flaming Cliffs

Lock On: Горячие скалы, its patches and No-CD fixes are not distributed in
this repository. Rights belong to Eagle Dynamics, 1C and the respective
authors. The project only provides scripts for running an existing
installation on Linux.

## fs_cache

`scripts/fs_cache.c` is original code for this project, licensed under
GPL-3.0-or-later. The prebuilt `scripts/fs_cache.so` is built from the same
source.

LOCK ON: FLAMING CLIFFS 1.1 ON LINUX
===================================

This directory is a Linux/Wine adaptation of a prepared Lock On: Горячие
скалы 1.1 installation.  The game, the 1.12b patch and the No-CD are not
part of this project.

Launch:
  * the "Lock On: Горячие скалы" desktop entry, or
  * <installation>/run.sh

Runtime:
  * Wine 9.21 staging (Kron4ek, wow64) in lib/wine
  * DXVK 2.7.1 in lib/dxvk
  * Windows XP Wine prefix in prefix/
  * frame limit: 2x monitor refresh rate (run.sh, d3d9.maxFrameRate)
  * file-operation cache: lib/fs_cache.so
  * widescreen: aspect set in Config/Graphics.cfg on every start, Hor+ FOV

Useful variables:
  LOCKON_RESOLUTION=1600x900
  LOCKON_ASPECT=auto
  LOCKON_FOV=hor+
  LOCKON_FPS=60
  LOCKON_VSYNC=1
  LOCKON_VIRTUAL_DESKTOP=1
  LOCKON_NO_FSCACHE=1

Troubleshooting:
  <installation>/run.sh from a terminal
  https://github.com/ikhlasulov/lockon-flaming-cliffs-linux/blob/main/docs/TROUBLESHOOTING.md

На русском:
  Запуск — ярлык «Lock On: Горячие скалы» или <каталог установки>/run.sh.
  Игра, патч 1.12b и No-CD должны быть подготовлены отдельно; установщик
  настраивает только окружение Wine и Linux-исправления.
  Если что-то не работает, запустите run.sh из терминала и смотрите
  docs/TROUBLESHOOTING.md.

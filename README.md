<p align="center">
  <img src="assets/logo.png" alt="Lock On: Горячие скалы" width="160"/>
</p>

<h1 align="center">Lock On: Горячие скалы</h1>

<p align="center">
  Lock On: Flaming Cliffs 1.1 (1C) + патч 1.12b + No-CD — запуск на Linux<br>
  самодостаточная установка: игра + Wine 9.21 (Kron4ek) + DXVK.
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="License: GPL v3"/></a>
  <a href="https://www.winehq.org/"><img src="https://img.shields.io/badge/Wine-9.21-8B1A1A?logo=wine" alt="Wine 9.21"/></a>
  <a href="https://github.com/doitsujin/dxvk"><img src="https://img.shields.io/badge/DXVK-2.7.1-1f425f" alt="DXVK 2.7.1"/></a>
  <a href="https://www.linux.org/"><img src="https://img.shields.io/badge/Platform-Linux-FCC624?logo=linux&amp;logoColor=black" alt="Linux"/></a>
</p>

## Обзор

Этот репозиторий — **готовый установщик** для авиасимулятора **Lock On: Горячие
скалы 1.1** (издание 1C) с патчем **1.12b** и No-CD фиксом. Он разворачивает
самодостаточную папку с игрой, собственной сборкой Wine и ярлыком запуска.

Игра 2005 года на современном Linux требует нескольких неочевидных правок.
Все они автоматизированы и объяснены ниже.

> **Игра не входит в репозиторий.** Скрипт лишь распаковывает ваши собственные
> файлы (CD 1, CD 2, патч, No-CD) в нужную структуру. У вас должна быть
> лицензионная копия игры.

<p align="center">
  <img src="assets/disc.jpg" alt="Диск Lock On: Горячие скалы" width="520"/>
</p>

## Установка

### Требования

- Linux x86_64 (проверено на AlmaLinux 10, KDE Plasma / Wayland);
- `curl`, `tar`, `python3`, `cabextract`;
- видеодрайвер с Vulkan (RADV, NVIDIA, Intel);
- ~4 ГБ свободного места (игра 2.1 ГБ + Wine + префикс).

```bash
# Fedora / AlmaLinux
sudo dnf install -y curl tar python3 cabextract

# Debian / Ubuntu
sudo apt install -y curl tar python3 cabextract
```

### Один клик

```bash
git clone https://github.com/ikhlasulov/lockon-flaming-cliffs-linux.git
cd lockon-flaming-cliffs-linux
./install.sh --src /путь/к/файлам/игры
```

Можно не указывать `--src` — установщик спросит путь. Перед установкой он
**проверяет исходники** и печатает, что нашёл; проверить без установки:

```bash
./install.sh --src /путь/к/файлам/игры --dry-run
```

`--src` — папка, внутри которой (рекурсивно) лежат:

```text
lo1.dat            (CD 1)
lo2.dat            (CD 1)
lo3.dat            (CD 2)
LO_Flaming_Cliffs_Patch_1.12b_*.exe   (патч 1.12b)
No-CD/...          (каталог с LOCKON.EXE и WORLD.DLL)
```

Если у вас только образы `CD 1.mdf` / `CD 2.mdf`, сначала распакуйте их
(`7z x "CD 1.mdf"` или `mdf2iso` + монтирование) — установщику нужны
именно `lo1.dat`, `lo2.dat`, `lo3.dat`.

По умолчанию игра ставится в `~/Games/LockOn`. Другой путь:

```bash
./install.sh --src /путь/к/игре --dest ~/Games/МойLockOn
```

В результате:

```text
~/Games/LockOn/
├── lib/wine/          Wine 9.21 staging (Kron4ek, wow64)
├── lib/dxvk/          DXVK 2.7.1
├── prefix/            Wine-префикс (Windows XP)
│   └── drive_c/Games/LockOn/   ← сама игра
├── run.sh             запуск
└── icon.png
```

И ярлык **«Lock On: Горячие скалы»** в меню приложений плюс команда
`~/.local/bin/lockon-flaming-cliffs`.

### Разрешение

По умолчанию берётся **нативное разрешение** первого подключённого выхода
(из `/sys/class/drm/*/modes`) и подставляется и в игру, и в виртуальный
десктоп Wine. Переопределить можно переменной:

```bash
LOCKON_RESOLUTION=1600x900 ~/Games/LockOn/run.sh
```

### Удаление

```bash
./uninstall.sh              # только ярлыки
./uninstall.sh ~/Games/LockOn --purge   # вместе с игрой
```

## Почему это работает

Коротко — что пришлось починить, чтобы игра 2005 года запускалась на
современном Linux (всё делает `install.sh`):

| Проблема | Решение |
|---|---|
| Установщик 1C не запускается, требует «второй диск» | `lo1/lo2/lo3.dat` — обычные ZIP; распаковка без установщика, поверх патч и No-CD |
| Падение при загрузке миссии (`msxml3` не разбирает XML) | регистрация родного `MSXML.DLL` из комплекта игры вместо Wine-овского `msxml3` |
| Чёрный экран при взгляде на солнце, битые эффекты | нативный `d3dxof.dll` из DirectX 9 (Wine-овский парсер .X ломается) |
| Пропадающие текстуры земли, `Bazar\World` | регистр обрабатывает Wine + `fs_cache`; симлинки не нужны и удаляются установщиком |
| «??» вместо русского текста | локаль `ru_RU.UTF-8` + кодовая страница 1251 |
| Клики «мимо» кнопок в полноэкранном режиме | запуск напрямую, без виртуального десктопа; при проблемах — `LOCKON_VIRTUAL_DESKTOP=1` (тогда игра и десктоп одного разрешения) |
| Фризы и артефакты | проверенная связка Wine 9.21 (Kron4ek) + DXVK; vsync по желанию (`LOCKON_VSYNC=1`) |
| Долгая прогрузка миссии, фризы при движении камеры | LD_PRELOAD-кэш файловых операций (`scripts/fs_cache.c`): кэш каталогов, VFAT 8.3-имён, индекс путей и пропуск заведомо отсутствующих статических ассетов |
| В меню 500–600 FPS, GPU на 100% | лимит FPS `2×` герцовки через `d3d9.maxFrameRate`; vsync отключается автоматически, `LOCKON_FPS`/`LOCKON_VSYNC` для ручной настройки |
| Рывки при первом взгляде на новые участки карты | известное ограничение DXVK/D3D8; диагностический обход — `LOCKON_D3D8=wined3d` (плавнее загрузка, но ниже FPS) |

Подробный разбор каждой проблемы (симптом → причина → решение → проверка) —
в [docs/PROBLEMS.md](docs/PROBLEMS.md).

## Известные ограничения

- В раздаче отсутствует часть необязательных текстур и эффектов
  (`samara-*.bmp`, `Ground1.x`, `smokeBigRocket.cfg` и т.п.) — движок
  переходит на альтернативы, на игру это не влияет.
- Игра не проверялась в мультиплеере.
- Остаётся один известный рывок: первый взгляд на ещё не посещённый
  участок карты подгружает ассеты синхронно. Кэш каталогов и 8.3-имён
  снимает большую часть файловых операций, но оставшееся время уходит в
  обработку каталогов внутри Wine, wineserver и on-demand загрузку
  моделей/текстур самим движком. Подробности и замеры —
  [docs/PERFORMANCE.md](docs/PERFORMANCE.md). `LOCKON_D3D8=wined3d`
  смягчает рывок, но общий FPS ниже; по умолчанию используется DXVK.
- `Config/graphics.cfg` редактируется только с переводами строк CRLF:
  иначе игра пишет `ParseConfig: Can't load Config\Graphics.cfg` и падает.

## Структура проекта

```text
install.sh                 установщик «в один клик»
run.sh                     запуск (копируется в каталог установки)
uninstall.sh               удаление ярлыков / установки
scripts/extract_game.py    распаковка lo1/lo2/lo3 + патч + No-CD, DeleteObsoleteFiles
scripts/fix_case.py        удаление старых симлинков регистра (--create — вернуть)
scripts/fix_graphics.py    разрешение в graphics.cfg с сохранением CRLF
scripts/make_shortcut.sh   ярлык в меню и ~/.local/bin
scripts/case-links.txt     список старых симлинков (только для очистки)
scripts/fs_cache.c         LD_PRELOAD-кэш каталогов/метаданных (исходник)
scripts/fs_cache.so        готовый кэш для x86_64 (собирается из fs_cache.c)
scripts/build_fs_cache.sh  сборка fs_cache.so, если есть компилятор
assets/logo.png            логотип проекта
assets/disc.jpg            обложка диска
docs/README-LINUX.txt      памятка, копируется в папку игры
docs/PROBLEMS.md           подробный разбор всех проблем и решений
docs/PERFORMANCE.md        замеры fs_cache, профиль загрузки и известные ограничения
docs/TROUBLESHOOTING.md    если что-то пошло не так
```

## Благодарности

- **Wine 9.21** — [Kron4ek/Wine-Builds](https://github.com/Kron4ek/Wine-Builds);
- **DXVK** — [doitsujin/dxvk](https://github.com/doitsujin/dxvk);
- **winetricks** — [Winetricks](https://github.com/Winetricks/winetricks);
- игра — Eagle Dynamics / 1C, патч 1.12b и No-CD — соответствующим авторам.

Репозиторий не содержит файлов игры, Wine, DXVK и компонентов Microsoft:
всё скачивается или распаковывается из ваших собственных файлов.

> Проект не связан с Eagle Dynamics, 1C, Ubisoft, Kron4ek и DXVK.

## Лицензия

Copyright (C) 2026 Ikhlasulov.

Скрипты и документация распространяются по **GNU General Public License,
версия 3 или новее**. Полный текст — в файле [LICENSE](LICENSE).

## Автор

**Ikhlasulov** — [github.com/ikhlasulov](https://github.com/ikhlasulov)

<p align="center">
  <img src="assets/logo.png" alt="Lock On: Горячие скалы" width="160"/>
</p>

<h1 align="center">Lock On: Горячие скалы на Linux</h1>

<p align="center">
  Воспроизводимое окружение Wine 9.21 + DXVK для<br>
  <strong>Lock On: Горячие скалы 1.1</strong> (1С, 2005).
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="License: GPL v3"/></a>
  <a href="https://www.winehq.org/"><img src="https://img.shields.io/badge/Wine-9.21-8B1A1A?logo=wine" alt="Wine 9.21"/></a>
  <a href="https://github.com/doitsujin/dxvk"><img src="https://img.shields.io/badge/DXVK-2.7.1-1f425f" alt="DXVK 2.7.1"/></a>
  <a href="https://www.linux.org/"><img src="https://img.shields.io/badge/Platform-Linux-FCC624?logo=linux&amp;logoColor=black" alt="Linux"/></a>
</p>

<p align="center">
  <a href="README.md">English</a> · <a href="README.ru.md">Русский</a>
</p>

## Обзор

Этот проект — **Linux-адаптер**, а не установщик игры. Он берёт уже
подготовленный каталог Lock On: Горячие скалы и создаёт вокруг него
самодостаточное окружение Wine: отдельную сборку Wine, DXVK, необходимые
нативные компоненты Windows, правильную локаль и разрешение, кэш файловых
операций и ярлык в меню.

Сама игра в репозиторий не входит. Нужен каталог, в котором уже лежат
Lock On: Горячие скалы 1.1 (1С), официальный патч **1.12b** и рабочий
**No-CD**. Подготовка этого каталога — разовый ручной шаг; установщик
намеренно не распаковывает диски, не запускает установщик 1С, не накатывает
патч и не копирует No-CD.

## Файлы игры

В репозитории нет ни файлов игры, ни патчей, ни No-CD.

Подготовленный каталог выглядит так:

```text
LockOn/
├── LOCKON.EXE
├── Bazar/
├── Config/
│   └── Graphics.cfg
├── 1.12_readme.rtf      # маркер официального патча 1.12b
└── ...
```

Чтобы подготовить каталог, установите игру один раз в Windows или под Wine,
накатите официальный патч 1.12b и скопируйте No-CD, соответствующий этому
патчу. Установщик только читает этот каталог и не изменяет источник.

Проверенная конфигурация — русское 2-CD издание от 1С с патчем 1.12b.
Проверяется только эта раскладка; другие издания установщик не распознаёт.

Игра не продаётся. Оригинальные образы дисков сохраняются сообществами;
этот репозиторий их не хранит и не ссылается на них. Используйте файлы,
которые считаете допустимыми в вашей юрисдикции.

## Требования

- Linux x86_64 с видеодрайвером, поддерживающим Vulkan (RADV, NVIDIA, Intel).
- `curl`, `tar`, `python3` и `cabextract`.
- Около 4 ГБ свободного места (игра, Wine, префикс).
- Локаль `ru_RU.UTF-8` для русского текста. Если её нет, лаунчер
  предупредит и перейдёт на резервную локаль.

```bash
# Fedora / AlmaLinux
sudo dnf install -y curl tar python3 cabextract glibc-langpack-ru

# Debian / Ubuntu
sudo apt install -y curl tar python3 cabextract locales

# Arch
sudo pacman -S --needed curl tar python cabextract
```

Проверено на AlmaLinux 10, KDE Plasma / Wayland, GPU AMD RADV.

## Установка

```bash
git clone https://github.com/ikhlasulov/lockon-flaming-cliffs-linux.git
cd lockon-flaming-cliffs-linux
./install.sh --game /путь/к/подготовленному/LockOn
```

Если не указать `--game`, установщик спросит путь. Каталог установки по
умолчанию — `~/Games/LockOn`.

```bash
# Проверить каталог и показать план, ничего не меняя
./install.sh --game /путь/к/LockOn --dry-run

# Другой каталог установки
./install.sh --game /путь/к/LockOn --dest ~/Games/LockOn

# Заменить уже скопированную игру
./install.sh --game /путь/к/LockOn --force

# Не создавать ярлык в меню
./install.sh --game /путь/к/LockOn --no-shortcut
```

Установщик проверяет, что в каталоге есть `LOCKON.EXE`, `Bazar/` и
`Config/Graphics.cfg` (или его вариант в нижнем регистре). Если маркер
`1.12_readme.rtf` отсутствует, он предупреждает, что официальный патч
1.12b не обнаружен.

### Что делает установщик

1. Скачивает закреплённые сборки Wine 9.21 staging (Kron4ek, wow64) и
   DXVK 2.7.1, проверяя их SHA-256.
2. Создаёт Wine-префикс Windows XP и устанавливает в него DXVK.
3. Копирует подготовленный каталог игры в префикс.
4. Ставит нативный MSVC6-рантайм и `d3dxof.dll` из DirectX 9 через
   закреплённую версию winetricks.
5. Регистрирует родные `MSXML.DLL` и `MOM.dll` игры.
6. Выставляет нативное разрешение и лимит FPS DXVK.
7. Собирает `fs_cache.so` из исходника, если есть компилятор C, иначе
   использует готовую библиотеку.
8. Создаёт ярлык в меню и команду `~/.local/bin/lockon-flaming-cliffs`.

```text
~/Games/LockOn/
├── lib/wine/          Wine 9.21 staging (Kron4ek, wow64)
├── lib/dxvk/          DXVK 2.7.1
├── prefix/            Wine-префикс (Windows XP)
│   └── drive_c/Games/LockOn/   игра
├── run.sh             запуск
└── icon.png
```

## Запуск

Запускайте **Lock On: Горячие скалы** из меню приложений, командой
`~/.local/bin/lockon-flaming-cliffs` или напрямую:

```bash
~/Games/LockOn/run.sh
```

### Настройки

| Переменная | По умолчанию | Значение |
|---|---|---|
| `LOCKON_RESOLUTION` | нативный режим | `1600x900`, `1920x1080`, … |
| `LOCKON_ASPECT` | `auto` | аспект; `auto` вычисляет его из разрешения |
| `LOCKON_FOV` | `hor+` | компенсация FOV для широкоформата; `off` — штатные углы 4:3 |
| `LOCKON_FPS` | `2 × герцовки` | лимит FPS; `0` — без лимита |
| `LOCKON_VSYNC` | автоматически | `1` или `0` |
| `LOCKON_VIRTUAL_DESKTOP` | выключен | `1` включает виртуальный десктоп Wine |
| `LOCKON_D3D8` | `dxvk` | `wined3d` — встроенный Direct3D 8 Wine |
| `LOCKON_NO_FSCACHE` | выключен | `1` отключает кэш файловых операций |
| `LOCKON_LOCALE` | `ru_RU.UTF-8` | локаль лаунчера |
| `LOCKON_FSCACHE_DEBUG` | выключен | `1` печатает статистику кэша при выходе |

Пример:

```bash
LOCKON_RESOLUTION=1600x900 LOCKON_FPS=60 ~/Games/LockOn/run.sh
```

Lock On поддерживает широкоформат штатно — через поле `aspect` в
`Config/Graphics.cfg`. Лаунчер выставляет его для `DisplayMode`, `Interface`
и `Simulation` при каждом запуске и по умолчанию включает Hor+: горизонтальный
угол обзора расширяется, вертикальный сохраняется. `LOCKON_FOV=off` оставляет
штатные углы 4:3, `LOCKON_ASPECT` задаёт аспект вручную для нестандартного
монитора. Блок `AVI` остаётся 4:3 — для записи видео.

## Что исправляет проект

| Проблема | Решение |
|---|---|
| Падение при загрузке миссии в `msxml3` | регистрация родного `MSXML.DLL` игры |
| Чёрный экран при взгляде на солнце, битые эффекты | нативный `d3dxof.dll` из DirectX 9 |
| Пропадающие текстуры земли, медленный поиск файлов | обработка регистра Wine и слой `fs_cache` |
| «??» вместо русского текста | русская локаль и кодовая страница 1251 |
| Клики мимо кнопок в полноэкранном режиме | нативное разрешение, без виртуального десктопа |
| Растянутый 3D-вид на 16:9/16:10 | корректный `aspect` для `Simulation`/`Interface` и Hor+ FOV |
| 500+ FPS в меню, GPU на 100% | лимит DXVK в 2× герцовки монитора |
| Ошибки исключений MSVC6 | нативный рантайм MSVC6 через winetricks |

Подробный разбор «симптом → причина → решение → проверка» —
в [docs/TECHNICAL.md](docs/TECHNICAL.md). Замеры производительности —
в [docs/PERFORMANCE.md](docs/PERFORMANCE.md).

## Если что-то пошло не так

Начните с [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md). Если игра не
запускается, запустите лаунчер из терминала и приложите вывод к отчёту об
ошибке.

## Удаление

```bash
./uninstall.sh                          # убрать ярлык и команду
./uninstall.sh --purge                  # ещё и удалить ~/Games/LockOn
./uninstall.sh --dest ~/Games/LockOn --purge --yes
```

## Структура проекта

```text
install.sh                 установщик окружения Wine
run.sh                     запуск игры
uninstall.sh               удаление ярлыка и установки
scripts/fix_graphics.py    правка разрешения/аспекта/Hor+ с сохранением CRLF
scripts/fs_cache.c         LD_PRELOAD-кэш файловых операций (исходник)
scripts/fs_cache.so        готовый fallback для x86_64
scripts/build_fs_cache.sh  сборка fs_cache.so
scripts/make_shortcut.sh   ярлык и команда ~/.local/bin
docs/TECHNICAL.md          подробный разбор Linux-исправлений
docs/PERFORMANCE.md        замеры fs_cache и ограничения
docs/TROUBLESHOOTING.md    решение типовых проблем
docs/GAME-FILES.md         подготовленный каталог игры и правовые заметки
docs/README-LINUX.txt      короткая памятка, копируется в каталог игры
assets/logo.png            логотип проекта
tests/                     тесты валидации и лаунчера
mods/widescreen/           самостоятельный патч широкоформата и памятка
```

## Благодарности

- **Wine 9.21** — [Kron4ek/Wine-Builds](https://github.com/Kron4ek/Wine-Builds);
- **DXVK** — [doitsujin/dxvk](https://github.com/doitsujin/dxvk);
- **winetricks** — [Winetricks](https://github.com/Winetricks/winetricks);
- **Lock On: Горячие скалы** — Eagle Dynamics и 1С. Игра, её патчи и
  No-CD здесь не распространяются.

Установщик скачивает Wine, DXVK и winetricks из официальных релизов.
Компоненты Microsoft устанавливаются в локальный Wine-префикс через
winetricks.

> Это независимый проект. Он не связан с Eagle Dynamics, 1С или Ubisoft и
> не поддерживается ими.

## Лицензия

Copyright (C) 2026 Ikhlasulov.

Скрипты и документация распространяются по **GNU General Public License,
версия 3 или новее**. Полный текст — в [LICENSE](LICENSE). Сторонние
компоненты описаны в [THIRD_PARTY.md](THIRD_PARTY.md).

## Автор

**Ikhlasulov** — [github.com/ikhlasulov](https://github.com/ikhlasulov)

Предложения и отчёты об ошибках приветствуются; см.
[CONTRIBUTING.md](CONTRIBUTING.md).

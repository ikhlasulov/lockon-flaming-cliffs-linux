# Widescreen mod для Lock On: Горячие скалы 1.1 (1.12b)

Игра рассчитана на 4:3. Движок умеет широкоформат, но аспект задаётся
вручную в `Config/Graphics.cfg` отдельно для трёх блоков:

```text
DisplayMode   aspect
  Interface   aspect
  Simulation  aspect
  AVI         aspect
```

Блок `Simulation` отвечает за 3D-вид. Если там остаётся `1.3333`, картинка
на 16:9/16:10 растягивается по горизонтали, даже если разрешение уже
широкоформатное.

Мод выставляет правильный аспект во всех трёх блоках, не трогает `AVI`
(запись видео остаётся 4:3) и при желании включает Hor+ — расширение
горизонтального угла обзора с сохранением вертикального.

## Быстрый запуск

Из каталога `lockon-flaming-cliffs`:

```bash
mods/widescreen/apply.sh /path/to/LockOn --resolution 1920x1080
```

Для текущей Wine-установки:

```bash
mods/widescreen/apply.sh ~/Games/LockOn/prefix/drive_c/Games/LockOn --resolution 1920x1080
```

Если `--resolution` не указан, берётся текущее разрешение из конфига.
Аспект по умолчанию считается как `ширина / высота`.

Ручной запуск редактора:

```bash
python3 scripts/fix_graphics.py --game /path/to/LockOn \
    --resolution 1920x1080 --fov hor+
```

## Параметры

| Параметр | Значение |
|---|---|
| `--resolution WxH` | разрешение, например `1920x1080`, `1920x1200`, `3440x1440` |
| `--aspect auto` | вычислить аспект из разрешения (по умолчанию) |
| `--aspect 2.3889` | задать аспект вручную |
| `--fov hor+` | включить Hor+ (по умолчанию с `--game`) |
| `--fov off` | не трогать углы обзора; если мод уже применялся — вернуть 4:3 |
| `--fov-reapply` | считать текущие `SnapViews` исходными 4:3 и пересчитать |
| `--restore` | вернуть все файлы из `*.widescreen-orig` |

## Что изменяется

- `Config/Graphics.cfg` и, если есть, `Config/graphics.cfg`:
  - `DisplayMode`, `Interface`, `Simulation`: `resolution` и `aspect`;
  - `AVI` не изменяется.
  - Оба файла обрабатываются независимо, чтобы старый дубль с другим
    регистром не перекрыл настройки движка.
- `Config/View/SnapViews.lua`, `Config/View/SnapViewsDefault.lua`:
  - все `viewAngle` умножаются на `new_aspect / old_aspect`.
- `Config/View/View.lua`:
  - `ExternalViewAngleDefault`;
  - максимум `CameraViewAngleLimits` поднимается, если широкие виды
    упираются в старый предел 120°.
- `Config/View/.widescreen.json` — состояние мода, чтобы повторный запуск
  не масштабировал углы дважды.

Перед первым изменением каждого файла создаётся резервная копия
`<имя>.widescreen-orig`. Откат:

```bash
python3 scripts/fix_graphics.py --game /path/to/LockOn --restore
```

## Ручная правка

Если не хочется запускать скрипт, достаточно в `Config/Graphics.cfg`
выставить аспект в трёх блоках:

```text
DisplayMode
{
    resolution = {1920, 1080};
    aspect = 1.777777778;
    Interface
    {
        resolution = {1920, 1080};
        aspect = 1.777777778;
    }
    Simulation
    {
        resolution = {1920, 1080};
        aspect = 1.777777778;
    }
    AVI
    {
        resolution = {640, 480};
        fullscreen = false;
        aspect = 1.3333;
    }
}
```

Файл должен остаться с CRLF. Для Hor+ без скрипта умножьте все
`viewAngle` в `Config/View/SnapViews.lua` и `SnapViewsDefault.lua` на
`1.777778 / 1.333333 = 1.3333`, а `ExternalViewAngleDefault` — с 60
на 80.

## Совместимость

- Тестировалось на 1920×1200 (16:10) с Wine 9.21 + DXVK 2.7.1.
- `Interface.aspect` меняет раскладку меню; если конкретный экран меню
  всё равно выглядит растянутым, это ограничение ресурсов интерфейса,
  а не 3D-вида.
- После выхода игра может перезаписать `Graphics.cfg`, но аспект
  сохраняет. Лаунчер проекта применяет мод при каждом старте.

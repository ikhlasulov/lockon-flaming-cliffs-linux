# Если что-то пошло не так

## Игра не запускается / падает сразу

1. Запустите `run.sh` из терминала и посмотрите вывод:
   ```bash
   ~/Games/LockOn/run.sh
   ```
2. Проверьте, что каталог игры на месте:
   ```bash
   ls ~/Games/LockOn/prefix/drive_c/Games/LockOn/LOCKON.EXE
   ```
3. Убедитесь, что нет процессов от прошлого запуска:
   ```bash
   pkill -f 'lib/wine/bin/wine' || true
   ```

## Чёрный экран при взгляде на солнце/блики, битые эффекты

Не установился нативный `d3dxof` из DirectX 9. Поставьте вручную:
```bash
export WINEPREFIX=~/Games/LockOn/prefix
PATH=~/Games/LockOn/lib/wine/bin:$PATH \
  ~/Games/LockOn/lib/winetricks -q d3dxof
```

## Падение при загрузке миссии, в логе `no class object {2933bf90-...}`

Потерялась регистрация MSXML (Wine мог обновить префикс). Повторите:
```bash
export WINEPREFIX=~/Games/LockOn/prefix
cd ~/Games/LockOn/prefix/drive_c/Games/LockOn
~/Games/LockOn/lib/wine/bin/wine regsvr32 /s MSXML.DLL
~/Games/LockOn/lib/wine/bin/wine reg add \
  'HKLM\Software\Classes\CLSID\{2933BF90-7B36-11D2-B20E-00C04F983E60}\InprocServer32' \
  /ve /d 'C:\Games\LockOn\MSXML.DLL' /f
```

## Русский текст показывается как «??»

Запускайте только через `run.sh` (он выставляет `LANG=ru_RU.UTF-8`), либо
экспортируйте локаль вручную:
```bash
export LANG=ru_RU.UTF-8 LC_ALL=ru_RU.UTF-8
```

## Клики не попадают по кнопкам

По умолчанию игра запускается без виртуального десктопа Wine. Если клики
уезжают, включите его:

```bash
LOCKON_VIRTUAL_DESKTOP=1 ~/Games/LockOn/run.sh
```

`run.sh` выравнивает разрешение игры и десктопа автоматически при каждом
запуске; если правили вручную — приведите к одному значению.
`graphics.cfg` обязательно должен быть с переводами строк CRLF — иначе игра
пишет `ParseConfig: Can't load Config\Graphics.cfg` и падает.

## Земля/модели пропадают, «not found» в логе

Симлинки регистра больше не используются — их заменяет `fs_cache`.
Проверьте, что он подключён:

```bash
ls -l ~/Games/LockOn/lib/fs_cache.so
grep -n fs_cache ~/Games/LockOn/run.sh
```

Если кэш отключён (`LOCKON_NO_FSCACHE=1`), Wine всё равно найдёт файлы без
учёта регистра, но медленнее. Старые симлинки можно удалить командой:

```bash
python3 scripts/fix_case.py \
  --game ~/Games/LockOn/prefix/drive_c/Games/LockOn \
  --links scripts/case-links.txt
```

## Снова появились фризы и артефакты

Проверьте, что игра запущена именно через `run.sh` (Wine из `lib/wine`),
а не системным Wine или другой сборкой: связка проверена на Wine 9.21,
более новые версии Wine могут давать артефакты.

## Долгая прогрузка, фризы при движении камеры

Проверьте, что `run.sh` подключает кэш файловых операций:

```bash
ls -l ~/Games/LockOn/lib/fs_cache.so
grep -n fs_cache ~/Games/LockOn/run.sh
```

В логе запуска (если добавить `LOCKON_FSCACHE_DEBUG=1`) при выходе должно
появляться `fs_cache: stat hit=...`. Если `fs_cache.so` нет — скопируйте
`scripts/fs_cache.so` из репозитория в `~/Games/LockOn/lib/` или соберите
`scripts/build_fs_cache.sh`. Для диагностики кэш можно отключить:

```bash
LOCKON_NO_FSCACHE=1 ~/Games/LockOn/run.sh
```

## В меню 500+ FPS, GPU на 100%

`run.sh` ограничивает FPS через `d3d9.maxFrameRate` (по умолчанию 2×
герцовки монитора; `DXVK_FRAME_RATE` для этого D3D8-пути не работает).
Проверьте в логе DXVK строку `d3d9.maxFrameRate = ...`.

Задать вручную:

```bash
LOCKON_FPS=60 LOCKON_VSYNC=1 ~/Games/LockOn/run.sh   # 60 с vsync
LOCKON_FPS=120 ~/Games/LockOn/run.sh                 # 120 без vsync
LOCKON_FPS=0  ~/Games/LockOn/run.sh                  # без лимита
```

`dxvk.conf` при этом должен содержать только:

```ini
dxvk.tearFree = True
dxvk.numCompilerThreads = 4
```

## Хочу другое разрешение

```bash
LOCKON_RESOLUTION=1600x900 ~/Games/LockOn/run.sh
```

`run.sh` сам поправит `Config/graphics.cfg` (с сохранением CRLF) и размер
виртуального десктопа.

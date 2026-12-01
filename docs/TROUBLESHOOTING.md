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

Разрешение игры в `Config/graphics.cfg` не совпадает с виртуальным
десктопом в `run.sh`. `run.sh` выравнивает их автоматически при каждом
запуске; если правили вручную — приведите к одному значению.
`graphics.cfg` обязательно должен быть с переводами строк CRLF — иначе игра
пишет `ParseConfig: Can't load Config\Graphics.cfg` и падает.

## Земля/модели пропадают, «not found» в логе

Не созданы симлинки регистра. Повторите:
```bash
python3 scripts/fix_case.py \
  --game ~/Games/LockOn/prefix/drive_c/Games/LockOn \
  --links scripts/case-links.txt
```

## Снова появились фризы и артефакты

Проверьте, что игра запущена именно через `run.sh` (Wine из `lib/wine`),
а не системным Wine или другой сборкой: связка проверена на Wine 9.21,
более новые версии Wine могут давать артефакты.

## Хочу другое разрешение

```bash
LOCKON_RESOLUTION=1600x900 ~/Games/LockOn/run.sh
```

`run.sh` сам поправит `Config/graphics.cfg` (с сохранением CRLF) и размер
виртуального десктопа.

# Если что-то пошло не так

## Игра не запускается / падает сразу

1. Запустите `run.sh` из терминала и посмотрите вывод:
   ```bash
   ~/Games/LockOn/run.sh
   ```
2. Проверьте, что установлен каталог игры:
   ```bash
   ls ~/Games/LockOn/prefix/drive_c/Games/LockOn/LOCKON.EXE
   ```
3. Убедитесь, что нет процессов от прошлого запуска:
   ```bash
   pkill -f 'wine-9.21' || true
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
десктопом в `run.sh`. Приведите их к одному значению (например, 1024×768).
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

Проверьте, что игра запущена именно `run.sh` (Wine 9.21 из `lib/wine`), а не
через PortProton или системный Wine. На Wine 11 симптомы возвращаются.

## Хочу другое разрешение

1. `scripts/fix_graphics.py` или вручную в `Config/graphics.cfg` (CRLF!)
2. в `run.sh` поправьте `/desktop=lockon,ШИРИНАxВЫСОТА`
3. удалите `dxvk`-кэш не нужно — он переживёт смену разрешения.

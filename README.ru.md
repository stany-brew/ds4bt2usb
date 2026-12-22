# ds4bt2usb (`winmm.dll` / `version.dll` / `dinput8.dll` / `dsound.dll` / `winhttp.dll` / `xinput1_*.dll`)

Набор лёгких drop-in прокси-библиотек для Windows x64, которые заставляют игры с поддержкой **проводного DualShock 4 (USB)** видеть его по **Bluetooth** как настоящий проводной геймпад — без DS4Windows, ViGEmBus и Steam Input.

*[English documentation](README.md)*

Проверено на **Sifu** (`libScePad.dll` + `winmm.dll`): лайтбар, стики, кнопки, вибрация и калибровка работают напрямую по Bluetooth.

## Что делает внутри
1. Прозрачно проксирует все экспорты оригинальной системной DLL из `C:\Windows\System32\` (по именам и точным ординалам, включая `NONAME`-ординалы `xinput1_3.dll` / `xinput1_4.dll`).
2. Ставит IAT-хуки на `HID.DLL`, `SETUPAPI.dll` и `CreateFile` / `ReadFile` / `WriteFile` / `GetOverlappedResult(Ex)` / `CancelIo(Ex)` / `CloseHandle` / `GetProcAddress` / `LoadLibrary*` (включая отложенно загружаемые модули через `LdrRegisterDllNotification`, например `libScePad.dll`).
3. При обнаружении DualShock 4 по Bluetooth (`VID 0x054C`, `PID 0x05C4`/`0x09CC`, путь `HID\{00001124-...}_VID&0002054C_PID&09CC`):
   - Маскирует BT-путь и `SPDRP_ENUMERATOR_NAME` под USB (с сохранением длины строки и обратным маппингом в `CreateFileA/W`).
   - Подменяет `VersionNumber=0x0000` → `0x0100` (нужно для проверки `>= 0x17` в `libScePad.dll`).
   - Переводит геймпад в полный BT-режим `0x11` через `HidD_GetFeature(0x05)`.
   - Подменяет `HidP_GetCaps` на USB-размеры (`64 / 32 / 64`).
   - Скрывает BT-маркер в `HidP_GetValueCaps` (`0xFF04 / ReportID 0x06`) и перемапит `0xA3` в USB-сигнатуру (`0xFF80 / Usage 0x43`), чтобы `libScePad.dll` не отбрасывала пад.
   - Эмулирует USB-only `HidD_SetFeature(0x14, 17B)`.
   - Читает BT-отчёты `0x11`/`0x01` в фоновом потоке (буфер 547 байт) и отдаёт игре USB `0x01` (64 байта), поддерживает sync и overlapped `ReadFile`.
   - Переводит вибрацию/лайтбар USB `0x05` (32 байта) → BT `0x11` (78 байт с IEEE CRC-32 и префиксом `0xA2`).
   - Переводит `HidD_GetFeature`: `0x02` (калибровка IMU с перестановкой осей `+/−`) ↔ `0x05`, `0x12` (MAC) ↔ `0x09` (20 байт, с фоллбэком на `SerialNumberString`), а `0xA3` проксирует нативно с фоллбэком на `0x06`.

## Готовые библиотеки (`dist\`)
Выбери **одну** DLL, которую реально импортирует `.exe` нужной игры (и которой **нет** в папке игры рядом с `.exe` — чужие локальные DLL не перезаписывай!):

| Файл | Экспорты | Когда брать |
| :--- | :---: | :--- |
| `winmm.dll` | 180 | UE4/UE5 (включая Sifu), Unity, японские порты, игры с `libScePad.dll` |
| `version.dll` | 17 | Универсальный запасной вариант для многих PC-игр и лаунчеров |
| `dinput8.dll` | 6 | Многие игры на старых/средних движках (Capcom, FromSoft и др.) |
| `dsound.dll` | 12 | Игры, использующие DirectSound |
| `winhttp.dll` | 92 | Современные движки и игры, грузящие WinHTTP |
| `xinput1_3.dll` | 11 (с ординалами `@100–@103`) | Старые/UE3/UE4 игры (только если в папке игры нет своей `xinput1_3.dll`!) |
| `xinput1_4.dll` | 14 (с ординалами `@100–@109`) | Современные игры под Windows 10/11 |

## Установка в игру
1. Скопируй **одну** подходящую DLL из `dist\` + `dist\ds4bt2usb.ini` в папку с **настоящим игровым `.exe`** (для UE4/5 это обычно `...\<Game>\Binaries\Win64\`).
2. Запусти игру — лайтбар DualShock 4 должен мигнуть голубым (`30, 180, 255`), а потом перекраситься в цвет игры (если игра сама его задаёт).
3. Если что-то не пошло, открой `ds4bt2usb.log` рядом с `.exe` (когда `EnableLog=1`).

## Сборка
Требуется MinGW-w64 (WinLibs):
```powershell
winget install BrechtSanders.WinLibs.POSIX.UCRT
```
Запусти `build.bat` — пересоберёт все 7 DLL в `dist\`, скопирует актуальный `ds4bt2usb.ini` и прогонит `test_protocol.exe`. Для генерации новых прокси-заглушек есть `gen_proxies.ps1`.

## Важные оговорки
- **Не использовать в онлайн-играх с античитами** (EAC, BattlEye, Vanguard и т.п.) — подмена системных DLL там заблокируется или приведёт к бану.
- `ForcePid=1476` (`0x05C4`) в `ds4bt2usb.ini` помогает старым играм, которые знают только DS4 v1, но не DS4 v2 (`0x09CC`).
- Для игр, которые работают только через `XInput` (не умеют в проводной DS4 вообще), этот прокси не переводит DS4→Xbox — там нужен XInput-эмулятор или DS4Windows.
- Лицензия: [MIT License](LICENSE).

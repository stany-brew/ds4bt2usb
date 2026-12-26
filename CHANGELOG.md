# Changelog

*[По-русски](#по-русски)*

## Unreleased

### Added

- **Stick correction** for worn sticks: removes sudden spikes, trembling, and drift, with a deadzone. Works for the DualShock 4 and the DualSense over Bluetooth in every DLL, through HID, Raw Input, and the XInput bridge. Off by default (`StickFix=1` turns it on).
- **Stick test** in `ds4bt2usb-setup.exe`: records the sticks, picks the settings, and writes a report with charts. The settings can be saved for one game or for all of them.
- **DualShock 4 mode** (`DualSenseAsDualShock4=1`): a DualSense looks like a DualShock 4 to games that know only the older pad.
- Support for games that read the pad through Raw Input, such as Unity games with Rewired (Absolute Drift), in DualShock 4 mode.
- The log of the previous run is kept as `ds4bt2usb-prev.log`.

### Changed

- The **XInput bridge** works from every DLL, with every XInput version, and next to a game's own `xinput1_3.dll`. It hides the pad from the game's own input code, so presses do not arrive twice.
- `ds4bt2usb-setup.exe`: the bridge can be turned off again with the same button, which also brings the usual DLL back; the buttons are regrouped into two rows.

### Fixed

- Absolute Drift froze at start: our background read blocked every other request of the game on the same handle. The proxy now reads through a handle of its own.
- Crashes when a game opened and closed the pad from several threads at once.
- The initial lightbar color is set once per connection, not each time the game opens the pad.

### Known limits

- Stick correction on a cable works only through the XInput bridge.
- Checked in games: Absolute Drift with both pads (before Raw Input correction for the DualShock 4 was added; that part was checked with a live pad outside games).

---

## По-русски

### Ещё не выпущено

**Новое**

- **Коррекция стиков** для изношенных геймпадов: убирает рывки, дрожание и дрейф, есть мёртвая зона. Работает для DualShock 4 и DualSense по Bluetooth во всех DLL: через HID, Raw Input и XInput-мост. По умолчанию выключена (включается `StickFix=1`).
- **Тест стиков** в `ds4bt2usb-setup.exe`: записывает движения, подбирает настройки и рисует отчёт с графиками. Настройки можно сохранить для одной игры или для всех.
- **Режим DualShock 4** (`DualSenseAsDualShock4=1`): DualSense выглядит как DualShock 4 для игр, которые знают только старый геймпад.
- Поддержка игр, которые читают геймпад через Raw Input, например игр на Unity с Rewired (Absolute Drift), в режиме DualShock 4.
- Лог предыдущего запуска сохраняется в `ds4bt2usb-prev.log`.

**Изменилось**

- **XInput-мост** работает из любой DLL, с любой версией XInput и рядом с собственной `xinput1_3.dll` игры. Он прячет геймпад от собственного ввода игры, чтобы нажатия не приходили дважды.
- `ds4bt2usb-setup.exe`: мост выключается той же кнопкой, при этом возвращается обычная DLL; кнопки собраны в два ряда.

**Исправлено**

- Absolute Drift зависала при запуске: наше фоновое чтение задерживало все остальные запросы игры к тому же дескриптору. Теперь прокси читает через собственный.
- Падения, когда игра открывала и закрывала геймпад из нескольких потоков сразу.
- Начальный цвет лайтбара ставится один раз за подключение, а не при каждом открытии геймпада игрой.

**Ограничения**

- По кабелю коррекция стиков работает только через XInput-мост.
- В играх проверено: Absolute Drift с обоими геймпадами (до того, как коррекция через Raw Input появилась у DualShock 4; её проверили на живом геймпаде вне игр).

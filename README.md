# ds4bt2usb

**Drop-in Windows x64 proxy DLLs that let PC games with native wired DualShock 4 or DualSense (USB) support use the same controller over Bluetooth — with zero background apps, no virtual drivers, and no Steam Input.**

*[Русская документация](README.ru.md)* · *[Changelog](CHANGELOG.md)*

Tested live on **Sifu** (`libScePad.dll` + `winmm.dll`): lightbar, analog sticks, buttons, rumble, and IMU calibration work directly over Bluetooth as if the controller were plugged in via USB.

Tested live on **Transistor** (`xinput1_4.dll` + `XInputBridge=1`) with both DualShock 4 and DualSense over Bluetooth, a game with no working native DS4 support: see [XInput Bridge](#xinput-bridge-transistor-example).

Tested live on **Absolute Drift** (`winmm.dll` + `DualSenseAsDualShock4=1`) with both DualShock 4 and DualSense over Bluetooth, a Unity game that reads the pad through Rewired and Raw Input: see [DualShock 4 Mode](#dualshock-4-mode).

---

## Why This Exists

Many PC games support DualShock 4 natively (PlayStation glyphs, lightbar, rumble, touchpad, gyro), but **only over USB** — especially games bundling Sony's `libScePad.dll`, which explicitly rejects Bluetooth DualShock 4 controllers even though Windows sees them as HID gamepads.

Common workarounds require running background tools (DS4Windows + ViGEmBus, Steam Input, etc.). `ds4bt2usb` takes the drop-in route: place **one** proxy DLL and `ds4bt2usb.ini` next to the game's executable, and the game talks straight to your Bluetooth DS4 as if it were wired.

---

## How It Works

1. **Transparent DLL proxying** — Forwards every export (by name and exact ordinal, including `NONAME` ordinals on `xinput1_3.dll` / `xinput1_4.dll`) to the real system DLL in `C:\Windows\System32\`.
2. **IAT hooking (+ delay-loaded modules)** — Hooks `HID.DLL`, `SETUPAPI.dll`, and file I/O APIs (`CreateFileA/W`, `ReadFile`, `WriteFile`, `GetOverlappedResult(Ex)`, `CancelIo(Ex)`, `CloseHandle`, `GetProcAddress`, `LoadLibrary*`). Registers `LdrRegisterDllNotification` to automatically patch delay-loaded libraries such as `libScePad.dll`.
3. **DS4 Bluetooth → USB translation** (for `VID 0x054C`, `PID 0x05C4` / `0x09CC`, paths matching `BTHENUM` / `bthhid` / `00001124-...`):
   - **Path & enumerator spoofing**: Same-length rewrite of Bluetooth device paths (`vid&0002054c_pid&09cc` → `vid_054c&pid_09cc&usb`, `00001124-...` → `00000000-...`, `bthenum` → `usbenum`, `bthhid` → `usbhid`) with reverse mapping in `CreateFileA/W`, plus `SPDRP_ENUMERATOR_NAME` spoofing.
   - **BCD version fix**: Replaces `VersionNumber=0x0000` (reported by Windows BT stack) with `0x0100` to satisfy `libScePad.dll`'s `>= 0x17` check.
   - **Full report mode**: Calls `HidD_GetFeature(0x05)` on open to switch the DS4 from the reduced 10-byte `0x01` report into full 78-byte `0x11` Bluetooth mode (sticks, triggers, IMU, touchpad, battery).
   - **Descriptor & caps spoofing**:
     - `HidP_GetCaps` → USB sizes (`64 / 32 / 64`).
     - `HidP_GetValueCaps(HidP_Feature)` → hides the BT-only marker (`UsagePage 0xFF04 / ReportID 0x06 / Count 0x34 / Usage 0x27`) and remaps `0xA3` to its USB signature (`UsagePage 0xFF80 / Usage 0x43`) so `libScePad.dll` stays in USB mode instead of rejecting the pad.
     - Emulates USB-only `HidD_SetFeature(0x14, 17B)` cleanly.
   - **Input translation**: Background reader thread (547-byte buffer) converts BT `0x11` (78 B) and short BT `0x01` (10 B) → USB `0x01` (64 B), supporting both synchronous and overlapped `ReadFile`.
   - **Output translation**: Converts USB `0x05` (32 B rumble/lightbar/flash) → BT `0x11` (78 B, `hw_control=0xC0`, IEEE 802.3 CRC-32 with `0xA2` seed).
   - **Feature report translation**:
     - `0x02` (IMU calibration, 37 B) ← BT `0x05` (41 B) with gyro axis reordering (`[P+,Y+,R+,P−,Y−,R−]` → `[P+,P−,Y+,Y−,R+,R−]`).
     - `0x12` (MAC address, 16 B) ← BT `0x09` (20 B, with fallback parsing from `HidD_GetSerialNumberString`).
     - `0xA3` (firmware/build info, 49 B) ← native `0xA3` with fallback to BT `0x06` (53 B).

---

## Included Proxy DLLs

Choose **one** DLL that the target game imports (and that does **not** already exist in the game's folder — never overwrite a game's own local DLL).

| DLL | Exports | Typical Targets |
| :--- | :---: | :--- |
| `winmm.dll` | 180 | UE4/UE5 (incl. Sifu), Unity, Japanese ports, `libScePad.dll` games |
| `version.dll` | 17 | General-purpose fallback for many PC games and launchers |
| `dinput8.dll` | 6 | Older/mid-gen engines (Capcom, FromSoft, etc.) |
| `dsound.dll` | 12 | Games importing DirectSound |
| `winhttp.dll` | 92 | Modern engines and titles importing WinHTTP |
| `xinput1_3.dll` | 11 (incl. `@100–@103`) | UE3/UE4 and older titles (only if no local `xinput1_3.dll` exists) |
| `xinput1_4.dll` | 14 (incl. `@100–@109`) | Modern Windows 10/11 titles and SDL2 games (Transistor) |

---

## Automatic Installation (`ds4bt2usb-setup.exe`)

Unpack the whole archive into one folder and run `ds4bt2usb-setup.exe`. It finds installed Steam, Epic, and GOG games, works out which proxy DLL each one loads, and offers to copy it into the right folder. Nothing is installed until you agree.

1. Select a game in the list and press **Install**. If the game is not in the list, press **Add game...**: the program checks the file, suggests a DLL, and remembers the game for next time.
2. Press **Start game**: it starts the game and watches the log until pad input shows up.
3. If the DLL did not load, press **Another DLL**. If it loaded but the game does not see the pad, try the **[XInput bridge](#xinput-bridge-transistor-example)**. The same button turns the bridge off again and brings the usual DLL back.
4. If the game knows only the DualShock 4, press **DualShock 4 mode**: see [below](#dualshock-4-mode).
5. If the sticks are worn, press **Stick correction**: see [Stick Correction](#stick-correction).

**Remove** deletes our DLL, INI, and logs from the game folder.

The same works from the command line: `ds4bt2usb-setup scan`, `install "D:\Games\Sifu"`, `test Sifu`, `status`, `next Sifu`, `bridge Sifu`, `bridge Sifu off`, `ds4 Sifu`, `ds4 Sifu off`, `sticks test`, `uninstall Sifu`, `install-all` (every game with native PlayStation pad support). `help` prints the list.

How it decides: it reads the import tables of the game `.exe` and its DLLs, looks for `libScePad`, HID, and XInput use, and checks that our DLL exports everything the game needs. Nothing is executed during the scan. This is a good guess, not a guarantee, which is what **Start game** and **Another DLL** are for.

What it does not do:

- it never overwrites a DLL that belongs to the game or another mod;
- it skips games where it finds an anti-cheat (EAC, BattlEye, EA Javelin, and others) and has no switch to override that. VAC leaves no files, so it is recognized only for a list of popular games;
- it skips 32-bit games, since the DLLs are 64-bit only.

---

## Manual Installation

1. Grab **one** matching proxy DLL and `ds4bt2usb.ini` from `dist\` (or from a release archive).
2. Copy both files into the folder containing the **actual game binary** — for Unreal Engine games this is usually `<Game>\Binaries\Win64\`, not the root launcher folder.
3. Pair and connect your DualShock 4 or DualSense via Bluetooth, then launch the game.
4. With `SetInitialLed=1`, the lightbar flashes cyan (`30, 180, 255`) when the proxy attaches to the controller, then switches to whatever color the game sets.
5. Check `ds4bt2usb.log` next to the `.exe` if anything goes wrong (`EnableLog=1`). The log of the previous run is kept as `ds4bt2usb-prev.log`.

---

## Configuration (`ds4bt2usb.ini`)

| Key | Default | Description |
| :--- | :---: | :--- |
| `EnableLog` | `1` | Write diagnostic log to `ds4bt2usb.log` next to the game `.exe`. |
| `SpoofDevicePath` | `1` | Mask BT device path, registry enumerator, and `HidP_GetValueCaps` markers as USB. |
| `ForcePid` | `0` | DS4 only. `0` keeps the real PID; set `1476` (`0x05C4`) for older games that only recognize DS4 v1, or `2508` (`0x09CC`) for v2. |
| `ForceVersion` | `256` | Replace `0x0000` BT `VersionNumber` with `0x0100` BCD (required by `libScePad.dll`). |
| `SetInitialLed` | `1` | Set initial lightbar RGB on attach as a visual confirmation. |
| `LedR` / `LedG` / `LedB` | `30` / `180` / `255` | Initial lightbar color (`0–255`). |
| `VerifyCrc` | `0` | Verify CRC-32 on incoming BT `0x11` packets (`0` is safer on Windows BT stacks). |
| `HookLoadedModules` | `1` | Patch dynamically / delay-loaded DLLs (e.g., `libScePad.dll`). |
| `XInputBridge` | `0` | Expose the DS4 as XInput controller #1. See [XInput Bridge](#xinput-bridge-transistor-example). |
| `DualSenseAsDualShock4` | `0` | Show a Bluetooth DualSense to the game as a DualShock 4. See [DualShock 4 Mode](#dualshock-4-mode). |
| `StickFix` | `0` | Correct worn sticks. See [Stick Correction](#stick-correction). |
| `StickSpikeHoldMs` | `12` | Hold back a sudden jump for this long to see whether it comes back (`0` = off, max `50`). |
| `StickNoiseWindowMs` / `StickNoiseSmoothMs` | `20` / `7` | Smoothing of a noisy stick: more is steadier but later (`0` = off, max `40` / `50`). |
| `StickCenterAuto` | `1` | Keep adjusting the resting position. |
| `StickCenterLX` / `LY` / `RX` / `RY` | `128` | Resting position of each axis (`88–168`, `128` is ideal). |
| `StickDeadzone` | `6` | Radial deadzone (`0–60`, `127` = full deflection). |

---

## Stick Correction

A software stopgap for worn sticks: drift at rest, trembling, and sudden jumps to the side. It does not repair the stick, but makes it playable until it is repaired. Off by default (`StickFix=0`).

The easy way is the **Stick correction** button in `ds4bt2usb-setup.exe`:

1. Press **Run the test** and follow the steps on the screen. The program records the sticks and fills in suitable settings itself.
2. Adjust the deadzone and smoothing by hand if you like, then press **Save**: for one game or for all of them.
3. **Test results** opens the report of the last test with charts (`ds4bt2usb-sticks-test.html`, overwritten by the next test).

What it does:

- **spikes** — a sudden jump is held back for a few milliseconds and dropped if it comes back. A real fast push gets through;
- **trembling** — a noisy stick is smoothed; a clean signal is passed on without delay;
- **drift** — the resting position is learned while playing, plus a deadzone around it.

It works for the DualShock 4 and the DualSense over Bluetooth, in every DLL: through HID, Raw Input, and the XInput bridge. Both pads share the settings of a game. On a cable only the XInput bridge corrects the sticks.

---

## DualShock 4 Mode

Some games know the DualShock 4 but not the DualSense. With `DualSenseAsDualShock4=1` (button **DualShock 4 mode**) a DualSense on Bluetooth looks like a DualShock 4 to the game: ids, names, reports, rumble, and lightbar. Adaptive triggers and the microphone button do not exist for the game then.

This mode also covers games that read the pad through Raw Input, such as many Unity games with Rewired (Absolute Drift). **Turn it on for them with a real DualShock 4 as well**: over Bluetooth the pad describes its sticks and buttons only in the short report `0x01`, so Windows finds nothing in the full report `0x11`. In this mode the proxy hands such games the short form.

The XInput bridge replaces this mode: when the bridge is on, the game gets an Xbox controller.

---

## XInput Bridge (Transistor example)

The default mode targets games that read the DualShock 4 themselves through HID / `libScePad.dll`. Games that only see controllers through XInput or SDL2 cannot be fixed that way: the log is there, the hooks are in place, but no controller shows up.

For those, every DLL here includes a bridge (`XInputBridge=1`, off by default). It also works when the game ships its own `xinput1_3.dll`: that file stays, and the game's XInput calls are redirected. It reads the DS4 (or a DualSense over Bluetooth) over HID and presents it to the game as XInput controller #1, with no drivers or background apps:

- works in both full (`0x11`) and short (`0x01`) Bluetooth report modes;
- supports sticks, triggers, buttons (including PS), rumble, and hot-plugging;
- real XInput controllers stay available, shifted by one slot;
- hides the DirectInput duplicate of the pad from SDL2, and reports the DS4 GUID to games that choose button glyphs by GUID, so they show PlayStation glyphs.

If the game can also read the pad itself, the bridge hides the pad from it, so that presses do not arrive twice. The touchpad and gyro are not available through the bridge: XInput has no equivalent.

### Transistor step by step

1. Close the game and check in Task Manager that no `Transistor.exe` processes are left.
2. Copy `dist\xinput1_4.dll` and `dist\ds4bt2usb.ini` into `...\Transistor\x64` (the 64-bit version of the game). No other ds4bt2usb DLLs should be there.
3. Set `XInputBridge=1` in `ds4bt2usb.ini`.
4. Close DS4Windows and disable Steam Input for the game so they do not grab the controller.
5. Connect the DS4 over Bluetooth and launch the game.

`ds4bt2usb.log` should contain:

```text
XInput bridge enabled
Bridge: opened pad PID=09CC via Bluetooth
Bridge: receiving input report 0x11 (...)
Bridge: first button press, XInput mask 0x1000
```

Why this DLL: the game ships `libScePad_x64.dll`, and `MonoGame.Framework.Windows.dll` declares its functions but never calls them. All input goes through `SDL2.dll`, which loads `XInput1_4.dll` by name and so picks it up from the game folder. `dinput8.dll` does not help here: it is loaded through COM by its full `System32` path.

### Which DLL to use for the bridge

- `xinput1_4.dll` — first choice: SDL2 tries it before the others.
- `xinput1_3.dll` — for games that ask for it specifically. SDL2 only falls back to it when the system has no `xinput1_4.dll`.

### Troubleshooting

| In the log | What to do |
| :--- | :--- |
| No log at all | The DLL was not loaded: it is not next to the game's `.exe`, the game is 32-bit (the DLLs are 64-bit only), or it does not use XInput |
| No `XInput bridge enabled` | `XInputBridge=1` is not set, the INI is not next to the `.exe`, or an older DLL is in use |
| `Bridge: no usable Sony pad` | The controller is not connected over Bluetooth, or another program (e.g. HidHide) hides it |
| `found but cannot be opened, err=...` | The controller is in use: close DS4Windows and similar programs |
| Pad opened, but nothing happens in the game | The game may not use XInput: set `XInputBridge=0` and try another DLL |

---

## Building from Source

Requires **MinGW-w64** (WinLibs):

```powershell
winget install BrechtSanders.WinLibs.POSIX.UCRT
```

Run `build.bat` inside the repository root:

```cmd
build.bat
```

This builds all 7 proxy DLLs and `ds4bt2usb-setup.exe` into `dist\`, copies `ds4bt2usb.ini` there, and runs the unit tests: `test_protocol.exe` (`CRC-32`, input/output translation, gyro calibration reordering), `test_stick_filter.exe` (stick correction), and `test_detect.exe` (game detection).

A `CMakeLists.txt` is also included. To generate proxy stubs for additional system DLLs, use `gen_proxies.ps1`.

---

## Project Layout

```text
ds4bt2usb/
├── ds4_protocol.h / .c   # Pure C DS4 / DualSense Bluetooth <-> USB report & CRC-32 translator
├── ds4_proxy.h           # Shared proxy/config interface
├── dllmain.c             # DllMain entry point, INI config loader, logger
├── hooks.c               # IAT patcher, DLL load notifier, HID/SetupAPI/File I/O hooks
├── xinput_bridge.c       # DS4 -> XInput bridge (works from every DLL)
├── stick_fix.h / .c      # Applies the stick correction to reports on their way to the game
├── stick_filter.h / .c   # The filter: spikes, trembling, drift, deadzone (no Windows API)
├── report_clock.h / .c   # Time of a report from the pad's own clock
├── setup.h / .c          # ds4bt2usb-setup: finds games, installs and checks the DLLs
├── setup_gui.c           # Its window (setup.rc / setup.manifest: resources)
├── setup_sticks.c        # Its stick correction window and the stick test
├── pad_reader.h / .c     # Reads the pad for the test
├── stick_analysis.h / .c # Picks the settings from a recording
├── stick_report.h / .c   # Writes the test report (report.html: its template)
├── game_detect.h / .c    # PE parsing and the choice of a DLL (no Windows API)
├── proxies/              # Generated .def, _proxy.c, and x64 _stubs.S for all 7 DLLs
├── gen_proxies.ps1       # PowerShell generator for System32 proxy wrappers
├── test_protocol.c       # Unit tests for report translation & CRC-32
├── test_detect.c         # Unit tests for game detection
├── test_stick_filter.c   # Unit tests for the stick correction
├── build.bat             # One-click MinGW-w64 build & test script
├── CMakeLists.txt        # CMake build definition
├── ds4bt2usb.ini         # Default configuration file
├── CHANGELOG.md          # What changed in each version
├── README.md             # English documentation
└── README.ru.md          # Russian documentation
```

---

## DualSense (PS5) Support

**If a game works with a wired DualSense, this build lets you connect it over Bluetooth.** DualSense (`PID 0x0CE6`) and DualSense Edge (`PID 0x0DF2`) are supported. No extra configuration is needed: install the DLL the same way as for a DualShock 4 and the controller is detected automatically.

What the proxy does for DualSense:

- masks the Bluetooth connection as USB so the game does not reject the controller;
- translates input BT `0x31` (78 B) → USB `0x01` (64 B): sticks, triggers, buttons, touchpad, IMU;
- translates output USB `0x02` (48 B) → BT `0x31` (78 B with CRC-32): rumble, lightbar, adaptive triggers;
- enables classic rumble mode on its own, without which the DualSense does not rumble over Bluetooth.

Limitations:

- **Voice-coil haptics, the speaker, and the microphone do not work**: over USB they are a separate audio device that does not exist over Bluetooth. Standard rumble remains.
- If a game does not support DualSense even over a cable, the proxy will not add that support. If such a game understands XInput, try the [XInput bridge](#xinput-bridge-transistor-example): it provides sticks, triggers, buttons, and rumble, but not adaptive triggers, touchpad, or IMU. For DualSense the bridge works over Bluetooth only.
- `ForcePid` has no effect on DualSense.

---

## Limitations & Warnings

- **Do not use in online games with anti-cheat** (EAC, BattlEye, Vanguard, etc.). Dropping custom system DLL proxies into an anti-cheat-protected folder can block launch or trigger a ban.
- **XInput-only games need the [XInput bridge](#xinput-bridge-transistor-example)**. It works from every DLL and with every XInput version, `xinput9_1_0.dll` included.
- Enable the bridge only for games that need it: with the bridge on, the game gets an Xbox controller and loses the touchpad, gyro, lightbar control, and adaptive triggers.
- Games reading DS4 exclusively via `DirectInput8` (bypassing raw `HID.DLL`) are not currently hooked.
- Licensed under the [MIT License](LICENSE).

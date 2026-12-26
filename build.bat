@echo off
setlocal EnableDelayedExpansion
cd /d "%~dp0"

echo === ds4bt2usb build (all x64 proxy DLLs) ===

set "GCC_BIN="
where gcc >nul 2>nul
if not errorlevel 1 (
    set "GCC_BIN=gcc"
) else (
    for /d %%D in ("%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs*") do (
        if exist "%%D\mingw64\bin\gcc.exe" (
            set "PATH=%%D\mingw64\bin;!PATH!"
            set "GCC_BIN=%%D\mingw64\bin\gcc.exe"
        )
    )
)

if not defined GCC_BIN (
    echo ERROR: MinGW-w64 gcc not found.
    echo Install via: winget install BrechtSanders.WinLibs.POSIX.UCRT
    exit /b 1
)

echo [MinGW-w64] Using: !GCC_BIN!

if not exist "dist" mkdir "dist"

for %%P in (winmm version dinput8 dsound winhttp xinput1_3 xinput1_4) do (
    echo [Build] %%P.dll...
    set "XI="
    if "%%P"=="xinput1_3" set "XI=-DDS4_XI=%%P"
    if "%%P"=="xinput1_4" set "XI=-DDS4_XI=%%P"
    gcc -shared -O2 -Wall -Wextra -Wno-cast-function-type !XI! -DDS4_PROXY_NAME="\"%%P.dll\"" ^
        -o "dist\%%P.dll" ^
        dllmain.c hooks.c xinput_bridge.c stick_fix.c stick_filter.c report_clock.c "proxies\%%P_proxy.c" "proxies\%%P_stubs.S" ds4_protocol.c "proxies\%%P.def" ^
        -lsetupapi -lkernel32 -luser32 -Wl,--subsystem,windows
    if errorlevel 1 (
        echo FAILED: %%P.dll
        exit /b 1
    )
)

copy /Y "ds4bt2usb.ini" "dist\ds4bt2usb.ini" >nul

echo [Build] ds4bt2usb-setup.exe...
if not exist "build" mkdir "build"
windres setup.rc -O coff -o "build\setup_rc.o"
if errorlevel 1 (
    echo FAILED: setup.rc
    exit /b 1
)
rem WinLibs gcc links its own default-manifest.o, which would end up in the .exe next to ours. An empty one
rem found first through -B takes its place.
gcc -c -x c nul -o "build\default-manifest.o"
if errorlevel 1 (
    echo FAILED: default-manifest.o
    exit /b 1
)
gcc -Bbuild/ -O2 -s -Wall -Wextra -o "dist\ds4bt2usb-setup.exe" setup.c setup_gui.c setup_sticks.c game_detect.c ^
    pad_reader.c report_clock.c stick_report.c stick_analysis.c stick_filter.c ds4_protocol.c "build\setup_rc.o" ^
    -lcomctl32 -lcomdlg32 -lshell32 -ladvapi32 -luser32 -lgdi32 -lhid -lsetupapi
if errorlevel 1 (
    echo FAILED: ds4bt2usb-setup.exe
    exit /b 1
)

echo [Build] test_protocol.exe, test_detect.exe, test_stick_filter.exe...
gcc -O2 -Wall -Wextra -o test_protocol.exe test_protocol.c ds4_protocol.c
if errorlevel 1 (
    echo TEST BUILD FAILED
    exit /b 1
)
gcc -O2 -Wall -Wextra -o test_detect.exe test_detect.c game_detect.c
if errorlevel 1 (
    echo TEST BUILD FAILED
    exit /b 1
)

gcc -O2 -Wall -Wextra -o test_stick_filter.exe test_stick_filter.c stick_filter.c stick_analysis.c
if errorlevel 1 (
    echo TEST BUILD FAILED
    exit /b 1
)

echo [Test] Running test_protocol.exe...
.\test_protocol.exe
if errorlevel 1 (
    echo TESTS FAILED
    exit /b 1
)

echo [Test] Running test_stick_filter.exe...
.\test_stick_filter.exe
if errorlevel 1 (
    echo TESTS FAILED
    exit /b 1
)

echo [Test] Running test_detect.exe...
.\test_detect.exe dist
if errorlevel 1 (
    echo TESTS FAILED
    exit /b 1
)

echo DONE: All 7 proxy DLLs, ds4bt2usb-setup.exe and ds4bt2usb.ini are in dist\
exit /b 0

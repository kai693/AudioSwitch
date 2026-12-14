@echo off
rem Builds AudioSwitch.exe with the portable MinGW-w64 toolchain in D:\AI\Tools\mingw64.
rem For a debug build, add -g -Wextra and drop -O2 -s on the g++ line below.
setlocal
set "PATH=D:\AI\Tools\mingw64\bin;%PATH%"
cd /d "%~dp0"
if not exist build mkdir build

if not exist res\app.ico (
    echo res\app.ico is missing. Run: python tools\make-icon.py
    exit /b 1
)

windres -i res\app.rc -o build\app_res.o --include-dir res || exit /b 1

g++ -std=c++17 -Wall -O2 -s -municode -mwindows -static -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 ^
    src\main.cpp src\config.cpp src\conflicts.cpp src\fullscreen.cpp src\osd.cpp src\settings.cpp src\settings_window.cpp src\audio_mute.cpp build\app_res.o ^
    -o build\AudioSwitch.exe ^
    -lole32 -loleaut32 -lshell32 -ldwmapi -lgdi32 -luser32 -luuid -ladvapi32 || exit /b 1

echo Built build\AudioSwitch.exe

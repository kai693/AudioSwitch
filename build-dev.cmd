@echo off
rem Development build: same sources, its own instance slot (-DAUDIOSWITCH_DEV), so it can run next to the
rem installed copy while testing.
setlocal
set "PATH=D:\AI\Tools\mingw64\bin;%PATH%"
cd /d "%~dp0"
g++ -std=c++17 -O2 -s -municode -mwindows -static -DAUDIOSWITCH_DEV -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 ^
    src\main.cpp src\config.cpp src\conflicts.cpp src\fullscreen.cpp src\osd.cpp src\settings.cpp src\settings_window.cpp src\audio_mute.cpp build\app_res.o ^
    -o build\AudioSwitch-dev.exe ^
    -lole32 -loleaut32 -lshell32 -ldwmapi -lgdi32 -luser32 -luuid -ladvapi32 || exit /b 1
echo Built build\AudioSwitch-dev.exe

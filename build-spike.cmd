@echo off
rem Builds the M0 spike with the portable MinGW-w64 toolchain.
setlocal
set "PATH=D:\AI\Tools\mingw64\bin;%PATH%"
cd /d "%~dp0"
if not exist build mkdir build
g++ -std=c++17 -O2 -Wall -municode -static -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 ^
    spike\spike.cpp src\audio_mute.cpp -o build\spike.exe ^
    -lole32 -loleaut32 || exit /b 1
echo Built build\spike.exe

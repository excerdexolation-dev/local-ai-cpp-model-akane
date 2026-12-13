@echo off
setlocal
cd /d "%~dp0"

where g++ >nul 2>nul
if errorlevel 1 (
    rem New terminals normally inherit WinLibs on PATH. If this one did not,
    rem look for the winget-installed toolchain and use it for this build.
    set "MINGW_BIN="
    for /r "%LOCALAPPDATA%\Microsoft\WinGet\Packages" %%G in (g++.exe) do (
        if not defined MINGW_BIN set "MINGW_BIN=%%~dpG"
    )
    if defined MINGW_BIN set "PATH=%MINGW_BIN%;%PATH%"
)

where g++ >nul 2>nul
if errorlevel 1 (
    echo [!] g++ not found on PATH.
    echo     Install WinLibs with: winget install BrechtSanders.WinLibs.POSIX.UCRT
    echo     then close and reopen this window.
    exit /b 1
)

if not exist build mkdir build

echo [build] compiling yandere.exe ...
g++ -std=c++17 -O2 -Wall -Wextra -static -static-libgcc -static-libstdc++ ^
    src\main.cpp src\brain.cpp src\http.cpp src\memory.cpp src\persona.cpp ^
    -Isrc -o build\yandere.exe -lwinhttp

if errorlevel 1 (
    echo [build] failed.
    exit /b 1
)

echo [build] ok: build\yandere.exe
exit /b 0

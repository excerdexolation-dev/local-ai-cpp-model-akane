@echo off
setlocal
cd /d "%~dp0"

if not exist build\yandere.exe (
    call build.bat
    if errorlevel 1 exit /b 1
)

build\yandere.exe %*

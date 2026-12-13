@echo off
taskkill /IM llama-server.exe /F >nul 2>nul
if errorlevel 1 (
    echo no llama-server was running.
) else (
    echo llama-server stopped.
)

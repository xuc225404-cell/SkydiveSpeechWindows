@echo off
setlocal
cd /d "%~dp0"
if not exist "out\SkydiveSpeech.exe" (
    call build.cmd
    if errorlevel 1 (
        pause
        exit /b 1
    )
)
"out\SkydiveSpeech.exe"
if errorlevel 1 pause

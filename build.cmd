@echo off
setlocal
cd /d "%~dp0"
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo
)
if not exist out mkdir out
call :compile main SkydiveSpeech || exit /b 1
if /i not "%~1"=="all" exit /b 0
call :compile tests tests || exit /b 1
call :compile contrast contrast || exit /b 1
call :compile ocr_check ocr_check || exit /b 1
call :compile latency latency || exit /b 1
exit /b 0

:compile
cl /nologo /std:c++17 /permissive- /EHsc /utf-8 /O2 /MT /W4 /DUNICODE /D_UNICODE /Fo:out\%1.obj /Fe:out\%2.exe %1.cpp /link windowsapp.lib d3d11.lib user32.lib gdi32.lib ole32.lib sapi.lib shell32.lib dwmapi.lib
exit /b %errorlevel%

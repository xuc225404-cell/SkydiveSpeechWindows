@echo off
setlocal
cd /d "%~dp0"
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo
)
if not exist out mkdir out
rc.exe /nologo /fo out\version.res version.rc || exit /b 1
call :compile main SkydiveSpeech out\version.res || exit /b 1
if /i "%~1"=="package" goto package
if /i not "%~1"=="all" exit /b 0
call :compile tests tests || exit /b 1
call :compile contrast contrast || exit /b 1
call :compile ocr_check ocr_check || exit /b 1
call :compile latency latency || exit /b 1
if /i "%~2"=="package" goto package
exit /b 0

:compile
cl /nologo /std:c++17 /permissive- /EHsc /utf-8 /O2 /MT /W4 /DUNICODE /D_UNICODE /Fo:out\%1.obj /Fe:out\%2.exe %1.cpp %3 /link windowsapp.lib d3d11.lib user32.lib gdi32.lib ole32.lib sapi.lib shell32.lib dwmapi.lib
exit /b %errorlevel%

:package
rem Include only the executable and the two distribution documents.
powershell.exe -NoProfile -NonInteractive -Command ^
  "$ErrorActionPreference = 'Stop';" ^
  "$exe = 'out\SkydiveSpeech.exe';" ^
  "$version = (Get-Item -LiteralPath $exe).VersionInfo.ProductVersion;" ^
  "if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Missing release version' };" ^
  "$zip = 'out\SkydiveSpeechWindows-v' + $version + '-win-x64.zip';" ^
  "Add-Type -AssemblyName System.IO.Compression,System.IO.Compression.FileSystem;" ^
  "$buffer = [IO.MemoryStream]::new();" ^
  "$archive = [IO.Compression.ZipArchive]::new($buffer, 'Create');" ^
  "try { foreach ($file in $exe,'QuickStart.txt','LICENSE') {" ^
  "  [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file, [IO.Path]::GetFileName($file))" ^
  "} } finally { $archive.Dispose() };" ^
  "$bytes = $buffer.ToArray(); [IO.File]::WriteAllBytes($zip, $bytes);" ^
  "$sha = [Security.Cryptography.SHA256]::Create();" ^
  "try { Write-Output $zip; [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-', '') } finally { $sha.Dispose() }"
exit /b %errorlevel%

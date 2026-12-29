@echo off
chcp 936 >nul
setlocal
pushd "%~dp0"
set EXE=%~dp0ÑÝ½²µ¹¼ÆÊ±Æ÷.exe
if not defined ZIG for /f "delims=" %%i in ('where zig 2^>nul') do if not defined ZIG set "ZIG=%%i"
if not defined ZIG (
  echo [ERROR] zig compiler not found.
  echo Install zig 0.13+ and add to PATH, or set ZIG=path\to\zig.exe
  pause
  exit /b 1
)
echo [1/4] compiling resources (icon)...
"%ZIG%" rc appicon.rc appicon.res
if errorlevel 1 (echo [FAIL] resource error & pause & exit /b 1)
echo [2/4] compiling...
"%ZIG%" cc -O2 -std=c17 -DUNICODE -D_UNICODE -municode timer.c appicon.res -o "%EXE%" -lgdi32 -lcomdlg32 -lcomctl32 -luser32 -lkernel32 -lshell32 -lole32 -loleaut32
if errorlevel 1 (echo [FAIL] compile error & pause & exit /b 1)
echo [3/4] removing console subsystem...
powershell -NoProfile -Command "$b=[IO.File]::ReadAllBytes(%EXE%); $pe=[BitConverter]::ToInt32($b,0x3C); $b[$pe+24+68]=2; [IO.File]::WriteAllBytes(%EXE%,$b)"
if errorlevel 1 (echo [FAIL] patch error & pause & exit /b 1)
echo [4/4] verify...
powershell -NoProfile -Command "$b=[IO.File]::ReadAllBytes(%EXE%); $pe=[BitConverter]::ToInt32($b,0x3C); $s=$b[$pe+24+68]; if($s -eq 2){GUI subsystem OK}else{bad subsystem: +$s; exit 1}"
if errorlevel 1 (pause & exit /b 1)
echo.
echo BUILD OK: %EXE%
pause

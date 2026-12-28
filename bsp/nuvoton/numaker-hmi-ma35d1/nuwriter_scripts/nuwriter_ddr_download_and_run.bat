@echo off
setlocal EnableExtensions
cd /d "%~dp0"

if not exist "PyNuWriter\nuwriter.py" (
    call "%~dp0download_pynuwriter.bat" --no-pause
    if errorlevel 1 (
        pause
        exit /b 1
    )
)

set "PYTHON_CMD="
where py >nul 2>nul
if not errorlevel 1 (
    py -3 -V >nul 2>nul
    if not errorlevel 1 set "PYTHON_CMD=py -3"
)
if not defined PYTHON_CMD set "PYTHON_CMD=python"

:forever_develop
if not exist "..\rtthread.bin" (
    echo [ERROR] "..\rtthread.bin" not found. Please build the BSP first.
    pause
    goto :forever_develop
)

echo [PyNuWriter] Attaching DDR (MA35D16A887C.bin) + XUSB...
%PYTHON_CMD% "PyNuWriter\nuwriter.py" --chip ma35 -a MA35D16A887C.bin
if errorlevel 1 (
    echo [ERROR] DDR / XUSB attach failed.
    if /I "%~1"=="--once" exit /b 1
    pause
    goto :forever_develop
)

ping -n 2 127.0.0.1 >nul

echo [PyNuWriter] Downloading "..\rtthread.bin" to DDR 0x80400000 and executing...
%PYTHON_CMD% "PyNuWriter\nuwriter.py" --chip ma35 -w ddr 0x80400000 "..\rtthread.bin" -o execute
set "DL_ERR=%ERRORLEVEL%"
if not "%DL_ERR%"=="0" (
    echo [ERROR] DDR download and execute failed.
) else (
    echo [OK] Firmware started at 0x80400000.
)
if /I "%~1"=="--once" exit /b %DL_ERR%
pause
goto :forever_develop

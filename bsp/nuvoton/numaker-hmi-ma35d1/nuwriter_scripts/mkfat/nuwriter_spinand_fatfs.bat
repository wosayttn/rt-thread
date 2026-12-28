@echo off
setlocal EnableExtensions
set "SCRIPT_DIR=%~dp0"
cd /d "%SCRIPT_DIR%"

set "NO_PAUSE=0"
set "EXTRA_ARGS="
:parse_args
if "%~1"=="" goto :args_done
if /I "%~1"=="--once" (
    set "NO_PAUSE=1"
) else if /I "%~1"=="--no-pause" (
    set "NO_PAUSE=1"
) else (
    set "EXTRA_ARGS=%EXTRA_ARGS% %1"
)
shift
goto :parse_args
:args_done

if not exist "..\PyNuWriter\nuwriter.py" (
    call "%SCRIPT_DIR%..\download_pynuwriter.bat" --no-pause
    if errorlevel 1 goto :fail
)

set "PYTHON_CMD="
where py >nul 2>nul
if not errorlevel 1 (
    py -3 -V >nul 2>nul
    if not errorlevel 1 set "PYTHON_CMD=py -3"
)
if not defined PYTHON_CMD set "PYTHON_CMD=python"

%PYTHON_CMD% "%SCRIPT_DIR%mkfat.py" --target spinand --flash %EXTRA_ARGS%
if errorlevel 1 goto :fail

echo [OK] SPI-NAND FATFS (nand1 -^> /nand) programmed successfully!
if "%NO_PAUSE%"=="0" pause
exit /b 0

:fail
echo [ERROR] SPI-NAND FATFS programming failed.
if "%NO_PAUSE%"=="0" pause
exit /b 1

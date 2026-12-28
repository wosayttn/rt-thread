@echo off
setlocal EnableExtensions
set "SCRIPT_DIR=%~dp0"
cd /d "%SCRIPT_DIR%"

set "PYTHON_CMD="
where py >nul 2>nul
if not errorlevel 1 (
    py -3 -V >nul 2>nul
    if not errorlevel 1 set "PYTHON_CMD=py -3"
)
if not defined PYTHON_CMD set "PYTHON_CMD=python"

echo [MKFAT] Packing "%SCRIPT_DIR%root" into Raw NAND, SPI-NAND, SD, and eMMC FATFS images...
%PYTHON_CMD% "%SCRIPT_DIR%mkfat.py" --target all
if errorlevel 1 (
    echo [ERROR] Failed to generate FATFS images.
    if /I not "%~1"=="--no-pause" pause
    exit /b 1
)

echo [OK] Generated output\rawnand_dhara_fat.bin, spinand_dhara_fat.bin, sd_fat.bin, and emmc_fat.bin
if /I not "%~1"=="--no-pause" pause
exit /b 0

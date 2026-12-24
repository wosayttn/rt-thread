@echo off
setlocal

set "SCRIPT_DIR=%~dp0"
set "SDK_INC=%SCRIPT_DIR%..\packages\nuvoton-series-latest\NUC980\Driver\Include"
if not exist "%SDK_INC%\nuc980.h" (
    set "SDK_INC=%SCRIPT_DIR%..\..\..\..\..\nuvoton-series\NUC980\Driver\Include"
)
if not exist "%SDK_INC%\nuc980.h" (
    echo [ERROR] Cannot locate NUC980\Driver\Include\nuc980.h
    exit /b 1
)

set "CC=arm-none-eabi-gcc"
set "OBJCOPY=arm-none-eabi-objcopy"
set "SIZE=arm-none-eabi-size"
if defined RTT_EXEC_PATH (
    if exist "%RTT_EXEC_PATH%\arm-none-eabi-gcc.exe" (
        set "CC=%RTT_EXEC_PATH%\arm-none-eabi-gcc.exe"
        set "OBJCOPY=%RTT_EXEC_PATH%\arm-none-eabi-objcopy.exe"
        set "SIZE=%RTT_EXEC_PATH%\arm-none-eabi-size.exe"
    )
)

echo Building spinand_spl.bin using %SDK_INC% ...
"%CC%" -mcpu=arm926ej-s -Os -Wall -Wextra -Werror ^
    -ffreestanding -nostdlib -fno-builtin -fno-delete-null-pointer-checks ^
    -I"%SDK_INC%" ^
    -T "%SCRIPT_DIR%spinand_spl.ld" ^
    -Wl,--gc-sections,--no-warn-rwx-segments ^
    "%SCRIPT_DIR%spinand_spl.c" ^
    -o "%SCRIPT_DIR%spinand_spl.elf"
if errorlevel 1 exit /b 1

"%OBJCOPY%" -O binary "%SCRIPT_DIR%spinand_spl.elf" "%SCRIPT_DIR%spinand_spl.bin"
if errorlevel 1 exit /b 1

"%SIZE%" "%SCRIPT_DIR%spinand_spl.elf"
del /q "%SCRIPT_DIR%spinand_spl.elf" >nul 2>&1
echo Done: %SCRIPT_DIR%spinand_spl.bin
endlocal

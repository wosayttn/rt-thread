@echo off
setlocal EnableExtensions
cd /d "%~dp0"

if not exist "PyNuWriter\nuwriter.py" (
    call "%~dp0download_pynuwriter.bat" --no-pause
    if errorlevel 1 goto :fail
)

set "PYTHON_CMD="
where py >nul 2>nul
if not errorlevel 1 (
    py -3 -V >nul 2>nul
    if not errorlevel 1 set "PYTHON_CMD=py -3"
)
if not defined PYTHON_CMD set "PYTHON_CMD=python"

if not exist "..\rtthread.bin" (
    echo [ERROR] "..\rtthread.bin" not found. Please build the BSP first.
    goto :fail
)

echo [1/4] Generating MA35D1 IBR boot header (conv\header.bin)...
%PYTHON_CMD% -c "import json,os,pathlib,zlib; d=json.loads(pathlib.Path('header-sd.json').read_text('utf-8'))['header']; s=d['spiinfo']; m=d['image']; b=bytearray(b' NVT'+bytes(8))+int(d['version'],0).to_bytes(4,'little')+int(s['pagesize'],0).to_bytes(2,'little')+int(s['sparearea'],0).to_bytes(2,'little')+int(s['pageperblk'],0).to_bytes(2,'little')+bytes([int(s['quadread'],0),int(s['readsts'],0),int(s['writests'],0),int(s['stsvalue'],0),int(s['dummy1'],0),int(s['dummy2'],0),int(s['suspintvl'],0),255,255,255])+int(d['entrypoint'],0).to_bytes(4,'little')+len(m).to_bytes(4,'little'); [b.extend(int(str(i['offset']),0).to_bytes(4,'little')+int(str(i['loadaddr']),0).to_bytes(4,'little')+os.path.getsize(i['file']).to_bytes(4,'little')+int(str(i['type']),0).to_bytes(4,'little')+bytes([255]*64)) for i in m]; b[8:12]=(len(b)-8).to_bytes(4,'little'); b[4:8]=zlib.crc32(b[8:]).to_bytes(4,'little'); pathlib.Path('conv').mkdir(exist_ok=True); pathlib.Path('conv/header.bin').write_bytes(b)"
if errorlevel 1 goto :fail

if not exist "pack" mkdir "pack"
echo [2/4] Packing SD card image (pack\pack-sd.bin)...
%PYTHON_CMD% "PyNuWriter\nuwriter.py" --chip ma35 -p pack-sd.json --media sd --output "pack\pack-sd.bin"
if errorlevel 1 goto :fail

echo [3/4] Attaching DDR (MA35D16A887C.bin) + XUSB...
%PYTHON_CMD% "PyNuWriter\nuwriter.py" --chip ma35 -a MA35D16A887C.bin
if errorlevel 1 goto :fail

ping -n 2 127.0.0.1 >nul

echo [4/4] Programming SD card...
%PYTHON_CMD% "PyNuWriter\nuwriter.py" --chip ma35 -w sd "pack\pack-sd.bin" -o verify
if errorlevel 1 goto :fail

echo [OK] SD card programming and verification completed successfully.
pause
exit /b 0

:fail
echo [ERROR] SD card programming failed. (For onboard eMMC, run nuwriter_emmc_programming.bat)
pause
exit /b 1

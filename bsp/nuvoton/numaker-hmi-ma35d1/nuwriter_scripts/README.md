# nuwriter_scripts (PyNuWriter)

One-click Windows batch scripts for downloading and programming `rtthread.bin` onto **NuMaker-HMI-MA35D1** (`MA35D16A887C`, 256 MB DDR3L) using [PyNuWriter](https://github.com/wosayttn/PyNuWriter).

## Prerequisites

1. **Python 3 (64-bit)**: Install from [python.org](https://www.python.org/downloads/windows/) and ensure `py` / `python` is in `PATH`.
   - `libusb-1.0.dll` (Windows x64), `MA35D16A887C.bin`, and `xusb.bin` are bundled automatically inside `PyNuWriter`.
2. **USB Boot Driver (`VID:PID 0416:5963`)**:
   - Set **SW4** on `NuMaker-BASE-MA35D1B1` to USB Boot (`SW4.1=ON`, `SW4.3=ON`, `SW4.4=ON`), connect **USB0 (`CON13`)** to the PC, and bind **WinUSB** to `0416:5963` via [Zadig](https://zadig.akeo.ie/) (do **not** replace the VCOM UART interface on `CON21`).

## One-Click Batch Scripts (Double-Click in Explorer)

Every programming script automatically invokes `download_pynuwriter.bat` on first run if `PyNuWriter\` is not present yet.

| Script | Action |
| ------ | ------ |
| `download_pynuwriter.bat` | Clone/update `PyNuWriter` into `PyNuWriter\` and install `requirements.txt` (`pyusb`, `pyfdt`, `pyserial`). |
| `nuwriter_ddr_download_and_run.bat` | Attach `MA35D16A887C.bin` + XUSB, download `..\rtthread.bin` to DDR `0x80400000`, and execute immediately (loops on keypress for rapid edit-compile-run). |
| `nuwriter_emmc_programming.bat` | Generate MA35D1 IBR `conv\header.bin`, pack `pack\pack-emmc.bin`, and program + verify onboard 16 GB **eMMC**. |
| `nuwriter_sd_programming.bat` | Generate MA35D1 IBR `conv\header.bin`, pack `pack\pack-sd.bin`, and program + verify **microSD** card. |
| `nuwriter_spinand_programming.bat` | Generate MA35D1 IBR `conv\header.bin`, pack `pack\pack-spinand.bin`, and program **SPI-NAND** flash. |
| `nuwriter_nand_programming.bat` | Generate MA35D1 IBR `conv\header.bin`, pack `pack\pack-nand.bin`, and program **Raw NAND** flash. |
| `mkfat\nuwriter_rawnand_fatfs.bat` | Pack `mkfat\root\` into a Dhara NFTL + FATFS image and program **Raw NAND** (`rawnd1` @ `0x800000`, mounted at `/nfi`). |
| `mkfat\nuwriter_spinand_fatfs.bat` | Pack `mkfat\root\` into a Dhara NFTL + FATFS image and program **SPI-NAND** (`nand1` @ `0x800000`, mounted at `/nand`). |
| `mkfat\nuwriter_sd_fatfs.bat` | Pack `mkfat\root\` into an MBR + FAT32 image and program **microSD** (`sd0p0` @ `0x2000000`, mounted at `/sd0`). |
| `mkfat\nuwriter_emmc_fatfs.bat` | Pack `mkfat\root\` into an MBR + FAT32 image and program onboard **eMMC** (`sd1p0` @ `0x2000000`, mounted at `/sd1`). |

## Direct PyNuWriter CLI Examples

```bat
REM Download / update PyNuWriter first
call download_pynuwriter.bat --no-pause

REM Probe USB Boot devices (VID:PID 0416:5963)
py -3 PyNuWriter\nuwriter.py --list

REM Download rtthread.bin to DDR 0x80400000 and execute
py -3 PyNuWriter\nuwriter.py --chip ma35 -a --ddr MA35D16A887C.bin -w ddr 0x80400000 ..\rtthread.bin -o execute
```

## Reference

- [PyNuWriter Repository](https://github.com/wosayttn/PyNuWriter)


# mkfat — Offline FATFS Builder & PyNuWriter Programmer (Raw NAND / SPI-NAND / SD / eMMC)

Packs all files and subdirectories under `mkfat\root\` into a standard **FAT16 / FAT32** volume (with VFAT UTF-16LE Long Filenames) and programs **Raw NAND (`rawnd1` -> `/nfi`)**, **SPI-NAND (`nand1` -> `/nand`)**, **MicroSD (`sd0p0` -> `/sd0`)**, or **eMMC (`sd1p0` -> `/sd1`)** via **PyNuWriter** so RT-Thread `DFS / ELM_FAT` mounts it immediately on boot.

- **NAND targets (`rawnand`, `spinand`)**: Encapsulate the FAT volume inside a synced **Dhara NFTL** journal (`gc_ratio=4`, `5%` bad-block allowance) with automatic XUSB physical OOB bad-block scanning and `<= 64 MB` bad-block-aligned chunked programming.
- **Block targets (`sd`, `emmc`)**: Write a standard DOS MBR at `0x0` (`1024` B, clearing any stale GPT header at `LBA 1` while preserving MA35D1 IBR boot header/firmware at `0x400 .. 0x2000000`) and stream only the allocated FAT prefix to `0x2000000` (`32 MB`), automatically sizing Partition 0 to the full capacity of the attached SD card / eMMC.

## Partition Mapping (`NuMaker-HMI-MA35D1`)

| Target | PyNuWriter Media | Partition / Offset | Default Capacity | RT-Thread Block Dev | Mount Point |
| ------ | ---------------- | ------------------ | ---------------- | ------------------- | ----------- |
| `rawnand` | `nand` | `rawnd1` @ `0x800000` (8 MB) | `8128` blocks (1 GB W29N08GV) | `blk_rawnd1` | `/nfi` |
| `spinand` | `spinand` | `nand1` @ `0x800000` (8 MB) | `4032` blocks (512 MB; `--blocks 960` for 128 MB) | `blk_nand1` | `/nand` |
| `sd` | `sd` | MBR `0x0` + Part 0 @ `0x2000000` (32 MB) | Auto full card capacity (`--size-mb` offline) | `sd0p0` | `/sd0` |
| `emmc` | `emmc` | MBR `0x0` + Part 0 @ `0x2000000` (32 MB) | Auto full 16 GB eMMC capacity (`--size-mb` offline) | `sd1p0` | `/sd1` |

## Quick Usage (One-Click `.bat`)

1. Place your files and folders inside `mkfat\root\`.
2. Double-click one of the batch scripts:
   - `mkfat_build.bat` — Offline build of `rawnand_dhara_fat.bin`, `spinand_dhara_fat.bin`, `sd_fat.bin`, and `emmc_fat.bin`.
   - `nuwriter_rawnand_fatfs.bat` — Build + erase `rawnd1` + program Raw NAND (`/nfi`) via `PyNuWriter`.
   - `nuwriter_spinand_fatfs.bat` — Build + erase `nand1` + program SPI-NAND (`/nand`) via `PyNuWriter`.
   - `nuwriter_sd_fatfs.bat` — Build + write MBR & FAT32 partition to MicroSD card (`/sd0`) via `PyNuWriter`.
   - `nuwriter_emmc_fatfs.bat` — Build + write MBR & FAT32 partition to onboard eMMC (`/sd1`) via `PyNuWriter`.

## CLI Options (`mkfat.py`)

```bat
REM Build all 4 targets offline
py -3 mkfat.py --target all

REM Dry-run validate image generation + PyNuWriter CLI arguments
py -3 mkfat.py --target rawnand --check
py -3 mkfat.py --target spinand --blocks 960 --check
py -3 mkfat.py --target sd --check
py -3 mkfat.py --target emmc --check

REM Program Raw NAND, SPI-NAND, SD Card, or eMMC
py -3 mkfat.py --target rawnand --flash
py -3 mkfat.py --target spinand --flash
py -3 mkfat.py --target sd --flash
py -3 mkfat.py --target emmc --flash
```

# NuMaker-IIoT-NUC980G (G1 / G2)

## 1. Introduction

This BSP supports both **NuMaker-IIoT-NUC980G1** (64 MB DDR2) and **NuMaker-IIoT-NUC980G2** (128 MB DDR2) industrial IoT development platforms powered by the Nuvoton NUC980 ARM926EJ-S microprocessor running at 300 MHz. The two board variants share the same pinout and on-board peripherals and differ only in built-in DDR2 capacity, selectable via `menuconfig`:

- `Hardware Drivers Config` -> `On-board Peripheral Drivers` -> `Select NuMaker-IIoT-NUC980G Board Variant (DDR2 Size)`
  - `NuMaker-IIoT-NUC980G1 (NUC980DK63YC, 64MB DDR2)` (`BOARD_USING_NUC980G1`, default)
  - `NuMaker-IIoT-NUC980G2 (NUC980DK71YC, 128MB DDR2)` (`BOARD_USING_NUC980G2`)

### 1.1 MCU Specification

| Feature | NuMaker-IIoT-NUC980G1 | NuMaker-IIoT-NUC980G2 |
| -- | -- | -- |
| Part NO. | NUC980DK63YC | NUC980DK71YC |
| CPU ARCH. | 32-bit ARM926EJ-S | 32-bit ARM926EJ-S |
| Operating Frequency | 300 MHz | 300 MHz |
| Embedded DDR2 Size | 64 MB (`0x04000000`) | 128 MB (`0x08000000`) |
| Crypto Engine | AES, RSA, ECC, HMAC and SHA crypto accelerator | AES, RSA, ECC, HMAC and SHA crypto accelerator |
| RMII Interface | 10/100 Mbps x1 (IP101GR) | 10/100 Mbps x1 (IP101GR) |
| USB 2.0 | High Speed Host x1, High Speed Host/Device x1 | High Speed Host x1, High Speed Host/Device x1 |
| Audio | Mono microphone / Stereo headphone (NAU8822) | Mono microphone / Stereo headphone (NAU8822) |
| External Storage | 1 Gbit SPI-NAND Flash | 1 Gbit SPI-NAND Flash |
| SD Card Slot | MicroSD (SDH1) | MicroSD (SDH1) |
| EBI Interface | External memory expansion interface | External memory expansion interface |

### 1.2 Interfaces

| Interface |
| -- |
| Arduino UNO compatible header |
| RJ45 10/100 Ethernet |
| USB 2.0 HS Host port |
| USB 2.0 HS OTG port |
| MicroSD slot |
| 3.5 mm Audio connector |
| EBI connector |
| ICE connector |

### 1.3 On-board Devices

| Device | Description | Status |
| -- | -- | -- |
| Ethernet PHY | IP101GR | Supported |
| Buttons | User keys (`PE.10`, `PE.12`) | Supported |
| LEDs | Red (`PB.13`), Yellow (`PB.8`), Green (`PG.15`) | Supported |
| Audio Codec | NAU8822 (MIC and earphone) | Supported |
| USB Device | VCOM + Mass Storage | Supported |
| 2x USB Host | Mass Storage | Supported |
| SPI-NAND Flash | W25N01GVZE1G (1 Gbit) | Supported |
| VCOM | UART0 console (115200 8-N-1) | Supported |

## 2. Supported Toolchains

| IDE/Compiler | Tested Version | Linker Script |
| -- | -- | -- |
| Arm GCC | Arm GNU Toolchain 13.3.1 / 6-2017-q1-update | `linking_scripts/link.ld` (G1) / `link_g2.ld` (G2) |
| Keil MDK4 | uVision 5.x Legacy (ArmCC 5.06, `scons --target=mdk4`) | `linking_scripts/link.sct` (G1) / `link_g2.sct` (G2) |

Notice: Please install the ICE driver and [NuMicro_ARM9_Device_Database_Keil](https://www.nuvoton.com/resource-download.jsp?tp_GUID=SW1820201207155701) for Keil MDK4 (`.uvproj`) development.

## 3. Build Instructions

```bash
# Default build (NuMaker-IIoT-NUC980G1, 64MB DDR2)
scons -j16

# Switch to NuMaker-IIoT-NUC980G2 (128MB DDR2) via menuconfig
menuconfig
# Select: Hardware Drivers Config -> On-board Peripheral Drivers -> NuMaker-IIoT-NUC980G2 (128MB DDR2)
scons -j16

# Generate Keil MDK4 project (Windows Env)
set RTT_CC=keil
scons --target=mdk4
```

## 4. Program Firmware

### 4.1 SDRAM Downloading using NuWriter

1. Connect the USB Boot port (`VID:PID 0416:5963`) and open NuWriter.
2. Select Type: **DDR/SRAM**, press **Re-Connect** (choose the 64 MB INI for G1 or 128 MB INI for G2).
3. Choose `rtthread.bin`, set Execute Address to `0x0`, select **Download and run**, and press **Download**.

### 4.2 SPI-NOR Flash using NuWriter

1. Select Type: **SPI**, press **Re-Connect**.
2. Choose `rtthread.bin`, Image Type: **Loader**, Execute Address: `0x0`, and press **Program**.
3. Set Power-on setting to SPI-NOR booting and press Reset.

### 4.3 SPI-NAND Flash using NuWriter

#### Option A: Lightweight SPI-NAND Preloader (`preload/spinand_spl.bin`, Recommended)

1. Select Type: **SPINAND**, press **Re-Connect** (choose `NUC980DK63YC.ini` for G1 or `NUC980DK71YC.ini` for G2).
2. Program `preload/spinand_spl.bin` as Image Type **Loader** at Start Address `0x0` with Execute Address `0x03800000`.
3. Program `rtthread.bin` as Image Type **Data** at Start Address `0x200000` (inside `nand0`, leaving `nand1` at `0x800000` free for YAFFS2).
4. Set Power-on setting to SPI-NAND booting and press Reset.

#### Option B: U-Boot Chain (`uboot/`)

1. Select Type: **SPINAND**, press **Re-Connect**, then **Erase All**.
2. Program `uboot/u-boot-spl.bin` as **Loader** at Execute Address `0x200`.
3. Program `uboot/u-boot.bin` as **Data** at Start Address `0x100000`.
4. Program `rtthread.bin` as **Data** at Start Address `0x200000`.
5. Program `uboot/env.txt` as **Environment** at Start Address `0x80000`.
6. Set Power-on setting to SPI-NAND booting and press Reset.

## 5. Serial Console

Connect the Nuvoton Virtual COM Port (`UART0`) with **115200 8-N-1** to access the RT-Thread FinSH/MSH prompt (`msh />`).

## 6. Resources

- [NUC980 Technical Reference Manual](https://www.nuvoton.com/resource-download.jsp?tp_GUID=DA05-NUC980-1)
- [NUC980 NuWriter Tool](https://github.com/OpenNuvoton/NUC980_NuWriter)
- [Nuvoton Direct (NuMaker-IIoT-NUC980G1)](https://direct.nuvoton.com/en/numaker-iiot-nuc980g1)
- [Nuvoton Direct (NuMaker-IIoT-NUC980G2)](https://direct.nuvoton.com/en/numaker-iiot-nuc980g2)

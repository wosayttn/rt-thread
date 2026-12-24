# NuMaker-IIoT-NUC980G (G1 / G2)

## 1. Introduction

This BSP supports both **NuMaker-IIoT-NUC980G1** (64 MB DDR2) and **NuMaker-IIoT-NUC980G2** (128 MB DDR2) industrial IoT development platforms powered by the Nuvoton NUC980 ARM926EJ-S microprocessor running at 300 MHz. The two board variants share the same pinout and on-board peripherals and differ only in built-in DDR2 capacity, selectable via `menuconfig`:

- `Hardware Drivers Config` -> `On-board Peripheral Drivers` -> `Select NuMaker-IIoT-NUC980G Board Variant (DDR2 Size)`
  - `NuMaker-IIoT-NUC980G1 (NUC980DK63YC, 64MB DDR2)` (`BOARD_USING_NUC980G1`, default)
  - `NuMaker-IIoT-NUC980G2 (NUC980DK71YC, 128MB DDR2)` (`BOARD_USING_NUC980G2`)

### 1.1 Hardware Specifications

| Item | Specification |
| ---- | ------------- |
| MCU | NUC980DK63YC (G1, 64 MB DDR2) / NUC980DK71YC (G2, 128 MB DDR2), ARM926EJ-S LQFP128 |
| Operating Frequency | 300 MHz |
| On-chip Flash | N/A (external 1 Gbit SPI-NAND Flash `W25N01GVZE1G` over QSPI0) |
| On-chip SRAM | 64 MB (`0x04000000`, G1) / 128 MB (`0x08000000`, G2) embedded DDR2 SDRAM |
| Ethernet | 10/100 Mbps RMII0 (`EMAC0`, IP101GR PHY) |
| Interfaces | RJ45 Ethernet, USB 2.0 HS Host (`USB1`), USB 2.0 HS Device/Host (`USB0`), microSD (`SDH1`), 3.5 mm Audio (`NAU8822`), EBI, Arduino UNO, JTAG |

### 1.2 On-board Devices

| Device | Description | Status |
| ------ | ----------- | ------ |
| Ethernet PHY | `IP101GR` (`EMAC0` `e0` over RMII0/MDIO, lwIP v2.2.1) | Supported |
| SPI-NAND Flash | `W25N01GVZE1G` (1 Gbit, QSPI0 4-wire Quad, ONFI + YAFFS2 `/nand`) | Supported |
| SD Card | microSD slot (`SDH1`, `/sd0` ELMFAT) | Supported |
| Audio Codec | `NAU8822` (I2S + I2C0, MIC and earphone) | Supported |
| USB Device / Host | CherryUSB HSUSBD (`USB0`) + EHCI Host `/udisk` (`USB1` / `USB0`) | Supported |
| Crypto Engine | Hardware AES / SHA / RNG (`BSP_USING_CRYPTO`) | Supported |
| Buttons & LEDs | `KEY1` (`PE.10`), `KEY2` (`PE.12`), `LED_R` (`PB.13`), `LED_Y` (`PB.8`) | Supported |
| VCOM Console | `UART0` (`PF.11`/`PF.12`, 115200 8-N-1) | Supported |

## 2. Supported Toolchains

| Toolchain | Version | Linker Script |
| --------- | ------- | ------------- |
| Arm GCC | Arm GNU Toolchain 13.3.1 (RT-Thread Env v2.1+) | `linking_scripts/link.ld` (G1) / `link_g2.ld` (G2) |
| Keil MDK4 | Arm Compiler 5 (ArmCC 5.06, uVision Legacy `.uvproj`) | `linking_scripts/link.sct` (G1) / `link_g2.sct` (G2) |

Note: For Keil MDK4 development, install [NuMicro_ARM9_Device_Database_Keil](https://www.nuvoton.com/resource-download.jsp?tp_GUID=SW1820201207155701) and the J-Link / ICE driver.

## 3. Build Instructions

The default `.config` provides the minimal baseline (`UART0`, `PDMA`, `GPIO`, `PIN`, `MSH`). For the full feature set (SPI-NAND ONFI, SDIO `/sd0`, ROMFS `/`, EMAC0 lwIP v2.2.1, NAU8822, CherryUSB HSUSBD + EHCI Host, Crypto, RTC, Timer, PWM, SPI0, I2C, EBI, WDT), copy `demo.config` to `.config` and run `scons --pyconfig-silent`.

Using RT-Thread Env (Arm GCC):

```bash
scons -j16
```

Using Windows Env (Keil MDK4):

```bat
set RTT_CC=keil
scons --target=mdk4
```

## 4. Flashing & Serial Console

1. **SDRAM Download (NuWriter)**:
   - Connect the USB Boot port (`VID:PID 0416:5963`) and open [NUC980 NuWriter](https://github.com/OpenNuvoton/NUC980_NuWriter).
   - Select `NUC980DK63YC.ini` (G1) or `NUC980DK71YC.ini` (G2), choose Type `DDR/SRAM`, click **Re-Connect**, select `rtthread.bin`, set Execute Address `0x0`, select **Download and run**, and click **Download**.
2. **SPI-NAND Flash Programming (NuWriter)**:
   - **Option A — Lightweight 75 MHz Quad SPI-NAND Preloader (`preload/spinand_spl.bin`, Recommended)**:
     - Choose Type `SPINAND`, click **Re-Connect** (`NUC980DK63YC.ini` for G1 or `NUC980DK71YC.ini` for G2).
     - Program `preload/spinand_spl.bin` as Image Type `Loader` at Start Address `0x0` with Execute Address `0x03800000`.
     - Program `rtthread.bin` as Image Type `Data` at Start Address `0x200000` (inside `nand0`, leaving `nand1` at `0x800000` free for YAFFS2).
     - Set power-on DIP switch to SPI-NAND Boot and press Reset.
   - **Option B — U-Boot Chain (`uboot/`)**:
     - Program `uboot/u-boot-spl.bin` (`Loader`, Exec `0x200`), `uboot/u-boot.bin` (`Data`, Start `0x100000`), `rtthread.bin` (`Data`, Start `0x200000`), and `uboot/env.txt` (`Environment`, Start `0x80000`).
   - (For Nuvoton Cortex-M boards using Nu-Link, see [NuMicro ICP Programming Tool](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320200721113745).)
3. **Serial Console**:
   - Connect the Nuvoton Virtual COM Port (`UART0`) at **115200 8-N-1** to access the `msh />` shell.

## 5. Resources

- [NUC980 Technical Reference Manual](https://www.nuvoton.com/resource-download.jsp?tp_GUID=DA05-NUC980-1)
- [NUC980 NuWriter Tool](https://github.com/OpenNuvoton/NUC980_NuWriter)
- [Buy NuMaker-IIoT-NUC980G1 on Nuvoton Direct](https://direct.nuvoton.com/en/numaker-iiot-nuc980g1)
- [Buy NuMaker-IIoT-NUC980G2 on Nuvoton Direct](https://direct.nuvoton.com/en/numaker-iiot-nuc980g2)

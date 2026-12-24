# NuMaker-HMI-N9H30

## 1. Introduction

Nuvoton NuMaker-HMI-N9H30 is an HMI evaluation board powered by the Nuvoton N9H30 ARM926EJ-S microprocessor running up to 300 MHz. It integrates a TFT-LCD controller (up to 1024x768, 24-bit RGB), 2D graphics accelerator, dual 10/100 Mbps Ethernet MACs, USB 2.0 High-Speed Host/Device, and 64 MB embedded DDR memory in an MCP package.

### 1.1 Hardware Specifications

| Item | Specification |
| ---- | ------------- |
| MCU | N9H30F61IEC / N9H30F63IEC (32-bit ARM926EJ-S, LQFP216 MCP) |
| Operating Frequency | 300 MHz |
| On-chip Flash | N/A (external 32 MB SPI-NOR Flash W25Q256JVEQ) |
| On-chip SRAM | 64 MB embedded DDR SDRAM |
| Ethernet | Dual 10/100 Mbps RMII (IP101GR PHY) |
| Interfaces | 2x RJ45 Ethernet, USB 2.0 HS Host/Device, microSD slot, 3.5mm Audio jack, TFT-LCD & Touch connector, ICE connector |

### 1.2 On-board Devices

| Device | Description | Status |
| ------ | ----------- | ------ |
| Ethernet PHY | IP101GR (dual RMII) | Supported |
| Keypad | K1-K6 key matrix | Supported |
| LEDs | Indicator LED (PH.2) | Supported |
| TFT-LCD Panel | 7-inch 24-bit RGB (800x480 / 1024x600) | Supported |
| Touch Panel | 7-inch resistive (ADC) / capacitive (GT911/FT5446) | Supported |
| Audio Codec | NAU8822 (MIC & headphone) | Supported |
| USB Device | VCOM + Mass Storage | Supported |
| USB Host | Mass Storage | Supported |
| SPI NOR Flash | W25Q256JVEQ (32 MB, QSPI0) | Supported |
| Raw NAND Flash | W29N01HV (128 MB, FMI) | Supported |
| SD Card | microSD slot (SDH0) | Supported |

## 2. Supported Toolchains

| Toolchain | Version | Linker Script |
| --------- | ------- | ------------- |
| Arm GCC | Arm GNU Toolchain 13.3.1 (RT-Thread Env v2.1+) | `linking_scripts/link.ld` |
| Keil MDK4 | Arm Compiler 5 (ArmCC, uVision Legacy `.uvproj`) | `linking_scripts/link.sct` |

Note: For Keil MDK4 development, install [NuMicro_ARM9_Device_Database_Keil](https://www.nuvoton.com/resource-download.jsp?tp_GUID=SW1820201207155701) and `Nu-Link_Keil_Driver`.

## 3. Build Instructions

The default `.config` provides the minimal baseline (`UART0`, `GDMA`, `GPIO`, `PIN`, `MSH`). For the full feature set (TFT-LCD, Touch, SPI-NOR `/sf`, Raw NAND `/nand`, SDIO `/sd0`, ROMFS `/`, EMAC0 lwIP v2.2.1, NAU8822, CherryUSB), copy `demo.config` to `.config` and run `scons --pyconfig-silent`.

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
   - Connect USB to the NuWriter port and open [NuWriter](https://github.com/OpenNuvoton/NUC970_NuWriter).
   - Select the matching N9H30 part number, choose type `DDR/SRAM`, click **Re-Connect**, select `rtthread.bin`, set Execute Address `0x0`, choose **Download and run**, and click **Download**.
2. **SPI NOR Flash Programming (NuWriter)**:
   - Choose type `SPI`, click **Re-Connect**, select `rtthread.bin`, set Image Type `Loader` and Execute Address `0x0`, click **Program**, then set power-on boot switches `SW1` (`S0=OFF, S1=OFF`) to SPI NOR and reset the board.
   - (For Nuvoton Cortex-M boards using Nu-Link, see [NuMicro ICP Programming Tool](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320200721113745).)
3. **Raw NAND Flash Programming (NuWriter)**:
   - Choose type `NAND` and click **Re-Connect** (with `SW1`: `S0=ON, S1=ON` for USB Boot, `S6..S9=OFF`).
   - Program `preload/nand_spl.bin` as Image Type `Loader` at Start `0x0` with Execute Address `0x03800000`.
   - Program `rtthread.bin` as Image Type `Data` at Start `0x200000` (inside `nand0`, leaving `nand1` at `0x800000` free for YAFFS2).
   - Set `SW1` to NAND Boot (`S0=OFF, S1=ON`, keeping `S6..S9=OFF` for auto-detected 2KB + BCH T4) and reset the board.
4. **Serial Console**:
   - Connect the Nuvoton Virtual COM Port (`UART0`) at **115200 8-N-1** to access the `msh >` shell.

## 5. Resources

- [NuMaker-HMI-N9H30 User Manual & Quick Start Guide](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320210329155300)
- [NuMaker-HMI-N9H30 Schematic, PCB & Gerber File](https://www.nuvoton.com/resource-download.jsp?tp_GUID=HL1020201117191514)
- [NuWriter Tool](https://github.com/OpenNuvoton/NUC970_NuWriter)
- [Buy NuMaker-HMI-N9H30 on Nuvoton Direct](https://direct.nuvoton.com/en/numaker-hmi-n9h30)

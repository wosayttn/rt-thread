# NuMaker-HMI-N9H31

## 1. Introduction

Nuvoton NuMaker-HMI-N9H31 is an HMI evaluation board powered by the Nuvoton N9H31K51IFC ARM926EJ-S microprocessor running up to 300 MHz. It integrates a TFT-LCD controller (up to 1024x768, 24-bit RGB), 2D graphics accelerator, 10/100 Mbps Ethernet MAC, CAN 2.0B, USB 2.0 High-Speed Host/Device, and 32 MB embedded DDR memory in an LQFP128 MCP package.

### 1.1 Hardware Specifications

| Item | Specification |
| ---- | ------------- |
| MCU | N9H31K51IFC (32-bit ARM926EJ-S, LQFP128 MCP) |
| Operating Frequency | 300 MHz |
| On-chip Flash | N/A (external 32 MB SPI-NOR Flash W25Q256JVEIQ) |
| On-chip SRAM | 32 MB embedded DDR SDRAM |
| Ethernet | 10/100 Mbps RMII (IP101GR PHY) |
| Interfaces | RJ45 Ethernet, USB 2.0 HS Host/Device, CAN0, RS-232/RS-485, microSD slot, 3.5mm Audio jack, TFT-LCD5 & Touch connector, JTAG |

### 1.2 On-board Devices

| Device | Description | Status |
| ------ | ----------- | ------ |
| Ethernet PHY | IP101GR (RMII0) | Supported |
| Buttons | KEY1 (PI.9), KEY2 (PH.1) | Supported |
| LEDs | LED1 (PI.10), LED2 (PF.10) | Supported |
| TFT-LCD Panel | 5-inch / 7-inch 24-bit RGB (800x480 / 1024x600) | Supported |
| Touch Panel | Resistive (ADC) / Capacitive (GT911/FT5446) | Supported |
| Audio Codec | NAU8822 (headset jack) | Supported |
| USB Device | VCOM + Mass Storage | Supported |
| USB Host | Mass Storage | Supported |
| SPI NOR Flash | W25Q256JVEIQ (32 MB, QSPI0) | Supported |
| SD Card | microSD slot (SDH0) | Supported |

## 2. Supported Toolchains

| Toolchain | Version | Linker Script |
| --------- | ------- | ------------- |
| Arm GCC | Arm GNU Toolchain 13.3.1 (RT-Thread Env v2.1+) | `linking_scripts/link.ld` |
| Keil MDK4 | Arm Compiler 5 (ArmCC, uVision Legacy `.uvproj`) | `linking_scripts/link.sct` |

Note: For Keil MDK4 development, install [NuMicro_ARM9_Device_Database_Keil](https://www.nuvoton.com/resource-download.jsp?tp_GUID=SW1820201207155701) and `Nu-Link_Keil_Driver`.

## 3. Build Instructions

The default `.config` provides the minimal baseline (`UART0`, `GDMA`, `GPIO`, `PIN`, `MSH`). For the full feature set (TFT-LCD, Touch, SPI-NOR `/sf`, SDIO `/sd0`, ROMFS `/`, EMAC0 lwIP v2.2.1, NAU8822, CherryUSB), copy `demo.config` to `.config` and run `scons --pyconfig-silent`.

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
   - Select the `N9H31K51IFC` part number, choose type `DDR/SRAM`, click **Re-Connect**, select `rtthread.bin`, set Execute Address `0x0`, choose **Download and run**, and click **Download**.
2. **SPI NOR Flash Programming (NuWriter)**:
   - Choose type `SPI`, click **Re-Connect**, select `rtthread.bin`, set Image Type `Loader` and Execute Address `0x0`, click **Program**, then set power-on boot switches to SPI NOR and reset the board.
   - (For Nuvoton Cortex-M boards using Nu-Link, see [NuMicro ICP Programming Tool](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320200721113745).)
3. **Serial Console**:
   - Connect the Nuvoton Virtual COM Port (`UART0`) at **115200 8-N-1** to access the `msh >` shell.

## 5. Resources

- [NuMaker-HMI-N9H31 User Manual](https://www.nuvoton.com/export/resource-files/en-us--UM_NuMaker_HMI_N9H31_A1_A2_EN_Rev1.00.pdf)
- [NuMaker-HMI-N9H31-A1 Schematic, PCB & Resources (RTP)](https://www.nuvoton.com/board/numaker-hmi-n9h31-a1/)
- [NuMaker-HMI-N9H31-A2 Schematic, PCB & Resources (CTP)](https://www.nuvoton.com/board/numaker-hmi-n9h31-a2/)
- [Buy NuMaker-HMI-N9H31 on Nuvoton Direct](https://direct.nuvoton.com/)
- [NuWriter Tool](https://github.com/OpenNuvoton/NUC970_NuWriter)

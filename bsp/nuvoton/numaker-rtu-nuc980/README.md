# NuMaker-RTU-NUC980

## 1. Introduction

NuMaker-RTU-NUC980 (also known as Chili) is a compact 50 mm x 50 mm industrial RTU development platform powered by the Nuvoton **NUC980DR61YC** ARM926EJ-S microprocessor running at 300 MHz with 64 MB embedded DDR2 SDRAM in a 64-pin LQFP-EP package. It integrates 32 MB SPI-NOR Flash (`W25Q256FV`), USB 2.0 High-Speed Host/Device (`USB0`), CAN 2.0B (`CAN3`), RS-485 (`UART8`), hardware Crypto accelerator, and a 10/100 Mbps Ethernet RMII1 expansion interface (`EMAC1` with IP101GR PHY module).

### 1.1 Hardware Specifications

| Item | Specification |
| ---- | ------------- |
| MCU | NUC980DR61YC (32-bit ARM926EJ-S, LQFP64-EP) |
| Operating Frequency | 300 MHz |
| On-chip Flash | N/A (external 32 MB SPI-NOR Flash `W25Q256FV` over 2-wire QSPI0) |
| On-chip SRAM | 64 MB embedded DDR2 SDRAM (`0x00000000` - `0x03FFFFFF`) |
| Ethernet | 10/100 Mbps RMII1 (`EMAC1`, IP101GR PHY on CON1 extension header) |
| Interfaces | USB 2.0 HS Port 0 (Micro-USB Device CON4 / Type-A Host CON3, J4 ID jumper), CAN3, RS-485 (UART8), UART0 VCOM, UART4, SPI0, I2C1, JTAG1 |

### 1.2 On-board Devices

| Device | Description | Status |
| ------ | ----------- | ------ |
| SPI-NOR Flash | `W25Q256FV` (32 MB, QSPI0 2-wire Dual mode, `/sf` ELMFAT) | Supported |
| Ethernet PHY | `IP101GR` (`EMAC1` `e1` over RMII1/MDIO, lwIP v2.2.1) | Supported |
| USB 2.0 HS Port 0 | CherryUSB HSUSBD (CON4) / EHCI Host `/udisk` (CON3, short J4) | Supported |
| RS-485 | `SN65HVD11DR` (`UART8` AUD mode: PC12/PC13/PC14) | Supported |
| CAN Bus | `SN65HVD230` (`CAN3`: PA0/PA1) | Supported |
| Crypto Engine | Hardware AES / SHA / RNG (`BSP_USING_CRYPTO`) | Supported |
| LEDs & Button | `LED_G1` (`PC.3`), `LED_G2` (`PC.11`), `BUTTON` (`PC.15`) | Supported |
| VCOM Console | `NUC123` USB-to-UART0 (`PF.11`/`PF.12`, 115200 8-N-1) | Supported |

## 2. Supported Toolchains

| Toolchain | Version | Linker Script |
| --------- | ------- | ------------- |
| Arm GCC | Arm GNU Toolchain 13.3.1 (RT-Thread Env v2.1+) | `linking_scripts/link.ld` |
| Keil MDK4 | Arm Compiler 5 (ArmCC 5.06, uVision Legacy `.uvproj`) | `linking_scripts/link.sct` |

Note: For Keil MDK4 development, install [NuMicro_ARM9_Device_Database_Keil](https://www.nuvoton.com/resource-download.jsp?tp_GUID=SW1820201207155701) and the J-Link / ICE driver.

## 3. Build Instructions

The default `.config` provides the minimal baseline (`UART0`, `PDMA`, `GPIO`, `PIN`, `MSH`). For the full feature set (SPI-NOR FAL/ELMFAT, ROMFS, EMAC1 lwIP v2.2.1, CherryUSB, Crypto, RS-485, CAN3, SPI0, I2C1, Timer, WDT), copy `demo.config` to `.config` and run `scons --pyconfig-silent`.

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
   - Set `SW1` (`PG0=ON, PG1=ON`) for USB Boot (`VID:PID 0416:5963`), connect Micro-USB (`CON4`), and open [NUC980 NuWriter](https://github.com/OpenNuvoton/NUC980_NuWriter).
   - Select `NUC980DR61YC.ini`, choose Type `DDR/SRAM`, click **Re-Connect**, select `rtthread.bin`, set Execute Address `0x0`, select **Download and run**, and click **Download**.
2. **SPI-NOR Flash Programming (NuWriter)**:
   - Choose Type `SPI`, click **Re-Connect**, select `rtthread.bin`, set Image Type `Loader` and Execute Address `0x0`, and click **Program**.
   - Set `SW1` (`PG0=OFF, PG1=OFF`) for SPI-NOR Boot and press Reset (`SW3`).
   - (For Nuvoton Cortex-M boards using Nu-Link, see [NuMicro ICP Programming Tool](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320200721113745).)
3. **Serial Console**:
   - Connect the Nuvoton Virtual COM Port (`UART0`) at **115200 8-N-1** to access the `msh />` shell.

## 5. Resources

- [NuMaker-RTU-NUC980 Quick Start Guide](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320200623183237)
- [NuMaker-RTU-NUC980 Schematics](https://www.nuvoton.com/resource-download.jsp?tp_GUID=HL1020200508155209)
- [NUC980 Technical Reference Manual](https://www.nuvoton.com/resource-download.jsp?tp_GUID=DA05-NUC980-1)
- [NUC980 NuWriter Tool](https://github.com/OpenNuvoton/NUC980_NuWriter)
- [Buy NuMaker-RTU-NUC980 on Nuvoton Direct](https://direct.nuvoton.com/tw/numaker-rtu-nuc980)

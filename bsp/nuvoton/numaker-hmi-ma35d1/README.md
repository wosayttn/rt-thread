# NuMaker-HMI-MA35D1

## 1. Introduction

The NuMaker-HMI-MA35D1 is an evaluation kit for the Nuvoton NuMicro MA35D1 heterogeneous multi-core microprocessor series, consisting of a **NuMaker-SOM-MA35D16A81** SOM board, a **NuMaker-BASE-MA35D1B1** base board, and a 7-inch TFT-LCD daughter board. Powered by dual 64-bit Arm Cortex-A35 cores (up to 800 MHz, AArch64 SMP) and one 180 MHz Arm Cortex-M4 RTP core with 256 MB stacked DDR3L SDRAM, the kit integrates dual Gigabit Ethernet (RGMII), dual High-Speed USB 2.0, 16 GB eMMC, 512 MB Quad SPI-NAND, 1 GB Raw NAND, microSD/SD slot, dual CAN FD, NAU8822 audio codec, dual CCAP camera interfaces, and RGB888 display output.

![NuMaker-HMI-MA35D1](./figures/NuMaker-HMI-MA35D1.png)

| NuMaker-BASE-MA35D1B1 | NuMaker-SOM-MA35D16A81 | 7-inch LCD Panel |
| --------------------- | ---------------------- | ---------------- |
| ![NuMaker-BASE-MA35D1B1](./figures/NuMaker-BASE-MA35D1B1.png) | ![NuMaker-SOM-MA35D16A81](./figures/NuMaker-SOM-MA35D16A81.png) | ![LCD-Panel](./figures/LCD-Panel.png) |

### 1.1 Hardware Specifications

| Item | Specification |
| ---- | ------------- |
| MCU | MA35D16A887C (Dual 64-bit Arm Cortex-A35 AArch64 + 180 MHz Cortex-M4 RTP, BGA312 MCP) |
| Operating Frequency | Up to 800 MHz (Cortex-A35) / 180 MHz (Cortex-M4 RTP) |
| On-chip Flash | External 16 GB eMMC (SDH1), 512 MB Quad SPI-NAND (QSPI0), 1 GB Raw NAND (NFI) |
| On-chip SRAM | 384 KB internal SRAM + 256 MB stacked DDR3L SDRAM |
| Ethernet | Dual 10/100/1000 Mbps Gigabit Ethernet (RGMII0 & RGMII1) |
| Interfaces | 2x RJ45 GbE, 2x USB 2.0 HS (Host/Device + Host), SD2.0 slot, 2x CAN FD, 2x RS232, 2x RS485, 7-inch RGB LCD + Touch, 2x CCAP, Audio Jack, EBI |

### 1.2 On-board Devices

| Device | Description | Status |
| ------ | ----------- | ------ |
| DDR3L SDRAM | 256 MB stacked MCP memory (`0x80000000`) | Supported |
| Console UART | `UART0` (`PE.14`/`PE.15`) via on-board USB VCOM (`CON21`) | Supported |
| User LEDs | `PJ.14` (`LED_0`), `PJ.15` (`LED_1`) | Supported |
| Gigabit Ethernet | Dual RGMII (`GMAC0` `e0`, `GMAC1` `e1`, lwIP v2.2.1) | Supported |
| TFT-LCD Panel | 7-inch RGB888 (`1024x600` WSVGA / `800x480` WVGA over `DISP` + `EPWM1_CH1`) | Supported |
| Touch Panel | GT911 capacitive touch (`I2C5`) / internal ADC resistive touch | Supported |
| eMMC & SD Card | 16 GB eMMC (`SDH1`) and SD card slot (`SDH0`) | Supported |
| Quad SPI Flash | 512 MB SPI-NAND (`QSPI0`, `NU_PKG_USING_SPINAND`) / QSPI NOR (`SFUD`/`FAL`) | Supported |
| Raw NAND Flash | 1 GB Raw NAND (`NFI` hardware BCH ECC) | Supported |
| Audio Codec | NAU8822 (`I2S0` + `I2C2`, mic in & headphone/speaker out) | Supported |
| USB 2.0 HS | CherryUSB EHCI Host (`HSUSBH0`/`HSUSBH1`) & DWC2 HS Device (`HSUSBD`) | Supported |
| Buzzer | PWM piezo buzzer (`EPWM1_CH5`) | Supported |
| Camera Capture | Dual CMOS sensor ports (`CCAP0` + `I2C3`, `CCAP1` + `I2C4`) | Supported |
| CAN FD | Dual CAN FD transceivers (`CANFD1`, `CANFD3`) | Supported |
| RTP Sub-System | Cortex-M4 companion core (`BSP_USING_RTP`, `WHC`, `HWSEM`) | Supported |
| PMIC | Dialog DA9062 (`I2C0`) | Supported |

## 2. Supported Toolchains

| Toolchain | Version | Linker Script |
| --------- | ------- | ------------- |
| AArch64 Bare-Metal GCC | Arm GNU Toolchain `aarch64-none-elf-gcc` 10.3-2021.07+ (RT-Thread Env v2.1+) | `linking_scripts/link.ld` |

Note: This BSP executes natively in **64-bit AArch64** state (EL3/EL2 entry dropping cleanly to Secure EL1h with SMP CPU0 + CPU1 enabled). Set `RTT_EXEC_PATH` if `aarch64-none-elf-gcc` is installed in a custom location.

## 3. Build Instructions

The default `.config` provides a minimal AArch64 SMP baseline (`UART0`, `PDMA0`/`PDMA1`, `GPIO`, `PIN`, `MSH`, `RT_ALIGN_SIZE=64`). For the full showcase configuration (Dual GMAC lwIP v2.2.1, ROMFS `/`, SD/eMMC, SPI-NAND, Raw NAND, TFT-LCD + GT911 Touch, NAU8822 Audio, DA9062 PMIC, CherryUSB Host/Device, CAN FD, RTC, Timer, WDT, EADC, Crypto), copy `demo.config` to `.config` and regenerate `rtconfig.h` with `scons --pyconfig-silent`.

Ensure `packages/nuvoton-series-latest` links to the unified `nuvoton-series` SDK repository (do **not** run `pkgs --update`), then build with RT-Thread Env:

```bat
call C:\D\RTT\env-windows\tools\bin\env-init.bat
scons -j16
```

To build the full showcase configuration:

```bat
copy /Y demo.config .config
scons --pyconfig-silent
scons -j16
```

After building, `rtthread.elf` and `rtthread.bin` (load/entry address `0x80400000`) are generated in the BSP root directory.

## 4. Flashing & Serial Console

Set the **SW4** power-on boot DIP switch on `NuMaker-BASE-MA35D1B1` (`ON` = High, `OFF` = Low):

| Mode / Storage | **USB Boot / Burn** (`SW4`) | **Boot From Storage** (`SW4`) |
| -------------- | --------------------------- | ----------------------------- |
| **DDR Download & Run** | `SW4.1 (PG0)=ON`, `SW4.3 (PG2)=ON`, `SW4.4 (PG3)=ON`, others `OFF` | N/A (executes directly at `0x80400000`) |
| **eMMC (`SDH1`)** | `SW4.1=ON`, `SW4.3=ON`, `SW4.4=ON`, `SW4.7=ON`, `SW4.8=ON`, others `OFF` | `SW4.1=ON`, `SW4.3=ON`, `SW4.7=ON`, `SW4.8=ON`, others `OFF` |
| **SPI-NAND (`QSPI0`)** | `SW4.1=ON`, `SW4.3=ON`, `SW4.4=ON`, `SW4.7=ON`, others `OFF` | `SW4.1=ON`, `SW4.7=ON`, others `OFF` |
| **Raw NAND (`NFI`)** | `SW4.1=ON`, `SW4.3=ON`, `SW4.4=ON`, others `OFF` | `SW4.1=ON`, `SW4.4=ON`, others `OFF` |

1. **DDR Download & Run (`0x80400000`)**:
   - Connect USB0 (`CON13`) for NuWriter USB Boot (`0416:5963`) and USB VCOM (`CON21`) to the host PC.
   - Double-click (or run) `download_pynuwriter.bat` once, or directly run the one-click DDR script (which auto-downloads `PyNuWriter` on first run):
     ```bat
     nuwriter_scripts\download_pynuwriter.bat
     nuwriter_scripts\nuwriter_ddr_download_and_run.bat
     ```
   ![DDR Download](./figures/ddr.gif)
2. **Flash Programming (eMMC / SD / SPI-NAND / Raw NAND)**:
   - Program onboard eMMC: `nuwriter_scripts\nuwriter_emmc_programming.bat`
   - Program microSD card: `nuwriter_scripts\nuwriter_sd_programming.bat`
   - Program SPI-NAND: `nuwriter_scripts\nuwriter_spinand_programming.bat`
   - Program Raw NAND: `nuwriter_scripts\nuwriter_nand_programming.bat`
   - Switch `SW4` to the target **Boot From Storage** setting above and press Reset.
   - (For Nuvoton Cortex-M boards or RTP M4 sub-processor debug via Nu-Link, see [NuMicro ICP Programming Tool](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320200721113745).)
3. **Serial Console**:
   - Open the Nuvoton Virtual COM Port (`CON21`, `UART0`) at **115200 8-N-1** to access the RT-Thread `msh />` shell.
   ![Serial Setting](./figures/SerialSetting.png)

## 5. Resources

- [NuMaker-HMI-MA35D1 User Manual & Quick Start Guide](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG132022101900252882)
- [NuMaker-HMI-MA35D1 Schematic, PCB & Gerber File](https://www.nuvoton.com/resource-download.jsp?tp_GUID=HL102022102107140870)
- [NuMicro MA35D1 Series Datasheet](https://www.nuvoton.com/resource-download.jsp?tp_GUID=DA00-MA35D16)
- [PyNuWriter Programming Tool](https://github.com/wosayttn/PyNuWriter)
- [Buy NuMaker-HMI-MA35D1 on Nuvoton Direct](https://direct.nuvoton.com/en/numaker-hmi-ma35d1-s1)

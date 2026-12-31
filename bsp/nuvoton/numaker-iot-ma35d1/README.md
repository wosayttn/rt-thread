# NuMaker-IoT-MA35D1

## 1. Introduction

The NuMaker-IoT-MA35D1 is an IIoT gateway and connectivity evaluation board for the Nuvoton NuMicro MA35D1 heterogeneous multi-core microprocessor series, based on **MA35D16F987C** (LQFP216 MCP with 512 MB stacked DDR3L SDRAM; also compatible with 128 MB DDR2 LQFP216 **MA35D16F787C** variants). Powered by dual 64-bit Arm Cortex-A35 cores (up to 800 MHz, AArch64 SMP) and one 180 MHz Arm Cortex-M4 RTP core, the board integrates one Gigabit Ethernet port (RGMII0), one 10/100 Mbps Ethernet port (RMII1), dual High-Speed USB 2.0, 512 MB Quad SPI-NAND, 1 GB Raw NAND, MicroSD (SD3.0) slot, CAN FD, RS-232/RS-485, NAU8822 audio codec, CCAP camera header, and Raspberry Pi 40-pin / Arduino UNO expansion headers.

| NuMaker-IoT-MA35D1 (Front View) | NuMaker-IoT-MA35D1 (Back View) |
| ------------------------------- | ------------------------------ |
| ![NuMaker-IoT-MA35D1 Front](./figures/NuMaker-IoT-MA35D1_F.png) | ![NuMaker-IoT-MA35D1 Back](./figures/NuMaker-IoT-MA35D1_B.png) |

### 1.1 Hardware Specifications

| Item | Specification |
| ---- | ------------- |
| MCU | MA35D16F987C / MA35D16F787C (Dual 64-bit Arm Cortex-A35 AArch64 + 180 MHz Cortex-M4 RTP, LQFP216 MCP) |
| Operating Frequency | Up to 800 MHz (Cortex-A35) / 180 MHz (Cortex-M4 RTP) |
| On-chip Flash | External 512 MB Quad SPI-NAND (`QSPI0`, W25N04KW) & 1 GB Raw NAND (`NFI`, W29N08GV) |
| On-chip SRAM | 384 KB internal SRAM + 512 MB DDR3L / 128 MB DDR2 stacked SDRAM (`0x80000000`, auto-sized at boot) |
| Ethernet | 1x 10/100/1000 Mbps `RGMII0` (RTL8211FDI) + 1x 10/100 Mbps `RMII1` (RTL8201FI) |
| Interfaces | 2x RJ45 Ethernet, 2x USB 2.0 HS (Host/Device + Host), MicroSD (SD3.0), CAN FD, RS232, RS485, Audio Jack, CCAP, Raspberry Pi 40-pin & Arduino UNO headers |

### 1.2 On-board Devices

| Device | Description | Status |
| ------ | ----------- | ------ |
| DDR SDRAM | 512 MB DDR3L / 128 MB DDR2 MCP (`0x80000000`, runtime `nu_chipcfg_ddrsize()`, `RT_ALIGN_SIZE=64`) | Supported |
| Console UART | `UART0` (`PE.14`/`PE.15`) via on-board USB VCOM (`CON9`) | Supported |
| User LEDs & Keys | LEDs (`PN.6`, `PN.7`, `PN.10`) and Push Buttons (`PN.2`, `PN.3`, `PN.12`, `PN.13`) | Supported |
| Dual Ethernet | `GMAC0` RGMII (`e0`) + `GMAC1` RMII (`e1`) with lwIP v2.2.1 | Supported |
| MicroSD Slot | SD3.0 card slot (`SDH1` -> `/sd1`) | Supported |
| Quad SPI-NAND Flash | 512 MB SPI-NAND (`QSPI0`, W25N04KW, Dhara FTL -> `/spinand`; optional QSPI NOR -> `/spinor` via `SFUD`/`FAL`) | Supported |
| Raw NAND Flash | 1 GB Raw NAND (`NFI` HW BCH ECC, Dhara FTL -> `/rawnand`) | Supported |
| Audio Codec | NAU8822 (`I2S0` + `I2C1`, mic in & headphone/speaker out) | Supported |
| USB 2.0 HS | CherryUSB EHCI Host (`HSUSBH0`/`HSUSBH1` -> `/udisk`) & DWC2 HS Device (`HSUSBD`) | Supported |
| Camera Capture | CMOS sensor port (`CCAP0` + `I2C2`) | Supported |
| CAN FD | CAN FD transceiver (`CANFD1`) | Supported |
| Expansion Interfaces | `SPI0`/`SPI2`, `UART10`/`12`/`13`/`14`, `ADC0` (`ADC0_CH2`–`CH7`) on RPi/Arduino headers | Supported |
| RTP Sub-System | Cortex-M4 companion core (`BSP_USING_RTP`, `WHC`, `HWSEM`, see `../ma35-rtp`) | Supported |
| Security & Peripherals | Crypto/TRNG, RTC, Timer, WDT, GPIO/PIN | Supported |

## 2. Supported Toolchains

| Toolchain | Version | Linker Script |
| --------- | ------- | ------------- |
| AArch64 Bare-Metal GCC | Arm GNU Toolchain `aarch64-none-elf-gcc` **13.2.rel1** (RT-Thread Env v2.1+ SDK) | `linking_scripts/link.ld` |

Note: This BSP executes natively in **64-bit AArch64** state (EL3/EL2 entry dropping cleanly to Secure EL1h with SMP CPU0 + CPU1 enabled).

### 2.1 Toolchain Installation (Windows / RT-Thread Env)

**Option A — RT-Thread Env `sdk` Manager (Recommended)**

1. Open **RT-Thread Env** (`env-windows` v2.1+).
2. Clone the official [RT-Thread/sdk](https://github.com/RT-Thread/sdk) index into `%ENV_ROOT%\packages\sdk` if not already present:
   ```bat
   git clone --depth 1 https://github.com/RT-Thread/sdk.git "%ENV_ROOT%\packages\sdk"
   ```
3. Launch the SDK manager in Env:
   ```bat
   sdk
   ```
   Enable **`aarch64-none-elf-gcc toolchain`** (`v13.2.rel1`), save and exit. Env downloads and extracts the toolchain to:
   ```text
   %ENV_ROOT%\tools\scripts\packages\aarch64-none-elf-gcc-v13.2.rel1\bin
   ```
4. `rtconfig.py` automatically discovers `%ENV_ROOT%\tools\scripts\packages\aarch64-none-elf-gcc-v13.2.rel1\bin` via `sdk_list.json`—no extra environment variable is required.

**Option B — Manual / Offline Installation**

1. Download `arm-gnu-toolchain-13.2.rel1-mingw-w64-i686-aarch64-none-elf.zip` from [Arm GNU Toolchain Downloads](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) (or extract from the [RT-Thread/sdk](https://github.com/RT-Thread/sdk) URL).
2. Extract to a local folder and set `RTT_EXEC_PATH` (or add the `bin` folder to `PATH`):
   ```bat
   set RTT_EXEC_PATH=D:\Tools\arm-gnu-toolchain-13.2.rel1-mingw-w64-i686-aarch64-none-elf\bin
   ```
3. Verify the toolchain:
   ```bat
   aarch64-none-elf-gcc --version
   ```

## 3. Build Instructions

The `.config` and `demo.config` files provide the full AArch64 SMP configuration (`UART0`, Dual `GMAC` lwIP v2.2.1, ROMFS `/`, MicroSD `/sd1`, SPI-NAND `/spinand`, Raw NAND `/rawnand` via Dhara FTL, NAU8822 Audio, CherryUSB Host/Device, `CCAP0` Sensor0, `CANFD1`, SPI, UART, `ADC0`, RTC, Timer, WDT, Crypto).

Ensure `packages/nuvoton-series-latest` links to the unified `nuvoton-series` SDK repository (do **not** run `pkgs --update`), then build from RT-Thread Env:

```bash
scons -j16
```

To reset from `demo.config` and rebuild:

```bat
copy /Y demo.config .config
scons --pyconfig-silent
scons -j16
```

After building, `rtthread.elf` and `rtthread.bin` (load/entry address `0x80400000`) are generated in the BSP root directory.

## 4. Flashing & Serial Console

Set the **SW7** power-on boot DIP switch on `NuMaker-IoT-MA35D1` (`ON` = High, `OFF` = Low):

| Mode / Storage | **USB Boot / Burn** (`SW7`) | **Boot From Storage** (`SW7`) |
| -------------- | --------------------------- | ----------------------------- |
| **DDR Download & Run** | `SW7.1 (PG0)=ON`, `SW7.3 (PG2)=ON`, `SW7.4 (PG3)=ON`, others `OFF` | N/A (executes directly at `0x80400000`) |
| **SPI-NAND (`QSPI0`)** | `SW7.1=ON`, `SW7.3=ON`, `SW7.4=ON`, `SW7.7 (PG6)=ON`, others `OFF` | `SW7.1=ON`, `SW7.7=ON`, others `OFF` |
| **Raw NAND (`NFI`)** | `SW7.1=ON`, `SW7.3=ON`, `SW7.4=ON`, others `OFF` | `SW7.1=ON`, `SW7.4=ON`, others `OFF` |

1. **DDR Download & Run (`0x80400000`)**:
   - Connect HSUSB0 for NuWriter USB Boot (`VID:PID 0416:5963`) and USB VCOM (`CON9`) to the host PC.
   - Run the batch script matching your MCP DDR density (see `nuwriter_scripts/README.md`):
     ```bat
     nuwriter_scripts\nuwriter_ddr3_512mb_download_and_run.bat
     ```
     (or `nuwriter_scripts\nuwriter_ddr2_128mb_download_and_run.bat` for 128 MB DDR2 boards).
2. **Flash Programming (SPI-NAND / Raw NAND / MicroSD)**:
   - Program SPI-NAND: `nuwriter_scripts\nuwriter_spinand_programming.bat`
   - Program Raw NAND: `nuwriter_scripts\nuwriter_nand_programming.bat`
   - Program MicroSD: `nuwriter_scripts\nuwriter_sd_programming.bat`
   - Switch `SW7` to the target **Boot From Storage** setting above and press Reset.
3. **Serial Console**:
   - Open the Nuvoton Virtual COM Port (`CON9`, `UART0`) at **115200 8-N-1** to access the RT-Thread `msh />` shell.

## 5. Resources

- [NuMaker-IoT-MA35D1 User Manual & Quick Start Guide](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG132022101707255524)
- [NuMaker-IoT-MA35D1 Schematic, PCB & Gerber File](https://www.nuvoton.com/resource-download.jsp?tp_GUID=HL102022101207193137)
- [NuMicro MA35D1 Series Datasheet](https://www.nuvoton.com/resource-download.jsp?tp_GUID=DA00-MA35D16)
- [RT-Thread SDK Toolchain Index](https://github.com/RT-Thread/sdk)
- [MA35D1 NuWriter Programming Tool](https://github.com/OpenNuvoton/MA35D1_NuWriter)
- [PyNuWriter Programming Tool](https://github.com/wosayttn/PyNuWriter)
- [NuMicro ICP Programming Tool](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320200721113745)
- [Buy NuMaker-IoT-MA35D1 on Nuvoton Direct](https://direct.nuvoton.com/en/numaker-iot-ma35d1-a1)

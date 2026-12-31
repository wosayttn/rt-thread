# NuMaker-HMI-MA35D1

## 1. Introduction

The NuMaker-HMI-MA35D1 is an HMI and multimedia evaluation kit for the Nuvoton NuMicro MA35D1 heterogeneous multi-core microprocessor series, consisting of a **NuMaker-SOM-MA35D16A81** SOM board, a **NuMaker-BASE-MA35D1B1** base board, and a 7-inch TFT-LCD daughter board. Powered by dual 64-bit Arm Cortex-A35 cores (up to 800 MHz, AArch64 SMP) and one 180 MHz Arm Cortex-M4 RTP core with 256 MB stacked DDR3L SDRAM, the kit integrates dual Gigabit Ethernet (RGMII), dual High-Speed USB 2.0, 16 GB eMMC, 512 MB Quad SPI-NAND, 1 GB Raw NAND, microSD slot, dual CAN FD, NAU8822 audio codec, dual CCAP camera interfaces, hardware 2D graphics (GFX), hardware H.264/JPEG video decoder (VDE), and 24-bit RGB888 display output.

<p align="center">
  <img src="./figures/NuMaker-HMI-MA35D1.png" alt="NuMaker-HMI-MA35D1" width="460" />
</p>

<table align="center">
  <tr>
    <th align="center">NuMaker-BASE-MA35D1B1</th>
    <th align="center">NuMaker-SOM-MA35D16A81</th>
    <th align="center">7-inch LCD Panel</th>
  </tr>
  <tr>
    <td align="center" valign="middle"><img src="./figures/NuMaker-BASE-MA35D1B1.png" alt="NuMaker-BASE-MA35D1B1" width="340" /></td>
    <td align="center" valign="middle"><img src="./figures/NuMaker-SOM-MA35D16A81.png" alt="NuMaker-SOM-MA35D16A81" width="165" /></td>
    <td align="center" valign="middle"><img src="./figures/LCD-Panel.png" alt="LCD-Panel" width="330" /></td>
  </tr>
</table>

### 1.1 Hardware Specifications

| Item | Specification |
| ---- | ------------- |
| MCU | MA35D16A887C (Dual 64-bit Arm Cortex-A35 AArch64 + 180 MHz Cortex-M4 RTP, BGA312 MCP) |
| Operating Frequency | Up to 800 MHz (Cortex-A35) / 180 MHz (Cortex-M4 RTP) |
| On-chip Flash | External 16 GB eMMC (`SDH1`), 512 MB Quad SPI-NAND (`QSPI0`, W25N04KW), 1 GB Raw NAND (`NFI`, W29N08GV) |
| On-chip SRAM | 384 KB internal SRAM + 256 MB stacked DDR3L SDRAM (`0x80000000`) |
| Ethernet | Dual 10/100/1000 Mbps Gigabit Ethernet (`RGMII0` & `RGMII1`) |
| Interfaces | 2x RJ45 GbE, 2x USB 2.0 HS (Host/Device + Host), microSD slot, 2x CAN FD, 2x RS232, 2x RS485, 7-inch RGB888 LCD + Touch, 2x CCAP, Audio Jack, EBI |

### 1.2 On-board Devices

| Device | Description | Status |
| ------ | ----------- | ------ |
| DDR3L SDRAM | 256 MB stacked MCP memory (`0x80000000`, `RT_ALIGN_SIZE=64`) | Supported |
| Console UART | `UART0` (`PE.14`/`PE.15`) via on-board USB VCOM (`CON21`) | Supported |
| User LEDs | `PJ.14` (`LED_0`), `PJ.15` (`LED_1`) | Supported |
| Gigabit Ethernet | Dual RGMII (`GMAC0` `e0`, `GMAC1` `e1`, lwIP v2.2.1 with HW checksum) | Supported |
| TFT-LCD Panel | 7-inch RGB888 (`1024x600` WSVGA / `800x480` WVGA via `DISP` + `EPWM1_CH1`) | Supported |
| Touch Panel | Internal ADC resistive touch (`BOARD_USING_ADCTOUCH`) / GT911 capacitive touch (`I2C5`) | Supported |
| 2D Graphics (GFX) | Hardware 2D accelerator (`BSP_USING_GFX`, `nu_gfx_demo` / `nu_gfx_2dop_demo`) | Supported |
| Video Decoder (VDE) | Hardware H.264/JPEG decoder (`BSP_USING_VDE`, `nu_vde_demo`, RTSP/RTP H.264+G.711 player, NvtMedia) | Supported |
| Dual Camera Capture | Dual CMOS sensor ports (`CCAP0` + `I2C3`, `CCAP1` + `I2C4`, dual HM1055 `nu_ccap_demo`) | Supported |
| eMMC & microSD | 16 GB eMMC (`SDH1` -> `/sd1`) and microSD slot (`SDH0` -> `/sd0`) | Supported |
| Quad SPI-NAND Flash | 512 MB SPI-NAND (`QSPI0`, W25N04KW, Dhara FTL -> `/spinand`; optional QSPI NOR -> `/spinor` via `SFUD`/`FAL`) | Supported |
| Raw NAND Flash | 1 GB Raw NAND (`NFI` HW BCH ECC, Dhara FTL -> `/rawnand`) | Supported |
| Audio Codec | NAU8822 (`I2S0` + `I2C2`, mic in & headphone/speaker out) | Supported |
| USB 2.0 HS | CherryUSB EHCI Host (`HSUSBH0`/`HSUSBH1` -> `/udisk`) & DWC2 HS Device (`HSUSBD`) | Supported |
| Buzzer | PWM piezo buzzer (`EPWM1_CH5`) | Supported |
| CAN FD | Dual CAN FD transceivers (`CANFD1`, `CANFD3`) | Supported |
| PMIC | Dialog DA9062 (`I2C0`) | Supported |
| RTP Sub-System | Cortex-M4 companion core (`BSP_USING_RTP`, `WHC`, `HWSEM`, see `../ma35-rtp`) | Supported |
| Security & Peripherals | Crypto/TRNG, RTC, Timer, WDT, EADC, SPI, I2C, UART | Supported |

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

The `.config` and `demo.config` files provide the full AArch64 SMP showcase configuration (`UART0`, Dual `GMAC` lwIP v2.2.1, ROMFS `/`, microSD `/sd0`, eMMC `/sd1`, SPI-NAND `/spinand`, Raw NAND `/rawnand` via Dhara FTL, 7-inch WSVGA TFT-LCD + ADC Touch, `GFX`, `VDE`, RTSP/RTP H.264+G.711 multimedia player, NvtMedia, Dual `CCAP` HM1055 preview, NAU8822 Audio, DA9062 PMIC, CherryUSB Host/Device, Dual CAN FD, SMP & Wormhole demos, RTC, Timer, WDT, EADC, Crypto). For RGB-to-LVDS/HDMI/MIPI/eDP display converter daughter boards, use `demo_displib.config`.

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

Set the **SW4** power-on boot DIP switch on `NuMaker-BASE-MA35D1B1` (`ON` = High, `OFF` = Low):

| Mode / Storage | **USB Boot / Burn** (`SW4`) | **Boot From Storage** (`SW4`) |
| -------------- | --------------------------- | ----------------------------- |
| **DDR Download & Run** | `SW4.1 (PG0)=ON`, `SW4.3 (PG2)=ON`, `SW4.4 (PG3)=ON`, others `OFF` | N/A (executes directly at `0x80400000`) |
| **eMMC (`SDH1`)** | `SW4.1=ON`, `SW4.3=ON`, `SW4.4=ON`, `SW4.7=ON`, `SW4.8=ON`, others `OFF` | `SW4.1=ON`, `SW4.3=ON`, `SW4.7=ON`, `SW4.8=ON`, others `OFF` |
| **SPI-NAND (`QSPI0`)** | `SW4.1=ON`, `SW4.3=ON`, `SW4.4=ON`, `SW4.7=ON`, others `OFF` | `SW4.1=ON`, `SW4.7=ON`, others `OFF` |
| **Raw NAND (`NFI`)** | `SW4.1=ON`, `SW4.3=ON`, `SW4.4=ON`, others `OFF` | `SW4.1=ON`, `SW4.4=ON`, others `OFF` |

1. **DDR Download & Run (`0x80400000`)**:
   - Connect USB0 (`CON13`) for NuWriter USB Boot (`VID:PID 0416:5963`) and USB VCOM (`CON21`) to the host PC.
   - Run the one-click PyNuWriter DDR script (auto-downloads `PyNuWriter` on first run; see `nuwriter_scripts/README.md`):
     ```bat
     nuwriter_scripts\nuwriter_ddr_download_and_run.bat
     ```
2. **Flash Programming (eMMC / microSD / SPI-NAND / Raw NAND)**:
   - Program onboard eMMC: `nuwriter_scripts\nuwriter_emmc_programming.bat`
   - Program microSD card: `nuwriter_scripts\nuwriter_sd_programming.bat`
   - Program SPI-NAND: `nuwriter_scripts\nuwriter_spinand_programming.bat`
   - Program Raw NAND: `nuwriter_scripts\nuwriter_nand_programming.bat`
   - Offline FATFS / Dhara filesystem image packing & flashing scripts are also provided under `nuwriter_scripts\mkfat\` (see `nuwriter_scripts/mkfat/README.md`).
   - Switch `SW4` to the target **Boot From Storage** setting above and press Reset.
3. **Serial Console**:
   - Open the Nuvoton Virtual COM Port (`CON21`, `UART0`) at **115200 8-N-1** to access the RT-Thread `msh />` shell.

## 5. Resources

- [NuMaker-HMI-MA35D1 User Manual & Quick Start Guide](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG132022101900252882)
- [NuMaker-HMI-MA35D1 Schematic, PCB & Gerber File](https://www.nuvoton.com/resource-download.jsp?tp_GUID=HL102022102107140870)
- [NuMicro MA35D1 Series Datasheet](https://www.nuvoton.com/resource-download.jsp?tp_GUID=DA00-MA35D16)
- [RT-Thread SDK Toolchain Index](https://github.com/RT-Thread/sdk)
- [PyNuWriter Programming Tool](https://github.com/wosayttn/PyNuWriter)
- [NuMicro ICP Programming Tool](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320200721113745)
- [Buy NuMaker-HMI-MA35D1 on Nuvoton Direct](https://direct.nuvoton.com/en/numaker-hmi-ma35d1-s1)

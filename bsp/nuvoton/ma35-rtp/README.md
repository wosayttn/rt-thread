# MA35-RTP

## 1. Introduction

MA35-RTP is the RT-Thread BSP for the **180 MHz Arm Cortex-M4F Real-Time Processor (RTP)** companion sub-core integrated inside the Nuvoton **NuMicro MA35D1** heterogeneous multi-core microprocessor series (used alongside the dual 64-bit Cortex-A35 host BSPs `numaker-hmi-ma35d1` and `numaker-iot-ma35d1`). The Cortex-A35 host loads `rtthread.bin` into the RTP execution space starting at `0x00000000` (128 KB RTP SRAM0 + 3968 KB shared DDR window), assigns dedicated RTP peripherals via SSPCC, and releases the Cortex-M4F core from reset.

### 1.1 Hardware Specifications

| Item | Specification |
| ---- | ------------- |
| MCU | NuMicro MA35D1 RTP Sub-System (32-bit Arm Cortex-M4F companion core) |
| Operating Frequency | 180 MHz |
| On-chip Flash | N/A (firmware loaded to `0x00000000` by Cortex-A35 host from storage or DDR) |
| On-chip SRAM | 128 KB RTP SRAM0 + 3968 KB shared DDR (`0x00000000`–`0x003FFFFF`, 4096 KB total) |
| Interfaces | `UART16` console (`PK.0`–`PK.3`), `PDMA2`/`PDMA3`, `TMR2`/`TMR3`, `GPIO`, `WHC0` (IPC), `HWSEM0` (Hardware Semaphore) |

### 1.2 On-board Devices

| Device | Description | Status |
| ------ | ----------- | ------ |
| Console UART | `UART16` (`PK.0`–`PK.3`, 115200 8-N-1) | Supported |
| User LED | `PJ.15` (`LED_1`, assigned to RTP realm by host `nu_rtp_sspcc_setup()`) | Supported |
| PDMA | `PDMA2` & `PDMA3` DMA controllers | Supported |
| Wormhole Controller | `WHC0` (Cortex-A35 <-> Cortex-M4 inter-processor messaging) | Supported |
| Hardware Semaphore | `HWSEM0` (Cortex-A35 <-> Cortex-M4 hardware synchronization) | Supported |
| GPIO / PIN | Standard RT-Thread PIN driver (`RT_USING_PIN`) | Supported |

## 2. Supported Toolchains

| Toolchain | Version | Linker Script |
| --------- | ------- | ------------- |
| Arm GCC | Arm GNU Toolchain `arm-none-eabi-gcc` 13.3.1 (RT-Thread Env v2.1+) | `linking_scripts/subm.ld` |
| Keil MDK5 | Keil MDK-ARM uVision 5 (`template.uvprojx` / `project.uvprojx`) | Built-in scatter config |

Note: For Keil MDK5 SWD debugging via Nu-Link, install `Nu-Link_Keil_Driver`.

## 3. Build Instructions

The default `.config` enables the RTP baseline (`UART16`, `PDMA2`/`PDMA3`, `GPIO`, `WHC0`, `HWSEM0`, `MSH`).

Ensure `packages/nuvoton-series-latest` links to the unified `nuvoton-series` SDK repository (do **not** run `pkgs --update`), then build from RT-Thread Env:

Using Arm GCC:

```bash
scons -j16
```

Using Windows Env (Keil MDK5):

```bat
set RTT_CC=keil
scons --target=mdk5
```

After building, `rtthread.elf` and `rtthread.bin` (linked at `0x00000000`) are generated in the BSP root directory.

## 4. Loading & Serial Console

1. **Booting RTP from the Cortex-A35 Host (`BSP_USING_RTP`)**:
   - Place the compiled `rtthread.bin` on a storage medium accessible to the Cortex-A35 host (e.g., `/sd0`, `/sd1`, `/udisk`, `/nand`, or `/nfi`).
   - On the Cortex-A35 host BSP (`numaker-hmi-ma35d1` or `numaker-iot-ma35d1`), ensure `nu_rtp_sspcc_setup()` assigns `UART16`, `TMR2`/`TMR3`, `PDMA2`/`PDMA3`, and `PJ.15` to the RTP realm, then run in the A35 `msh />` console:
     ```text
     nu_rtp_load_run /sd0/rtthread.bin
     ```
   - Use `nu_rtp_stop` and `nu_rtp_start` on the A35 host console to halt or restart the Cortex-M4 RTP core.
2. **Optional SWD Debug**:
   - For direct Cortex-M4 SWD debugging via Nu-Link and Keil MDK5, see [NuMicro ICP Programming Tool](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320200721113745).
3. **Serial Console**:
   - Connect a USB-to-UART adapter to `UART16` (`PK.2` RXD / `PK.3` TXD) at **115200 8-N-1** to observe RTP logs (`Hello! MA35-RTP.`) and access the RTP `msh />` shell.

## 5. Resources

- [NuMicro MA35D1 Series Datasheet](https://www.nuvoton.com/resource-download.jsp?tp_GUID=DA00-MA35D16)
- [NuMaker-HMI-MA35D1 Host BSP README](../numaker-hmi-ma35d1/README.md)
- [NuMaker-IoT-MA35D1 Host BSP README](../numaker-iot-ma35d1/README.md)
- [NuMaker-HMI-MA35D1 User Manual & Quick Start Guide](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG132022101900252882)
- [NuMaker-IoT-MA35D1 User Manual & Quick Start Guide](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG132022101707255524)
- [NuMicro ICP Programming Tool](https://www.nuvoton.com/resource-download.jsp?tp_GUID=UG1320200721113745)
- [Buy NuMaker-HMI-MA35D1 on Nuvoton Direct](https://direct.nuvoton.com/en/numaker-hmi-ma35d1-s1)
- [Buy NuMaker-IoT-MA35D1 on Nuvoton Direct](https://direct.nuvoton.com/en/numaker-iot-ma35d1-a1)

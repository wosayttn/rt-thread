/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"
#include "NuMicro.h"
#include "drv_sys.h"
#include <rthw.h>
#include <rtthread.h>
#include <stdio.h>
#include <stdlib.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.sys"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define DEF_RAISING_CPU_FREQUENCY
#define REG_SYS_CHIPCFG         (SYS_BASE + 0x1F4UL)

#if defined(BSP_USING_PMIC)
    #if defined(SOC_SERIES_MA35D1)
        //#define DEF_RAISING_CPU_FREQUENCY_1GHZ
    #endif
    #define DEF_RAISING_CPU_VOLTAGE
#endif

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/

/* Static Variables ----------------------------------------------------------*/
static const char *szBootFromTypeName[] =
{
    "QSPI0_NOR",
    "QSPI0_NAND",
    "SD_eMMC0",
    "SD_eMMC1",
    "RAW_NAND",
    "USBD",
    "USBH0",
    "USBH1",
    "Invalid"
};
#define BOOTFROMTYPE_SIZE       (sizeof(szBootFromTypeName) / sizeof(szBootFromTypeName[0]))

static const char *szClockName[] =
{
    "HXT",
    "LXT",
    "N/A",
    "LIRC",
    "HIRC",
    "N/A",
    "CAPLL",
    "N/A",
    "DDRPLL",
    "EPLL",
    "APLL",
    "VPLL"
};
#define CLOCKNAME_SIZE          (sizeof(szClockName) / sizeof(szClockName[0]))

/* Functions Implementation --------------------------------------------------*/
void machine_shutdown(void)
{
    rt_kprintf("machine_shutdown...\n");
    rt_hw_interrupt_disable();

    while (1);
}

void machine_reset(void)
{
    rt_kprintf("machine_reset...\n");
    rt_hw_interrupt_disable();

#if defined(BSP_USING_SSMCC)
    SSMCC_CloseChannels();
#endif

    SYS->IPRST0 = SYS_IPRST0_CHIPRST_Msk;
    SYS->IPRST0 = 0;
    while (1);
}

int reboot(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);
    machine_reset();
    return 0;
}
MSH_CMD_EXPORT(reboot, Reboot System);

void nu_sys_ip_reset(uint32_t u32ModuleIndex)
{
    SYS_ResetModule(u32ModuleIndex);
}

E_SYS_USB0_ID nu_sys_usb0_role(void)
{
    return ((SYS->MISCISR & SYS_MISCISR_USB0IDSTS_Msk) != 0U) ? USB0_ID_HOST : USB0_ID_DEVICE;
}

void nu_sys_check_register(S_NU_REG *psNuReg)
{
    if (psNuReg == RT_NULL)
        return;

    while (psNuReg->vu32RegAddr != 0)
    {
        vu32 vc32RegValue = *((vu32 *)(rt_ubase_t)psNuReg->vu32RegAddr);
        vu32 vc32BMValue = vc32RegValue & psNuReg->vu32BitMask;
        rt_kprintf("[%3s] %32s(0x%08x) %24s(0x%08x): 0x%08x(AndBitMask:0x%08x)\n",
                   (psNuReg->vu32Value == vc32BMValue) ? "Ok" : "!OK",
                   psNuReg->szVName,
                   psNuReg->vu32Value,
                   psNuReg->szRegName,
                   psNuReg->vu32RegAddr,
                   vc32RegValue,
                   vc32BMValue);
        psNuReg++;
    }
}

int nu_tempsen_get_value(double *pfTemperture)
{
    rt_tick_t begin_tick = rt_tick_get();

    SYS->TSENSRFCR &= ~SYS_TSENSRFCR_PD_Msk; // Disable power down, don't wait, takes double conv time (350ms * 2)

    // Wait valid bit set
    while ((SYS->TSENSRFCR & SYS_TSENSRFCR_DATAVALID_Msk) == 0)
    {
        // 700 ms after clear pd bit. other conversion takes 350 ms
        if (rt_tick_get() > (500 + begin_tick))
        {
            return -1;
        }
    }

    *pfTemperture = (double)((SYS->TSENSRFCR & 0x0FFF0000) >> 16) * 274.3531 / 4096.0 - 93.3332;

    // Clear Valid bit
    SYS->TSENSRFCR = SYS_TSENSRFCR_DATAVALID_Msk;

    return 0;
}

void nu_tempsen_hook(void)
{
    static rt_tick_t last_tick = 0;

    if ((last_tick + 5000) < rt_tick_get())
    {
        double temp;
        if (nu_tempsen_get_value(&temp) == 0)
        {
            char sztmp[32];
            snprintf(sztmp, sizeof(sztmp), "Temperature: %.1f\n", temp);
            LOG_I("%s", sztmp);
            last_tick = rt_tick_get();
        }
    }
}

static int nu_tempsen_go(void)
{
    rt_err_t err = rt_thread_idle_sethook(nu_tempsen_hook);

    if (err != RT_EOK)
    {
        LOG_E("set %s idle hook failed!", __func__);
        return -1;
    }

    return 0;
}
MSH_CMD_EXPORT(nu_tempsen_go, start temperature sensor monitor);

uint32_t nu_chipcfg_ddrsize(void)
{
    uint32_t u32DramSize = 0;
    uint32_t u32ChipCfg = (*((vu32 *)(rt_ubase_t)REG_SYS_CHIPCFG) & 0xF0000U) >> 16;

    if (u32ChipCfg != 0)
    {
        /* New rule:
         * 0000 = Non MCP, 0001 = 16 MB, 0010 = 32 MB, 0011 = 64 MB,
         * 0100 = 128 MB, 0101 = 256 MB, 0110 = 512 MB, 0111 = 1024 MB, 1000 = 2048 MB
         */
        switch (u32ChipCfg)
        {
        case 7:
            u32ChipCfg = 4;
            break;
        case 8:
            u32ChipCfg = 5;
            break;
        case 9:
            u32ChipCfg = 6;
            break;
        default:
            break;
        }

        u32DramSize = (1UL << (3U + u32ChipCfg)) << 20;
    }

    return u32DramSize;
}

void nu_sys_dump(void)
{
    LOG_I("Boot from: %s", szBootFromTypeName[nu_get_bootfrom_source()]);
}

void nu_chipcfg_dump(void)
{
    uint32_t u32ChipCfg = *((vu32 *)(rt_ubase_t)REG_SYS_CHIPCFG);
    uint32_t u32ChipCfg_DDRSize = nu_chipcfg_ddrsize();
    uint32_t u32ChipCfg_DDRType = ((u32ChipCfg & 0x8000U) >> 15);

    LOG_I("CHIPCFG: 0x%08x ", u32ChipCfg);
    LOG_I("DDR SDRAM Size: %u MB", u32ChipCfg_DDRSize >> 20);
    LOG_I("MCP DDR TYPE: %s", u32ChipCfg_DDRSize ? (u32ChipCfg_DDRType ? "DDR2" : "DDR3/3L") : "Unknown");

    nu_sys_dump();
}

void nu_clock_dump(void)
{
    LOG_I("HXT: %u Hz", CLK_GetHXTFreq());
    LOG_I("LXT: %u Hz", CLK_GetLXTFreq());
    LOG_I("CAPLL: %u Hz(OpMode=%u)", CLK_GetPLLClockFreq(CAPLL),   CLK_GetPLLOpMode(CAPLL));
    LOG_I("DDRPLL: %u Hz(OpMode=%u)", CLK_GetPLLClockFreq(DDRPLL), CLK_GetPLLOpMode(DDRPLL));
    LOG_I("APLL: %u Hz(OpMode=%u)", CLK_GetPLLClockFreq(APLL),     CLK_GetPLLOpMode(APLL));
    LOG_I("EPLL: %u Hz(OpMode=%u)", CLK_GetPLLClockFreq(EPLL),     CLK_GetPLLOpMode(EPLL));
    LOG_I("VPLL: %u Hz(OpMode=%u)", CLK_GetPLLClockFreq(VPLL),     CLK_GetPLLOpMode(VPLL));

    LOG_I("M4-CPU: %u Hz", CLK_GetCPUFreq());
    LOG_I("SYSCLK0: %u Hz", CLK_GetSYSCLK0Freq());
    LOG_I("SYSCLK1: %u Hz", CLK_GetSYSCLK1Freq());
    LOG_I("HCLK0: %u Hz", CLK_GetHCLK0Freq());
    LOG_I("HCLK1: %u Hz", CLK_GetHCLK1Freq());
    LOG_I("HCLK2: %u Hz", CLK_GetHCLK2Freq());
    LOG_I("HCLK3: %u Hz", CLK_GetHCLK3Freq());
    LOG_I("PCLK0: %u Hz", CLK_GetPCLK0Freq());
    LOG_I("PCLK1: %u Hz", CLK_GetPCLK1Freq());
    LOG_I("PCLK2: %u Hz", CLK_GetPCLK2Freq());
    LOG_I("PCLK3: %u Hz", CLK_GetPCLK3Freq());
    LOG_I("PCLK4: %u Hz", CLK_GetPCLK4Freq());
}

void nu_clock_isready(void)
{
    uint32_t u32IsReady, i;
    for (i = 0; i < CLOCKNAME_SIZE; i++)
    {
        if (i == 5 || i == 7 || i == 2) continue;
        u32IsReady = CLK_WaitClockReady(1UL << i);
        LOG_I("%s: %s", szClockName[i], (u32IsReady == 1) ? "[Stable]" : "[Unstable]");
    }
}

extern uint32_t ma35d1_set_cpu_voltage(uint32_t sys_clk, uint32_t u32Vol);
void nu_clock_raise(void)
{
    uint32_t u32PllRefClk;

    /* Enable HXT, LXT */
    CLK->PWRCTL |= (CLK_PWRCTL_HXTEN_Msk | CLK_PWRCTL_HIRCEN_Msk);
    if (CLK->STATUS & CLK_STATUS_HXTSTB_Msk)     // Check Ready
    {
        u32PllRefClk = __HXT;
    }
    else if (CLK->STATUS & CLK_STATUS_HIRCSTB_Msk)      // Check Ready
    {
        u32PllRefClk = __HIRC;  // HXT_CHECK_FAIL
    }
    else
    {
        return;
    }

    /* Park SYSCLK0 on SYSPLL while reprogramming EPLL */
    CLK->CLKSEL0 = (CLK->CLKSEL0 & (~CLK_CLKSEL0_SYSCK0SEL_Msk)) | CLK_CLKSEL0_SYSCK0SEL_SYSPLL;

    CLK_SetPLLFreq(APLL, PLL_OPMODE_INTEGER, u32PllRefClk, 144000000ul);
    CLK_SetPLLFreq(EPLL, PLL_OPMODE_INTEGER, u32PllRefClk, 500000000ul);

    /* Waiting clock ready */
    CLK_WaitClockReady(CLK_STATUS_APLLSTB_Msk | CLK_STATUS_EPLLSTB_Msk);

    /* Switch SYSCLK0 (VDEC / AXI0) to EPLL/2 = 250 MHz */
    CLK->CLKSEL0 = (CLK->CLKSEL0 & (~CLK_CLKSEL0_SYSCK0SEL_Msk)) | CLK_CLKSEL0_SYSCK0SEL_EPLL_DIV2;

#if defined(DEF_RAISING_CPU_FREQUENCY)
    /* Switch clock source of CA35 to DDRPLL before raising CA-PLL */
    CLK->CLKSEL0 = (CLK->CLKSEL0 & (~CLK_CLKSEL0_CA35CKSEL_Msk)) | CLK_CLKSEL0_CA35CKSEL_DDRPLL;
#if defined(DEF_RAISING_CPU_VOLTAGE) && defined(DEF_RAISING_CPU_FREQUENCY_1GHZ)
    if (ma35d1_set_cpu_voltage(CLK_GetPLLClockFreq(SYSPLL), 0x64))  //1.30v
    {
        CLK_SetPLLFreq(CAPLL, PLL_OPMODE_INTEGER, u32PllRefClk, 1000000000ul);
    }
    else
#endif
    {
#if defined(DEF_RAISING_CPU_VOLTAGE)
        ma35d1_set_cpu_voltage(CLK_GetPLLClockFreq(SYSPLL), 0x60);  //1.26v
#endif

        CLK_SetPLLFreq(CAPLL, PLL_OPMODE_INTEGER, u32PllRefClk, BSP_CAPLL_FREQUENCY);
    }

    /* Waiting clock ready */
    CLK_WaitClockReady(CLK_STATUS_CAPLLSTB_Msk);

    /* Switch clock source of CA35 to CA-PLL after raising */
    CLK->CLKSEL0 = (CLK->CLKSEL0 & (~CLK_CLKSEL0_CA35CKSEL_Msk)) | CLK_CLKSEL0_CA35CKSEL_CAPLL;
#endif
}

E_POR_BOOTSRC nu_get_bootfrom_source(void)
{
    uint32_t u32PWRON = (uint32_t)SYS->PWRONOTP;
    uint32_t u32BTSRCSEL, u32MISCCFG, u32NPAGESEL;
    E_POR_BOOTSRC ret = evBootFrom_Invalid;

    if ((u32PWRON & SYS_PWRONOTP_PWRONSRC_Msk) == SYS_PWRONOTP_PWRONSRC_Msk) // Using SYS_PWRONOTP
    {
        u32BTSRCSEL = (u32PWRON & SYS_PWRONOTP_BTSRCSEL_Msk) >> SYS_PWRONOTP_BTSRCSEL_Pos;
        u32MISCCFG = (u32PWRON & SYS_PWRONOTP_MISCCFG_Msk) >> SYS_PWRONOTP_MISCCFG_Pos;
        u32NPAGESEL = (u32PWRON & SYS_PWRONOTP_NPAGESEL_Msk) >> SYS_PWRONOTP_NPAGESEL_Pos;
    }
    else
    {
        // Using SYS_PWRONPIN
        uint32_t u32PWRONPIN = (uint32_t)SYS->PWRONPIN;
        u32BTSRCSEL = (u32PWRONPIN & SYS_PWRONPIN_BTSRCSEL_Msk) >> SYS_PWRONPIN_BTSRCSEL_Pos;
        u32MISCCFG = (u32PWRONPIN & SYS_PWRONPIN_MISCCFG_Msk) >> SYS_PWRONPIN_MISCCFG_Pos;
        u32NPAGESEL = (u32PWRONPIN & SYS_PWRONPIN_NPAGESEL_Msk) >> SYS_PWRONPIN_NPAGESEL_Pos;
    }

    switch (u32BTSRCSEL)
    {
    case 0: // Boot from SPI Flash (Default).
        if (u32MISCCFG & 0x2)
        {
            ret = evBootFrom_QSPI0_NOR;
        }
        else
        {
            ret = evBootFrom_QSPI0_NAND;
        }
        break;

    case 1: // Boot from SD/eMMC.
        if (u32MISCCFG & 0x1)
        {
            ret = evBootFrom_SD_eMMC1;
        }
        else
        {
            ret = evBootFrom_SD_eMMC0;
        }
        break;

    case 2: // Boot from NAND Flash.
        ret = evBootFrom_RAW_NAND;
        break;

    case 3: // Boot from USB.
        if (u32NPAGESEL & 0x1)
        {
            if (u32NPAGESEL & 0x2)
            {
                ret = evBootFrom_USBH1;
            }
            else
            {
                ret = evBootFrom_USBH0;
            }
        }
        else
        {
            ret = evBootFrom_USBD;
        }
        break;

    default:
        break;
    }

    return ret;
}

/* Other Implementations (e.g., MSH commands) --------------------------------*/
#ifdef FINSH_USING_MSH
MSH_CMD_EXPORT(nu_chipcfg_dump, Dump chip configurations);
MSH_CMD_EXPORT(nu_clock_dump, Dump all clocks);
MSH_CMD_EXPORT(nu_clock_raise, Raise clock);
MSH_CMD_EXPORT(nu_clock_isready, Check PLL clocks);
#endif

void devmem(int argc, char *argv[])
{
    rt_ubase_t addr;
    char *endptr = RT_NULL;
    uint32_t value = 0;
    int mode = 0;

    if (argc < 2 || argc > 3)
    {
        goto exit_devmem;
    }

    addr = (rt_ubase_t)strtoul(argv[1], &endptr, 16);
    if (endptr == argv[1] || *endptr != '\0' || (addr & 0x3UL) != 0U)
    {
        goto exit_devmem;
    }

    if (argc == 3)
    {
        endptr = RT_NULL;
        value = (uint32_t)strtoul(argv[2], &endptr, 16);
        if (endptr == argv[2] || *endptr != '\0')
        {
            goto exit_devmem;
        }
        mode = 1;
    }

    if (mode)
    {
        *((volatile uint32_t *)addr) = value;
    }
    LOG_I("0x%08x", *((volatile uint32_t *)addr));

    return;

exit_devmem:
    rt_kprintf("Usage:\n");
    rt_kprintf("  Read : nu_devmem <addr_hex>\n");
    rt_kprintf("  Write: nu_devmem <addr_hex> <val_hex>\n");
    rt_kprintf("  Example: nu_devmem 0x40460000\n");
}
MSH_CMD_EXPORT_ALIAS(devmem, nu_devmem, read/write 32-bit register: nu_devmem <addr_hex> [val_hex]);

void devmem2(int argc, char *argv[])
{
    rt_ubase_t addr;
    char *endptr = RT_NULL;
    unsigned long word_count = 1;

    if (argc < 2 || argc > 3)
    {
        goto exit_devmem;
    }

    addr = (rt_ubase_t)strtoul(argv[1], &endptr, 16);
    if (endptr == argv[1] || *endptr != '\0' || (addr & 0x3UL) != 0U)
    {
        goto exit_devmem;
    }

    if (argc == 3)
    {
        endptr = RT_NULL;
        word_count = strtoul(argv[2], &endptr, 0);
        if (endptr == argv[2] || *endptr != '\0')
        {
            goto exit_devmem;
        }
    }

    if (word_count > 0)
    {
        LOG_HEX("devmem", 16, (rt_uint8_t *)addr, word_count * sizeof(uint32_t));
    }

    return;

exit_devmem:
    rt_kprintf("Usage: nu_devmem2 <addr_hex> [word_count]\n");
    rt_kprintf("  Example: nu_devmem2 0x40460000 16\n");
}
MSH_CMD_EXPORT_ALIAS(devmem2, nu_devmem2, hex-dump 32-bit words: nu_devmem2 <addr_hex> [word_count]);


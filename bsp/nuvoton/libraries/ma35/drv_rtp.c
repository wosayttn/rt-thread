/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_RTP)

#include "NuMicro.h"
#include "drv_sys.h"
#include "drv_sspcc.h"
#include <rtdevice.h>
#include <rthw.h>
#if defined(RT_USING_DFS)
#include <dfs_file.h>
#include <unistd.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.rtp"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#ifndef SRAM0A_BASE
#define SRAM0A_BASE             0x24000000UL
#endif

#define RTP_SRAM0A_ADDR         SRAM0A_BASE
#define REG_SYS_CHIPCFG         (SYS_BASE + 0x1F4UL)

/* Link to rtthread.bin in ma35-rtp folder. */
#if !defined(PATH_RTP_INCBIN)
#define PATH_RTP_INCBIN         "../ma35-rtp/rtthread.bin"
#endif
#define READ_BLOCK_SIZE         128

#if !defined(PATH_RTP_FW_FILE)
#define PATH_RTP_FW_FILE        "/mnt/sd1p0/rtp.bin"
#endif

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/
static void nu_rtp_init(void);

/* Static Variables ----------------------------------------------------------*/
#if defined(RTP_USING_AT_STARTUP)
INCBIN(rtp, PATH_RTP_INCBIN);
#endif

/* Functions Implementation --------------------------------------------------*/
#if defined(RTP_USING_AT_STARTUP)
static int nu_rtp_load_from_memory(const void *pvBuf, int len)
{
    int remaining;

    if (!pvBuf || len <= 0)
        goto exit_nu_rtp_load_from_memory;

    /* Limit memory usage to 4MB. */
    if ((rt_ubase_t)len > REGION_MAXSIZE_LIMIT)
        goto exit_nu_rtp_load_from_memory;

    remaining = len;

    /* Copy to SRAM0A alias (0x24000000; 0x00000000 is unmapped NULL guard on AArch64) */
    if ((rt_ubase_t)remaining > REGION_MAXSIZE_SRAM0)
    {
        rt_memcpy((void *)(rt_ubase_t)RTP_SRAM0A_ADDR, pvBuf, REGION_MAXSIZE_SRAM0);
        remaining -= (int)REGION_MAXSIZE_SRAM0;
    }
    else
    {
        rt_memcpy((void *)(rt_ubase_t)RTP_SRAM0A_ADDR, pvBuf, (rt_size_t)remaining);
        remaining = 0;
    }

    /* Copy to non-cacheable DDR memory if the size is over 128KB. */
    if (remaining > 0)
    {
        rt_memcpy((void *)(rt_ubase_t)REGION_ADDR_DDR,
                  (const uint8_t *)pvBuf + REGION_MAXSIZE_SRAM0,
                  (rt_size_t)remaining);
    }

    return 0;

exit_nu_rtp_load_from_memory:

    return -1;
}
#endif

rt_weak void nu_rtp_sspcc_setup(void)
{
    SSPCC_SET_REALM(SSPCC_UART16, SSPCC_SSET_SUBM);

    SSPCC_SET_GPIO_REALM(PK, 0, SSPCC_SSET_SUBM);
    SSPCC_SET_GPIO_REALM(PK, 1, SSPCC_SSET_SUBM);
    SSPCC_SET_GPIO_REALM(PK, 2, SSPCC_SSET_SUBM);
    SSPCC_SET_GPIO_REALM(PK, 3, SSPCC_SSET_SUBM);
}

static void nu_rtp_init(void)
{
    /* Enable WDT1/WDT2 reset */
    SYS->MISCRFCR |= SYS_MISCRFCR_WDT1RSTAEN_Msk | SYS_MISCRFCR_WDT2RSTAEN_Msk | SYS_MISCRFCR_WDT1RSTMEN_Msk;

    /* Enable M4 I/D cache */
    SYS->MISCFCR0 |= (SYS_MISCFCR0_RTPICACHEN_Msk | SYS_MISCFCR0_RTPDCACHEN_Msk | SYS_MISCFCR0_RTPDRMAEN_Msk);

    nu_rtp_sspcc_setup();
}

void nu_rtp_start(void)
{
#if defined(__aarch64__)
    __asm__ volatile("dsb sy" ::: "memory");
#endif
    /* Enable RTP clock */
    CLK_EnableModuleClock(RTP_MODULE);

    /* Disable M4 Core reset */
    SYS->IPRST0 &= ~SYS_IPRST0_CM4RST_Msk;
}
MSH_CMD_EXPORT(nu_rtp_start, start rtp);

void nu_rtp_stop(void)
{
    /* Enable M4 Core reset */
    SYS->IPRST0 |= SYS_IPRST0_CM4RST_Msk;

    /* Disable RTP clock */
    CLK_DisableModuleClock(RTP_MODULE);
}
MSH_CMD_EXPORT(nu_rtp_stop, stop rtp);

/* Other Implementations (e.g., MSH commands) --------------------------------*/
#if defined(RT_USING_DFS)
static int nu_rtp_load_from_file(const char *szAbsFilePath)
{
    int fd, ret = -1;
    char *buff_ptr = RT_NULL;
    rt_size_t offset = 0;

    fd = open(szAbsFilePath, O_RDONLY);
    if (fd < 0)
    {
        LOG_E("Could not open %s for rtp loading.", szAbsFilePath);
        goto exit_nu_rtp_load_from_file;
    }

    while (1)
    {
        ssize_t length;

        if ((offset + READ_BLOCK_SIZE) > REGION_MAXSIZE_LIMIT)
            goto exit_nu_rtp_load_from_file;

        if (offset < REGION_MAXSIZE_SRAM0)
        {
            buff_ptr = (char *)((rt_ubase_t)RTP_SRAM0A_ADDR + offset);
        }
        else
        {
            buff_ptr = (char *)((rt_ubase_t)REGION_ADDR_DDR + offset - REGION_MAXSIZE_SRAM0);
        }

        length = read(fd, buff_ptr, READ_BLOCK_SIZE);
        if (length <= 0)
            break;
        offset += (rt_size_t)length;
    }

    ret = 0;

exit_nu_rtp_load_from_file:

    if (fd >= 0)
        close(fd);

    return ret;
}

int nu_rtp_load_run(int argc, char *argv[])
{
    const char *szFilePath = RT_NULL;

    if ((argc > 2) ||
        ((argc == 2) && ((rt_strcmp(argv[1], "-h") == 0) || (rt_strcmp(argv[1], "--help") == 0))))
    {
        rt_kprintf("Usage: nu_rtp_load_run [rtp_bin_path]\n");
        rt_kprintf("  Default path: %s\n", PATH_RTP_FW_FILE);
        rt_kprintf("  Example: nu_rtp_load_run /sd1/rtp.bin\n");
        return 0;
    }

    if (argc == 1)
    {
        szFilePath = PATH_RTP_FW_FILE;
    }
    else
    {
        szFilePath = argv[1];
    }

    nu_rtp_stop();
    nu_rtp_init();

    if (!szFilePath || nu_rtp_load_from_file(szFilePath) < 0)
        return -1;

    LOG_I("Loaded %s, then run...", szFilePath);

    nu_rtp_start();

    return 0;
}
MSH_CMD_EXPORT(nu_rtp_load_run, load and run M4 RTP firmware: nu_rtp_load_run [path]);
#endif

int rt_hw_rtp_init(void)
{
    uint32_t u32ChipCfg = *((vu32 *)(rt_ubase_t)REG_SYS_CHIPCFG);
    uint32_t u32ChipCfg_CM4DIS = u32ChipCfg & (1U << 4);

    if (u32ChipCfg_CM4DIS)
    {
        LOG_W("CM4DIS is set, RTP may not work properly!");
        return -1;
    }

#if defined(RTP_USING_AT_STARTUP)
    int fw_size = (int)(incbin_rtp_end - incbin_rtp_start);
    LOG_I("INCBIN RTP Start = %p", incbin_rtp_start);
    LOG_I("INCBIN RTP Size = %d", fw_size);
#endif

    /* Enable RTP and reset M4 reset */
    nu_rtp_init();

#if defined(RTP_USING_AT_STARTUP)
    nu_rtp_stop();
    nu_rtp_load_from_memory(incbin_rtp_start, fw_size);
#endif

    nu_rtp_start();

    return 0;
}
INIT_BOARD_EXPORT(rt_hw_rtp_init);

#endif /* defined(BSP_USING_RTP) */

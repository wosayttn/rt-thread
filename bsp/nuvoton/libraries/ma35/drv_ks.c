/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_KS)

#include "NuMicro.h"
#include <rthw.h>
#include <rtthread.h>
#include <stdio.h>
#include <string.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.ks"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define KS_KEY_MAX              (KS_MAX_KEY_SIZE / 32)
#define REG_SYS_CHIPCFG         (SYS_BASE + 0x1F4UL)

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/
static void ks_show_status(void);

/* Static Variables ----------------------------------------------------------*/

/* Functions Implementation --------------------------------------------------*/
static void ks_show_status(void)
{
    uint32_t bcnt, kcnt;
    uint32_t u32Status;

    u32Status = KS->STS;

    rt_kprintf("Key Store Status:");

    if (u32Status & KS_STS_IF_Msk)
        rt_kprintf(" STS_IF!");

    if (u32Status & KS_STS_EIF_Msk)
        rt_kprintf(" STS_EIF!");

    if (u32Status & KS_STS_BUSY_Msk)
        rt_kprintf(" STS_BUSY!");

    if (u32Status & KS_STS_SRAMFULL_Msk)
        rt_kprintf(" STS_SRAMFULL!");

    if ((u32Status & KS_STS_INITDONE_Msk) != KS_STS_INITDONE_Msk)
        rt_kprintf(" STS_NotInit!");
    rt_kprintf("\n");

    if (KS_GetSRAMRemain(&bcnt, &kcnt) == 0)
    {
        rt_kprintf("Key Store SRAM remaining space byte count: %u\n", bcnt);
        rt_kprintf("Key Store SRAM remaining key count: %u\n", kcnt);
    }
    rt_kprintf("\n");
}

int rt_hw_keystore_init(void)
{
    uint32_t u32ChipCfg = *((vu32 *)(rt_ubase_t)REG_SYS_CHIPCFG);

    if ((u32ChipCfg & (1U << 8)) != 0U)
    {
        /* Enable KS clock when TSI is disabled */
        outpw(TSI_CLK_BASE + 0x4UL, inpw(TSI_CLK_BASE + 0x4UL) | (1UL << 12));
    }

    return 0;
}
INIT_DEVICE_EXPORT(rt_hw_keystore_init);

/* Other Implementations (e.g., MSH commands) --------------------------------*/
static int ks_read_key(int argc, char *argv[])
{
    uint32_t    au32RKey[KS_KEY_MAX];
    int         err, i;
    int         key_index;

    if ((argc != 2) || sscanf(argv[1], "%d", &key_index) != 1 || key_index < 0)
    {
        rt_kprintf("Usage: nu_ks_read_key <key_index>\n");
        rt_kprintf("  Example: nu_ks_read_key 0\n");
        return -1;
    }

    memset(au32RKey, 0, sizeof(au32RKey));

    /* Clear status */
    KS->STS = KS_STS_IF_Msk | KS_STS_EIF_Msk;

    err = KS_Read(KS_OTP, key_index, au32RKey, 256 / 32);
    if (err < 0)
    {
        rt_kprintf("Failed to read KEY#%d! %d\n", key_index, err);
        ks_show_status();

        return -1;
    }

    uint8_t *au8KeyData = (uint8_t *)au32RKey;
    rt_kprintf("KEY#%d: ", key_index);
    for (i = 0; i < (256 / 8); i++)
    {
        rt_kprintf("%02X", au8KeyData[i]);
    }
    rt_kprintf("\n");

    return 0;
}
MSH_CMD_EXPORT_ALIAS(ks_read_key, nu_ks_read_key, read OTP key by index: nu_ks_read_key <key_index>);

#endif /* defined(BSP_USING_KS) */

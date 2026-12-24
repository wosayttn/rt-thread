/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>
#include <rtdevice.h>
#include <board.h>

#if defined(BOARD_USING_QSPI_FLASH)
#include "qspinor.h"

#if !defined(FAL_USING_NOR_FLASH_DEV_NAME)
#define FAL_USING_NOR_FLASH_DEV_NAME "norflash0"
#endif

static int rt_hw_spiflash_init(void)
{
    if (nu_qspi_bus_attach_device("qspi0", "qspi01", 4, SpiFlash_EnterQspiMode, SpiFlash_ExitQspiMode) != RT_EOK)
    {
        return -RT_ERROR;
    }

#if defined(RT_USING_SFUD)
    if (rt_sfud_flash_probe(FAL_USING_NOR_FLASH_DEV_NAME, "qspi01") == RT_NULL)
    {
        return -RT_ERROR;
    }
#endif
    return RT_EOK;
}
INIT_COMPONENT_EXPORT(rt_hw_spiflash_init);
#endif /* BOARD_USING_QSPI_FLASH */

#if defined(BOARD_USING_STORAGE_SPINAND) && defined(NU_PKG_USING_SPINAND) && defined(RT_USING_MTD_NAND)

#include "drv_qspi.h"
#include "spinand.h"

struct rt_mtd_nand_device mtd_partitions[MTD_SPINAND_PARTITION_NUM] = {
    [0] = {
        /*nand0: U-boot, env, rtthread*/
        .block_start = 0,
        .block_end = 63,
        .block_total = 64,
    },
    [1] = {
        /*nand1: for filesystem mounting*/
        .block_start = 64,
        .block_end = 1023,
        .block_total = 960,
    },
    [2] = {
        /*nand2: Whole blocks size, overlay*/
        .block_start = 0,
        .block_end = 1023,
        .block_total = 1024,
    }
};

static struct nu_spinand_bus s_spinand_bus;

static int rt_hw_spinand_init(void)
{
    if (nu_qspi_bus_attach_device("qspi0", "qspi01", 4, RT_NULL, RT_NULL) != RT_EOK)
    {
        return -RT_ERROR;
    }

    if (nu_spinand_mtd_register(&s_spinand_bus, "qspi01", mtd_partitions, MTD_SPINAND_PARTITION_NUM, "nand") != RT_EOK)
    {
        return -RT_ERROR;
    }

    return RT_EOK;
}

INIT_COMPONENT_EXPORT(rt_hw_spinand_init);
#endif

#if defined(BOARD_USING_NAU8822) && defined(NU_PKG_USING_NAU8822)
#include <acodec_nau8822.h>
static S_NU_NAU8822_CONFIG codec_config = {
    .i2c_bus_name = "i2c0",
    .i2s_bus_name = "sound0",
    .pin_phonejack_en = -1,
    .pin_phonejack_det = -1,
};

static int rt_hw_nau8822_port(void)
{
    if (nu_hw_nau8822_init(&codec_config) != RT_EOK)
    {
        return -RT_ERROR;
    }

    return RT_EOK;
}
INIT_COMPONENT_EXPORT(rt_hw_nau8822_port);
#endif /* BOARD_USING_NAU8822 */


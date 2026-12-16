/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef _FAL_CFG_H_
#define _FAL_CFG_H_

#include <rtconfig.h>
#include <board.h>

/* ===================== Flash device Configuration ========================= */
#if defined(RT_USING_SFUD) && defined(FAL_USING_SFUD_PORT)
extern struct fal_flash_dev nor_flash0;

/* -flash device table------------------------------------------------------- */
#define FAL_FLASH_DEV_TABLE                                                    \
{                                                                              \
    &nor_flash0,                                                               \
}
#else
#define FAL_FLASH_DEV_TABLE                                                    \
{                                                                              \
}
#endif

/* ====================== Partition Configuration ============================ */
#if defined(FAL_PART_HAS_TABLE_CFG)

#if defined(RT_USING_SFUD) && defined(FAL_USING_SFUD_PORT)
/* partition table------------------------------------------------------------ */
#define FAL_PART_TABLE                                                         \
{                                                                              \
    {FAL_PART_MAGIC_WORD, "rtthread",   FAL_USING_NOR_FLASH_DEV_NAME,           0,  4*1024*1024, 0}, \
    {FAL_PART_MAGIC_WORD, "filesystem", FAL_USING_NOR_FLASH_DEV_NAME, 4*1024*1024, 28*1024*1024, 0}, \
}
#else
#define FAL_PART_TABLE                                                         \
{                                                                              \
}
#endif
#else /* !FAL_PART_HAS_TABLE_CFG */
#define FAL_PART_TABLE                                                         \
{                                                                              \
}
#endif /* FAL_PART_HAS_TABLE_CFG */

#endif /* _FAL_CFG_H_ */


/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtthread.h>

#undef LOG_TAG
#define LOG_TAG "mnt"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#if defined(RT_USING_DFS)
#include <dfs_fs.h>
#if defined(RT_USING_DFS_ROMFS)
#include <dfs_romfs.h>
#endif

#if defined(RT_USING_FAL)
#include <fal.h>
#endif

#if defined(RT_USING_DFS_ROMFS)
static const rt_uint8_t _romfs_readme_txt[] =
    "RT-Thread ROMFS root.\r\n"
    "Writable paths are mounted separately on /sd0, /sd1, /udisk, /spinor, /spinand, and /rawnand.\r\n";

static const struct romfs_dirent _romfs_root_dirent[] =
{
    { ROMFS_DIRENT_DIR, "sd0", RT_NULL, 0 },
    { ROMFS_DIRENT_DIR, "sd1", RT_NULL, 0 },
    { ROMFS_DIRENT_DIR, "udisk", RT_NULL, 0 },
    { ROMFS_DIRENT_DIR, "spinor", RT_NULL, 0 },
    { ROMFS_DIRENT_DIR, "spinand", RT_NULL, 0 },
    { ROMFS_DIRENT_DIR, "rawnand", RT_NULL, 0 },
    { ROMFS_DIRENT_FILE, "readme.txt", _romfs_readme_txt, sizeof(_romfs_readme_txt) - 1 },
};

const struct romfs_dirent romfs_root =
{
    ROMFS_DIRENT_DIR,
    "/",
    (const rt_uint8_t *)_romfs_root_dirent,
    sizeof(_romfs_root_dirent) / sizeof(_romfs_root_dirent[0])
};
#endif

#if defined(RT_USING_DFS_MNTTABLE)
const struct dfs_mount_tbl mount_table[] =
{
#if defined(RT_USING_DFS_ROMFS) && !defined(RT_USING_SDIO)
    /* "/" romfs is mounted in INIT_ENV_EXPORT(filesystem_init). */
#if defined(BSP_USING_SDH0)
    { "sd0", "/sd0", "elm", 0, RT_NULL },
#endif
#if defined(BSP_USING_SDH1)
    { "sd1", "/sd1", "elm", 0, RT_NULL },
#endif
#endif
    { RT_NULL },
};
#endif

#if defined(RT_USING_SDIO) && (defined(BSP_USING_SDH0) || defined(BSP_USING_SDH1)) && defined(RT_USING_DFS_ELMFAT) && defined(RT_USING_DFS_ROMFS) && defined(RT_USING_SYSTEM_WORKQUEUE)
#include <ipc/workqueue.h>
static struct rt_work s_sdio_mnt_work;
#if defined(BSP_USING_SDH0)
static rt_bool_t s_sd0_probed = RT_FALSE;
#endif
#if defined(BSP_USING_SDH1)
static rt_bool_t s_sd1_probed = RT_FALSE;
#endif
static rt_uint32_t s_sdio_retries = 0U;

static rt_bool_t sdio_try_mount_slot(const char *disk_name, const char *mnt_path, rt_bool_t final_try)
{
    struct dfs_filesystem *fs;
    char part_name[RT_NAME_MAX];
    const char *first_part = RT_NULL;
    rt_device_t dev;
    int p;

    fs = dfs_filesystem_lookup(mnt_path);
    if ((fs != RT_NULL) && (fs->path != RT_NULL) && (rt_strcmp(fs->path, mnt_path) == 0))
    {
        return RT_TRUE;
    }

    dev = rt_device_find(disk_name);
    if ((dev != RT_NULL) && (dev->ref_count > 0U))
    {
        return RT_TRUE;
    }

    for (p = 0; p < 4; p++)
    {
        rt_snprintf(part_name, sizeof(part_name), "%sp%d", disk_name, p);
        dev = rt_device_find(part_name);
        if ((dev != RT_NULL) && (dev->ref_count > 0U))
        {
            return RT_TRUE;
        }
    }

    rt_snprintf(part_name, sizeof(part_name), "%sp0", disk_name);
    if (rt_device_find(part_name) != RT_NULL)
    {
        for (p = 0; p < 4; p++)
        {
            rt_snprintf(part_name, sizeof(part_name), "%sp%d", disk_name, p);
            if (rt_device_find(part_name) == RT_NULL)
            {
                continue;
            }
            if (first_part == RT_NULL)
            {
                first_part = "%sp0";
            }
            if (dfs_mount(part_name, mnt_path, "elm", 0, RT_NULL) == 0)
            {
                LOG_I("mounted %s on \"%s\".", part_name, mnt_path);
                return RT_TRUE;
            }
        }
    }
    else if (final_try && (rt_device_find(disk_name) != RT_NULL))
    {
        if (dfs_mount(disk_name, mnt_path, "elm", 0, RT_NULL) == 0)
        {
            LOG_I("mounted %s on \"%s\".", disk_name, mnt_path);
            return RT_TRUE;
        }
        LOG_W("'%s' (%s) not formatted as FAT; run 'mkfs -t elm %s' to format.",
              mnt_path, disk_name, disk_name);
        return RT_TRUE;
    }

    if (first_part != RT_NULL)
    {
        rt_snprintf(part_name, sizeof(part_name), "%sp0", disk_name);
        if (dfs_mount(disk_name, mnt_path, "elm", 0, RT_NULL) == 0)
        {
            LOG_I("mounted %s on \"%s\".", disk_name, mnt_path);
            return RT_TRUE;
        }
        LOG_W("'%s' (%s) not formatted as FAT; run 'mkfs -t elm %s' to format.",
              mnt_path, part_name, part_name);
        return RT_TRUE;
    }

    return RT_FALSE;
}

static void sdio_mnt_work_fn(struct rt_work *work, void *work_data)
{
    rt_bool_t need_retry = RT_FALSE;
    rt_bool_t final_try  = (s_sdio_retries >= 16U) ? RT_TRUE : RT_FALSE;

    RT_UNUSED(work);
    RT_UNUSED(work_data);

#if defined(BSP_USING_SDH0)
    if (!s_sd0_probed)
    {
        s_sd0_probed = sdio_try_mount_slot("sd0", "/sd0", final_try);
        if (!s_sd0_probed)
        {
            need_retry = RT_TRUE;
        }
    }
#endif
#if defined(BSP_USING_SDH1)
    if (!s_sd1_probed)
    {
        s_sd1_probed = sdio_try_mount_slot("sd1", "/sd1", final_try);
        if (!s_sd1_probed)
        {
            need_retry = RT_TRUE;
        }
    }
#endif

    if (need_retry && (s_sdio_retries < 16U))
    {
        s_sdio_retries++;
        rt_work_submit(&s_sdio_mnt_work, rt_tick_from_millisecond(250));
    }
}

static int sdio_automount_init(void)
{
    rt_work_init(&s_sdio_mnt_work, sdio_mnt_work_fn, RT_NULL);
    rt_work_submit(&s_sdio_mnt_work, rt_tick_from_millisecond(250));
    return RT_EOK;
}
INIT_APP_EXPORT(sdio_automount_init);
#endif

#if defined(PKG_USING_DFS_YAFFS) && (defined(NU_PKG_USING_SPINAND) || defined(NU_PKG_USING_RAWNAND))
#if defined(NU_PKG_USING_SPINAND)
#include <spinand.h>
#endif
#if defined(NU_PKG_USING_RAWNAND)
#include <rawnand.h>
#endif
static int yaffs_dev_init(void)
{
    rt_err_t ret = RT_EOK;

#if defined(NU_PKG_USING_SPINAND)
#if defined(RT_USING_DFS_ROMFS)
    ret = nu_spinand_mount_yaffs_partition("nand1", "/spinand");
#else
    ret = nu_spinand_mount_yaffs_partition("nand1", "/");
#endif
#endif

#if defined(NU_PKG_USING_RAWNAND)
#if defined(RT_USING_DFS_ROMFS)
    if ((nu_rawnand_mount_yaffs_partition("rawnd1", "/rawnand") != RT_EOK) && (ret == RT_EOK))
    {
        ret = -RT_ERROR;
    }
#elif !defined(NU_PKG_USING_SPINAND)
    ret = nu_rawnand_mount_yaffs_partition("rawnd1", "/");
#endif
#endif

    return (int)ret;
}
INIT_APP_EXPORT(yaffs_dev_init);
#elif defined(NU_PKG_USING_DHARA) && defined(NU_PKG_DHARA_AUTO_MOUNT)
#include <nu_dhara.h>
static int dhara_dev_init(void)
{
    return nu_dhara_mnt_init();
}
INIT_APP_EXPORT(dhara_dev_init);
#endif

#if defined(RT_USING_DFS_ROMFS) || (defined(RT_USING_FAL) && defined(FAL_USING_SFUD_PORT) && defined(BOARD_USING_QSPI_FLASH))
#if !defined(FAL_USING_NOR_FLASH_DEV_NAME)
#define FAL_USING_NOR_FLASH_DEV_NAME "norflash0"
#endif
#define PARTITION_NAME_FILESYSTEM "filesystem"
#if defined(RT_USING_DFS_ROMFS)
#define MOUNT_POINT_SPIFLASH0 "/spinor"
#else
#define MOUNT_POINT_SPIFLASH0 "/"
#endif

static int filesystem_init(void)
{
    rt_err_t result = RT_EOK;

#if defined(RT_USING_FAL)
    extern int fal_init_check(void);
    if (!fal_init_check())
    {
        if (fal_init() < 0)
        {
            LOG_E("FAL init failed.");
            result = -RT_ERROR;
        }
    }
#endif

#if defined(RT_USING_DFS_ROMFS)
    if (dfs_filesystem_lookup("/") == RT_NULL)
    {
        if (dfs_mount(RT_NULL, "/", "rom", 0, (const void *)&romfs_root) != 0)
        {
            LOG_E("failed to mount romfs on \"/\"");
            return -RT_ERROR;
        }
        LOG_I("romfs mounted on \"/\".");
    }
#endif

#if defined(RT_USING_FAL) && defined(FAL_USING_SFUD_PORT) && defined(BOARD_USING_QSPI_FLASH)
    if (fal_init_check() && (rt_device_find(FAL_USING_NOR_FLASH_DEV_NAME) != RT_NULL))
    {
        struct rt_device *nor_flash = fal_blk_device_create(PARTITION_NAME_FILESYSTEM);
        if (nor_flash == RT_NULL)
        {
            LOG_E("Failed to create block device for %s.", PARTITION_NAME_FILESYSTEM);
            result = -RT_ERROR;
        }
        else if (dfs_mount(nor_flash->parent.name, MOUNT_POINT_SPIFLASH0, "elm", 0, RT_NULL) != 0)
        {
            LOG_E("Failed to mount elm on %s.", MOUNT_POINT_SPIFLASH0);
            LOG_E("Try to execute 'mkfs -t elm %s' first, then reboot.", PARTITION_NAME_FILESYSTEM);
            result = -RT_ERROR;
        }
        else
        {
            LOG_I("mount %s with elmfat type: ok", PARTITION_NAME_FILESYSTEM);
        }
    }
    else
    {
        LOG_W("SPI Flash device '%s' not found; skip mounting %s.", FAL_USING_NOR_FLASH_DEV_NAME, MOUNT_POINT_SPIFLASH0);
    }
#endif

    return result;
}
INIT_ENV_EXPORT(filesystem_init);
#endif

#endif /* defined(RT_USING_DFS) */

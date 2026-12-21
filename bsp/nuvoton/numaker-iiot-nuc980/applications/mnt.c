/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "rtconfig.h"

#include <rtthread.h>

#if defined(RT_USING_DFS)

#define LOG_TAG "mnt"
#define DBG_ENABLE
#define DBG_SECTION_NAME "mnt"
#define DBG_LEVEL        DBG_ERROR
#define DBG_COLOR
#include <rtdbg.h>

#include <dfs_fs.h>
#include <dfs_file.h>
#if defined(RT_USING_DFS_ROMFS)
#include "dfs_romfs.h"
#endif
#include <unistd.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/statfs.h>

#if defined(RT_USING_FAL)
#include <fal.h>
#endif

#if defined(PKG_USING_RAMDISK)
#define RAMDISK_NAME         "ramdisk0"
#define RAMDISK_UDC          "ramdisk1"
#define MOUNT_POINT_RAMDISK0 "/"
#endif

#if defined(BOARD_USING_STORAGE_SPIFLASH)
#define PARTITION_NAME_FILESYSTEM "filesystem"
#if defined(PKG_USING_RAMDISK)
#define MOUNT_POINT_SPIFLASH0 "/mnt/" PARTITION_NAME_FILESYSTEM
#else
#define MOUNT_POINT_SPIFLASH0 "/sf"
#endif
#endif

#if defined(RT_USING_DFS_ROMFS)
static const rt_uint8_t _romfs_readme_txt[] =
    "RT-Thread ROMFS root.\r\n"
    "Writable paths are mounted separately on /mnt, /sd0, /sf, and /udisk.\r\n";

static const struct romfs_dirent _romfs_root_dirent[] = {
    { ROMFS_DIRENT_DIR, "mnt", RT_NULL, 0 },
    { ROMFS_DIRENT_DIR, "sd0", RT_NULL, 0 },
    { ROMFS_DIRENT_DIR, "sf", RT_NULL, 0 },
    { ROMFS_DIRENT_DIR, "udisk", RT_NULL, 0 },
    { ROMFS_DIRENT_FILE, "readme.txt", _romfs_readme_txt, sizeof(_romfs_readme_txt) - 1 },
};

const struct romfs_dirent romfs_root = {
    ROMFS_DIRENT_DIR,
    "/",
    (const rt_uint8_t *)_romfs_root_dirent,
    sizeof(_romfs_root_dirent) / sizeof(_romfs_root_dirent[0])
};
#endif

#ifdef RT_USING_DFS_MNTTABLE
const struct dfs_mount_tbl mount_table[] = {
#if defined(PKG_USING_RAMDISK)
    { RAMDISK_UDC, "/mnt/ram_usbd", "elm", 0, RT_NULL },
#endif
#if defined(PKG_USING_DFS_YAFFS)
    { "nand1", "/mnt/filesystem", "yaffs", 0, RT_NULL },
#elif defined(RT_USING_DFS_UFFS)
    { "nand1", "/mnt/filesystem", "uffs", 0, RT_NULL },
#endif
    { 0 },
};
#endif

#if defined(PKG_USING_RAMDISK)

extern rt_err_t ramdisk_init(const char *dev_name, rt_uint8_t *disk_addr, rt_size_t block_size, rt_size_t num_block);
static int ramdisk_device_init(void)
{
    rt_err_t result = RT_EOK;

    /* Create an 8MB RAMDISK */
    result = ramdisk_init(RAMDISK_NAME, RT_NULL, 512, 2 * 8192);
    RT_ASSERT(result == RT_EOK);

    /* Create a 4MB RAMDISK */
    result = ramdisk_init(RAMDISK_UDC, RT_NULL, 512, 2 * 4096);
    RT_ASSERT(result == RT_EOK);

    return 0;
}
INIT_DEVICE_EXPORT(ramdisk_device_init);

/* Recursive mkdir */
static int mkdir_p(const char *dir, const mode_t mode)
{
    int ret = -1;
    char *tmp = RT_NULL;
    char *p = RT_NULL;
    struct stat sb;
    rt_size_t len;

    if ((dir == RT_NULL) || (dir[0] == '\0'))
    {
        goto exit_mkdir_p;
    }

    len = rt_strlen(dir);
    tmp = rt_strdup(dir);
    if (tmp == RT_NULL)
    {
        goto exit_mkdir_p;
    }

    while ((len > 1U) && (tmp[len - 1U] == '/'))
    {
        tmp[len - 1U] = '\0';
        len--;
    }

    if (stat(tmp, &sb) == 0)
    {
        if (S_ISDIR(sb.st_mode))
        {
            ret = 0;
            goto exit_mkdir_p;
        }
    }

    for (p = tmp + 1; (rt_size_t)(p - tmp) <= len; p++)
    {
        if ((*p == '/') || ((rt_size_t)(p - tmp) == len))
        {
            *p = 0;

            if (stat(tmp, &sb) != 0)
            {
                if (mkdir(tmp, mode) < 0)
                {
                    goto exit_mkdir_p;
                }
            }
            else if (!S_ISDIR(sb.st_mode))
            {
                goto exit_mkdir_p;
            }
            if ((rt_size_t)(p - tmp) != len)
            {
                *p = '/';
            }
        }
    }

    ret = 0;

exit_mkdir_p:

    if (tmp)
    {
        rt_free(tmp);
    }

    return ret;
}

/* Initialize the filesystem */
static int filesystem_init(void)
{
    rt_err_t result = RT_EOK;

    if (!rt_device_find(RAMDISK_NAME))
    {
        LOG_E("cannot find %s device", RAMDISK_NAME);
        result = -RT_ERROR;
        goto exit_filesystem_init;
    }
    else
    {
        if (dfs_mkfs("elm", RAMDISK_NAME) != 0)
        {
            LOG_E("failed to format %s", RAMDISK_NAME);
            result = -RT_ERROR;
            goto exit_filesystem_init;
        }

        if (dfs_mount(RAMDISK_NAME, "/", "elm", 0, RT_NULL) == 0)
        {
            LOG_I("ramdisk mounted on \"/\".");

            mkdir_p("/mnt", 0x777);
            mkdir_p("/cache", 0x777);
            mkdir_p("/download", 0x777);
            mkdir_p("/mnt/ram_usbd", 0x777);
            mkdir_p("/mnt/filesystem", 0x777);
#if defined(RT_USBH_MSTORAGE) && defined(UDISK_MOUNTPOINT)
            mkdir_p(UDISK_MOUNTPOINT, 0x777);
#endif
        }
        else
        {
            LOG_E("root folder creation failed!\n");
            result = -RT_ERROR;
            goto exit_filesystem_init;
        }
    }

    if (!rt_device_find(RAMDISK_UDC))
    {
        LOG_E("cannot find %s device", RAMDISK_UDC);
        result = -RT_ERROR;
        goto exit_filesystem_init;
    }
    else
    {
        if (dfs_mkfs("elm", RAMDISK_UDC) != 0)
        {
            LOG_E("failed to format %s", RAMDISK_UDC);
            result = -RT_ERROR;
            goto exit_filesystem_init;
        }
    }

exit_filesystem_init:

    return (int)result;
}
INIT_ENV_EXPORT(filesystem_init);
#elif defined(RT_USING_DFS_ROMFS)
static int filesystem_init(void)
{
    if (dfs_filesystem_lookup("/") == RT_NULL)
    {
        if (dfs_mount(RT_NULL, "/", "rom", 0, (const void *)&romfs_root) != 0)
        {
            LOG_E("romfs mount on \"/\" failed.");
            return -RT_ERROR;
        }
        LOG_I("romfs mounted on \"/\".");
    }

    return RT_EOK;
}
INIT_ENV_EXPORT(filesystem_init);
#endif

#if defined(PKG_USING_DFS_YAFFS) && defined(RT_USING_DFS_MNTTABLE)
#include "yaffs_guts.h"
static int yaffs_dev_init(void)
{
    rt_size_t i;
    for (i = 0; i < sizeof(mount_table) / sizeof(struct dfs_mount_tbl); i++)
    {
        if (mount_table[i].filesystemtype && !rt_strcmp(mount_table[i].filesystemtype, "yaffs"))
        {
            struct rt_mtd_nand_device *psMtdNandDev = RT_MTD_NAND_DEVICE(rt_device_find(mount_table[i].device_name));
            if (psMtdNandDev)
            {
                yaffs_start_up(psMtdNandDev, (const char *)mount_table[i].path);
                if (dfs_mount(mount_table[i].device_name,
                              mount_table[i].path,
                              mount_table[i].filesystemtype,
                              mount_table[i].rwflag,
                              mount_table[i].data) != 0)
                {
                    LOG_E("mount fs[%s] on %s failed.", mount_table[i].filesystemtype, mount_table[i].path);
                }
            }
        }
    }

    return 0;
}
INIT_APP_EXPORT(yaffs_dev_init);
#endif

#if defined(BOARD_USING_STORAGE_SPIFLASH) && defined(RT_USING_FAL)
static int mnt_init_spiflash0(void)
{
    extern int fal_init_check(void);
    if (!fal_init_check())
    {
        fal_init();
    }

    struct rt_device *psNorFlash = fal_blk_device_create(PARTITION_NAME_FILESYSTEM);
    if (!psNorFlash)
    {
        rt_kprintf("Failed to create block device for %s.\n", PARTITION_NAME_FILESYSTEM);
        goto exit_mnt_init_spiflash0;
    }
    else if (dfs_mount(psNorFlash->parent.name, MOUNT_POINT_SPIFLASH0, "elm", 0, 0) != 0)
    {
        rt_kprintf("Failed to mount elm on %s.\n", MOUNT_POINT_SPIFLASH0);
        rt_kprintf("Try to execute 'mkfs -t elm %s' first, then reboot.\n", PARTITION_NAME_FILESYSTEM);
        goto exit_mnt_init_spiflash0;
    }
    rt_kprintf("mount %s with elmfat type: ok\n", PARTITION_NAME_FILESYSTEM);

exit_mnt_init_spiflash0:

    return 0;
}
INIT_APP_EXPORT(mnt_init_spiflash0);
#endif

#endif /* RT_USING_DFS */


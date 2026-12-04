/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtthread.h>
#include "board.h"

#undef LOG_TAG
#define LOG_TAG "mnt"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#if defined(RT_USING_DFS)
#include <dfs_fs.h>
#include <dfs_file.h>
#if defined(RT_USING_DFS_RAMFS)
#include "dfs_ramfs.h"
#endif
#if defined(RT_USING_DFS_ROMFS)
#include <dfs_romfs.h>
#endif
#include <unistd.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/statfs.h>

#if defined(RT_USING_FAL)
#include <fal.h>
#endif

#ifdef RT_USING_DFS_MNTTABLE
const struct dfs_mount_tbl mount_table[] =
{
#if defined(RT_USING_DFS_ROMFS)
    { "sd0", "/sd0", "elm", 0, RT_NULL },
#else
    { "sd0", "/mnt/sd0", "elm", 0, RT_NULL },
    { "sd0p0", "/mnt/sd0p0", "elm", 0, RT_NULL },
    { "sd0p1", "/mnt/sd0p1", "elm", 0, RT_NULL },
#endif
    {0},
};
#endif

#if defined(RT_USING_DFS_ROMFS)
static const rt_uint8_t _romfs_readme_txt[] =
    "RT-Thread ROMFS root.\r\n"
    "Writable paths are mounted separately on /sd0, /udisk, and /hyperram.\r\n";

static const struct romfs_dirent _romfs_root_dirent[] =
{
    {ROMFS_DIRENT_DIR, "sd0", RT_NULL, 0},
    {ROMFS_DIRENT_DIR, "udisk", RT_NULL, 0},
    {ROMFS_DIRENT_DIR, "sf", RT_NULL, 0},
    {ROMFS_DIRENT_DIR, "hyperram", RT_NULL, 0},
    {ROMFS_DIRENT_FILE, "readme.txt", _romfs_readme_txt, sizeof(_romfs_readme_txt) - 1},
};

const struct romfs_dirent romfs_root =
{
    ROMFS_DIRENT_DIR,
    "/",
    (const rt_uint8_t *)_romfs_root_dirent,
    sizeof(_romfs_root_dirent) / sizeof(_romfs_root_dirent[0])
};

#if defined(RT_USING_DFS_RAMFS) && defined(BOARD_USING_EXTERNAL_HYPERRAM) && defined(BSP_USING_SPIM0)
#include "nu_spim_hyper.h"
static rt_err_t mount_ramfs(const char *mount_point, rt_uint8_t *pool, rt_size_t size)
{
    struct dfs_ramfs *ramfs;

    ramfs = dfs_ramfs_create(pool, size);
    if (ramfs == RT_NULL)
    {
        LOG_E("failed to create ramfs for %s", mount_point);
        return -RT_ENOMEM;
    }

    if (dfs_mount(RT_NULL, mount_point, "ram", 0, (const void *)ramfs) != 0)
    {
        LOG_E("failed to mount ramfs on %s", mount_point);
        return -RT_ERROR;
    }

    LOG_I("ramfs mounted on \"%s\".", mount_point);
    return RT_EOK;
}
#endif

int filesystem_init(void)
{
    if (dfs_mount(RT_NULL, "/", "rom", 0, (const void *)&romfs_root) != 0)
    {
        LOG_E("failed to mount romfs on \"/\"");
        return -RT_ERROR;
    }

    LOG_I("romfs mounted on \"/\".");

#if defined(RT_USING_DFS_RAMFS) && defined(BOARD_USING_EXTERNAL_HYPERRAM) && defined(BSP_USING_SPIM0)
    mount_ramfs("/hyperram", (rt_uint8_t *)SPIM_HYPER_DMM0_ADDR, BOARD_USING_HYPERRAM_SIZE);
#endif

    return RT_EOK;
}
INIT_ENV_EXPORT(filesystem_init);

#elif defined(PKG_USING_RAMDISK) && defined(BOARD_USING_EXTERNAL_HYPERRAM) && defined(BSP_USING_SPIM0)
#include "drv_memheap.h"

extern rt_err_t ramdisk_init(const char *dev_name, rt_uint8_t *disk_addr, rt_size_t block_size, rt_size_t num_block);
int ramdisk_device_init(void)
{
    rt_err_t result = RT_EOK;

#define DEF_RAMDISK_SIZE    (1 * 1024 * 1024)

    void *pvRAMDiskStart = rt_memheap_alloc(nu_memheap_get(NU_MEMHEAP_SPIM0), DEF_RAMDISK_SIZE);
    RT_ASSERT(pvRAMDiskStart != RT_NULL);

    result = ramdisk_init(RAMDISK_NAME, (rt_uint8_t *)pvRAMDiskStart, 512, DEF_RAMDISK_SIZE / 512);
    RT_ASSERT(result == RT_EOK);

    return 0;
}
INIT_DEVICE_EXPORT(ramdisk_device_init);

/* Recursive mkdir */
static int mkdir_p(const char *dir, const mode_t mode)
{
    int ret = -1;
    char *tmp = NULL;
    char *p = NULL;
    struct stat sb;
    rt_size_t len;

    if (!dir)
        goto exit_mkdir_p;

    len = strlen(dir);
    tmp = rt_strdup(dir);

    if (tmp[len - 1] == '/')
    {
        tmp[len - 1] = '\0';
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

    for (p = tmp + 1; p - tmp <= len; p++)
    {
        if ((*p == '/') || (p - tmp == len))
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
            if (p - tmp != len)
                *p = '/';
        }
    }

    ret = 0;

exit_mkdir_p:

    if (tmp)
        rt_free(tmp);

    return ret;
}

int filesystem_init(void)
{
    rt_err_t result = RT_EOK;

    if (!rt_device_find(RAMDISK_NAME))
    {
        LOG_E("cannot find %s device", RAMDISK_NAME);
    }
    else
    {
        result = (rt_err_t)dfs_mkfs("elm", RAMDISK_NAME);
        RT_ASSERT(result == RT_EOK);

        if (dfs_mount(RAMDISK_NAME, "/", "elm", 0, RT_NULL) == 0)
        {
            LOG_I("ramdisk mounted on \"/\".");

            mkdir_p("/mnt", 0x777);
            mkdir_p("/cache", 0x777);
            mkdir_p("/download", 0x777);
            mkdir_p("/mnt/ram_usbd", 0x777);
            mkdir_p("/mnt/filesystem", 0x777);
            mkdir_p("/mnt/sd0", 0x777);
            mkdir_p("/mnt/sd0p0", 0x777);
            mkdir_p("/mnt/sd0p1", 0x777);
            mkdir_p("/mnt/udisk", 0x777);
        }
        else
        {
            LOG_E("Failed to mount %s", RAMDISK_NAME);
        }
    }

    return -result;
}
INIT_ENV_EXPORT(filesystem_init);
#endif

#endif /* defined(RT_USING_DFS) */

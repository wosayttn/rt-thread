/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(NU_PKG_USING_DHARA) || defined(PKG_USING_DHARA)

#include "nu_dhara.h"
#include <rtdevice.h>
#include <rtthread.h>

#if defined(RT_USING_DFS)
#include <dfs_file.h>
#include <dfs_fs.h>
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "nu.dhara"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* Types / Structures ---------------------------------------------------------*/
struct nu_dhara_slot
{
    struct dhara_rt_device dev;
    char blk_name[RT_NAME_MAX];
    char mtd_name[RT_NAME_MAX];
    rt_uint8_t gc_ratio;
    rt_bool_t in_use;
};

/* Static Variables ----------------------------------------------------------*/
static struct nu_dhara_slot s_dhara_slots[NU_DHARA_MAX_DEVS];
static struct rt_mutex s_slot_lock;
static rt_bool_t s_slot_lock_ready = RT_FALSE;

/* Functions Implementation --------------------------------------------------*/
static int nu_dhara_lock_init(void)
{
    rt_err_t ret = RT_EOK;

    rt_enter_critical();
    if (!s_slot_lock_ready)
    {
        ret = rt_mutex_init(&s_slot_lock, "nudhara", RT_IPC_FLAG_PRIO);
        if (ret == RT_EOK)
        {
            s_slot_lock_ready = RT_TRUE;
        }
    }
    rt_exit_critical();

    return (int)ret;
}
INIT_PREV_EXPORT(nu_dhara_lock_init);

static rt_err_t nu_dhara_lock_take(void)
{
    if (!s_slot_lock_ready)
    {
        if (nu_dhara_lock_init() != RT_EOK)
        {
            return -RT_ERROR;
        }
    }

    return rt_mutex_take(&s_slot_lock, RT_WAITING_FOREVER);
}

static void nu_dhara_lock_release(void)
{
    if (s_slot_lock_ready)
    {
        rt_mutex_release(&s_slot_lock);
    }
}

static struct nu_dhara_slot *nu_dhara_find_slot_locked(const char *blk_name)
{
    rt_uint32_t i;

    if (blk_name == RT_NULL)
    {
        return RT_NULL;
    }

    for (i = 0U; i < NU_DHARA_MAX_DEVS; i++)
    {
        if (s_dhara_slots[i].in_use &&
            (rt_strncmp(s_dhara_slots[i].blk_name, blk_name, RT_NAME_MAX) == 0))
        {
            return &s_dhara_slots[i];
        }
    }

    return RT_NULL;
}

static struct nu_dhara_slot *nu_dhara_alloc_slot_locked(void)
{
    rt_uint32_t i;

    for (i = 0U; i < NU_DHARA_MAX_DEVS; i++)
    {
        if (!s_dhara_slots[i].in_use)
        {
            rt_memset(&s_dhara_slots[i], 0, sizeof(s_dhara_slots[i]));
            return &s_dhara_slots[i];
        }
    }

    return RT_NULL;
}

rt_err_t nu_dhara_register_mtd(const char *blk_name,
                               const char *mtd_name,
                               rt_uint8_t gc_ratio)
{
#if defined(PKG_DHARA_USING_MTD_NAND)
    struct nu_dhara_slot *slot;
    rt_uint8_t ratio = (gc_ratio != 0U) ? gc_ratio : (rt_uint8_t)PKG_DHARA_GC_RATIO;
    rt_err_t ret;

    if ((blk_name == RT_NULL) || (mtd_name == RT_NULL))
    {
        return -RT_EINVAL;
    }

    ret = nu_dhara_lock_take();
    if (ret != RT_EOK)
    {
        return ret;
    }

    slot = nu_dhara_find_slot_locked(blk_name);
    if (slot != RT_NULL)
    {
        ret = (rt_strncmp(slot->mtd_name, mtd_name, RT_NAME_MAX) == 0) ? RT_EOK : -RT_EBUSY;
        nu_dhara_lock_release();
        return ret;
    }

    if (rt_device_find(blk_name) != RT_NULL)
    {
        nu_dhara_lock_release();
        return -RT_EBUSY;
    }

    slot = nu_dhara_alloc_slot_locked();
    if (slot == RT_NULL)
    {
        nu_dhara_lock_release();
        return -RT_ENOMEM;
    }

    ret = dhara_rt_mtd_register(&slot->dev, blk_name, mtd_name, ratio);
    if (ret == RT_EOK)
    {
        rt_strncpy(slot->blk_name, blk_name, RT_NAME_MAX - 1U);
        slot->blk_name[RT_NAME_MAX - 1U] = '\0';
        rt_strncpy(slot->mtd_name, mtd_name, RT_NAME_MAX - 1U);
        slot->mtd_name[RT_NAME_MAX - 1U] = '\0';
        slot->gc_ratio = ratio;
        slot->in_use = RT_TRUE;
    }

    nu_dhara_lock_release();
    return ret;
#else
    RT_UNUSED(blk_name);
    RT_UNUSED(mtd_name);
    RT_UNUSED(gc_ratio);
    return -RT_ENOSYS;
#endif
}

rt_err_t nu_dhara_register_mtd_range(const char *blk_name,
                                     const char *mtd_name,
                                     rt_uint32_t start_block,
                                     rt_uint32_t block_count,
                                     rt_uint8_t gc_ratio)
{
#if defined(PKG_DHARA_USING_MTD_NAND)
    struct nu_dhara_slot *slot;
    rt_uint8_t ratio = (gc_ratio != 0U) ? gc_ratio : (rt_uint8_t)PKG_DHARA_GC_RATIO;
    rt_err_t ret;

    if ((blk_name == RT_NULL) || (mtd_name == RT_NULL) || (block_count == 0U))
    {
        return -RT_EINVAL;
    }

    ret = nu_dhara_lock_take();
    if (ret != RT_EOK)
    {
        return ret;
    }

    if ((nu_dhara_find_slot_locked(blk_name) != RT_NULL) ||
        (rt_device_find(blk_name) != RT_NULL))
    {
        nu_dhara_lock_release();
        return -RT_EBUSY;
    }

    slot = nu_dhara_alloc_slot_locked();
    if (slot == RT_NULL)
    {
        nu_dhara_lock_release();
        return -RT_ENOMEM;
    }

    ret = dhara_rt_mtd_register_range(&slot->dev, blk_name, mtd_name,
                                      start_block, block_count, ratio);
    if (ret == RT_EOK)
    {
        rt_strncpy(slot->blk_name, blk_name, RT_NAME_MAX - 1U);
        slot->blk_name[RT_NAME_MAX - 1U] = '\0';
        rt_strncpy(slot->mtd_name, mtd_name, RT_NAME_MAX - 1U);
        slot->mtd_name[RT_NAME_MAX - 1U] = '\0';
        slot->gc_ratio = ratio;
        slot->in_use = RT_TRUE;
    }

    nu_dhara_lock_release();
    return ret;
#else
    RT_UNUSED(blk_name);
    RT_UNUSED(mtd_name);
    RT_UNUSED(start_block);
    RT_UNUSED(block_count);
    RT_UNUSED(gc_ratio);
    return -RT_ENOSYS;
#endif
}

rt_err_t nu_dhara_unregister_blk(const char *blk_name)
{
    struct nu_dhara_slot *slot;
    rt_err_t ret;

    if (blk_name == RT_NULL)
    {
        return -RT_EINVAL;
    }

    ret = nu_dhara_lock_take();
    if (ret != RT_EOK)
    {
        return ret;
    }

    slot = nu_dhara_find_slot_locked(blk_name);
    if (slot == RT_NULL)
    {
        nu_dhara_lock_release();
        return -RT_ENOENT;
    }

    ret = dhara_rt_blk_unregister(&slot->dev);
    if (ret == RT_EOK)
    {
        rt_memset(slot, 0, sizeof(*slot));
    }

    nu_dhara_lock_release();
    return ret;
}

struct dhara_rt_device *nu_dhara_find_by_blk(const char *blk_name)
{
    struct nu_dhara_slot *slot;
    struct dhara_rt_device *dev = RT_NULL;

    if (nu_dhara_lock_take() != RT_EOK)
    {
        return RT_NULL;
    }

    slot = nu_dhara_find_slot_locked(blk_name);
    if (slot != RT_NULL)
    {
        dev = &slot->dev;
    }

    nu_dhara_lock_release();
    return dev;
}

const char *nu_dhara_get_mtd_name(const char *blk_name)
{
    struct nu_dhara_slot *slot;
    const char *mtd_name = RT_NULL;

    if (nu_dhara_lock_take() != RT_EOK)
    {
        return RT_NULL;
    }

    slot = nu_dhara_find_slot_locked(blk_name);
    if (slot != RT_NULL)
    {
        mtd_name = slot->mtd_name;
    }

    nu_dhara_lock_release();
    return mtd_name;
}

rt_err_t nu_dhara_mount_fatfs(const char *mtd_name,
                              const char *blk_name,
                              const char *mnt_path,
                              rt_bool_t auto_mkfs)
{
#if defined(RT_USING_DFS) && defined(RT_USING_DFS_ELMFAT)
    rt_device_t blk_dev;
    const char *mounted;
    rt_err_t ret;

    if ((mtd_name == RT_NULL) || (blk_name == RT_NULL) || (mnt_path == RT_NULL))
    {
        return -RT_EINVAL;
    }

    if (rt_device_find(mtd_name) == RT_NULL)
    {
        LOG_D("MTD '%s' not found; skip mounting '%s'.", mtd_name, mnt_path);
        return -RT_ENOENT;
    }

    ret = nu_dhara_register_mtd(blk_name, mtd_name, (rt_uint8_t)PKG_DHARA_GC_RATIO);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to register Dhara '%s' on '%s' (%d).", blk_name, mtd_name, ret);
        return ret;
    }

    blk_dev = rt_device_find(blk_name);
    if (blk_dev == RT_NULL)
    {
        return -RT_ENOENT;
    }

    mounted = dfs_filesystem_get_mounted_path(blk_dev);
    if (mounted != RT_NULL)
    {
        return RT_EOK;
    }

    if (dfs_mount(blk_name, mnt_path, "elm", 0, RT_NULL) == 0)
    {
        LOG_I("mounted %s (%s) on \"%s\" with elmfat.", blk_name, mtd_name, mnt_path);
        return RT_EOK;
    }

    if (auto_mkfs)
    {
        LOG_I("formatting %s (%s) with elmfat...", blk_name, mtd_name);
        if ((dfs_mkfs("elm", blk_name) == 0) &&
            (dfs_mount(blk_name, mnt_path, "elm", 0, RT_NULL) == 0))
        {
            LOG_I("formatted and mounted %s on \"%s\".", blk_name, mnt_path);
            return RT_EOK;
        }
        LOG_E("Failed to format/mount %s on \"%s\".", blk_name, mnt_path);
        return -RT_EIO;
    }

    LOG_W("'%s' (%s) not formatted yet; run 'mkfs -t elm %s' to format.",
          mnt_path, blk_name, blk_name);
    return -RT_ERROR;
#else
    RT_UNUSED(mtd_name);
    RT_UNUSED(blk_name);
    RT_UNUSED(mnt_path);
    RT_UNUSED(auto_mkfs);
    return -RT_ENOSYS;
#endif
}

#if defined(RT_USING_DFS) && defined(RT_USING_DFS_ROMFS)
static const char *nu_dhara_pick_mnt(const char *preferred, const char *fallback)
{
    struct stat st;

    if (dfs_file_stat(preferred, &st) == 0)
    {
        return preferred;
    }

    return fallback;
}
#endif

int nu_dhara_mnt_init(void)
{
#if defined(RT_USING_DFS) && defined(RT_USING_DFS_ELMFAT) && !defined(PKG_USING_DFS_YAFFS)
#if defined(RT_USING_DFS_ROMFS)
    const char *nand_mnt = nu_dhara_pick_mnt("/spinand", "/nand");
    const char *nfi_mnt = nu_dhara_pick_mnt("/rawnand", "/nfi");
#else
    const char *nand_mnt = "/";
    const char *nfi_mnt = "/";
#endif

    if (rt_device_find("nand1") != RT_NULL)
    {
        (void)nu_dhara_mount_fatfs("nand1", "blk_nand1", nand_mnt, RT_FALSE);
    }

    if (rt_device_find("rawnd1") != RT_NULL)
    {
#if defined(RT_USING_DFS_ROMFS)
        (void)nu_dhara_mount_fatfs("rawnd1", "blk_rawnd1", nfi_mnt, RT_FALSE);
#else
        if (rt_device_find("nand1") == RT_NULL)
        {
            (void)nu_dhara_mount_fatfs("rawnd1", "blk_rawnd1", nfi_mnt, RT_FALSE);
        }
#endif
    }
#endif
    return 0;
}

#endif /* defined(NU_PKG_USING_DHARA) || defined(PKG_USING_DHARA) */

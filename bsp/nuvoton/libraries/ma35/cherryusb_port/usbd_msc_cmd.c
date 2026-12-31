/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(RT_USING_CHERRYUSB) && defined(RT_CHERRYUSB_DEVICE) && \
    defined(RT_CHERRYUSB_DEVICE_MSC) && (defined(BSP_USING_USBD) || defined(BSP_USING_HSUSBD)) && \
    !defined(RT_CHERRYUSB_DEVICE_MSC_BLKDEV) && \
    !defined(RT_CHERRYUSB_DEVICE_TEMPLATE_MSC) && \
    !defined(RT_CHERRYUSB_DEVICE_TEMPLATE_MSC_BLKDEV) && \
    !defined(RT_CHERRYUSB_DEVICE_TEMPLATE_CDC_ACM_MSC) && \
    !defined(RT_CHERRYUSB_DEVICE_TEMPLATE_CDC_ACM_MSC_HID)

#include "NuMicro.h"
#include "drv_cherryusb.h"
#include "usb_config.h"
#include "usbd_core.h"
#include "usbd_msc.h"
#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>
#include <string.h>

#if defined(RT_USING_DFS)
#include <dfs_fs.h>
#include <sys/stat.h>
#endif

#if defined(RT_USING_SYSTEM_WORKQUEUE)
#include <ipc/workqueue.h>
#endif

#if defined(NU_PKG_USING_DHARA) || defined(PKG_USING_DHARA)
#include "nu_dhara.h"
#endif

#ifndef CONFIG_USBDEV_MSC_THREAD
#error "CONFIG_USBDEV_MSC_THREAD must be enabled in usb_config.h so MSC block I/O runs in thread context"
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "usbd.msc"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define USBD_MSC_BUSID          0U
#define USBD_MSC_IN_EP          0x81U
#define USBD_MSC_OUT_EP         0x01U

#define USBD_MSC_VID            0x0416U
#define USBD_MSC_PID            0x5020U
#define USBD_MSC_MAX_POWER      100U

#define USBD_MSC_HS_MPS         512U
#define USBD_MSC_FS_MPS         64U
#define USBD_MSC_CONFIG_SIZE    (9U + MSC_DESCRIPTOR_LEN)

#define USBD_MSC_AUTO_SYNC_MS   500U
#define USBD_MSC_PATH_MAX       48U
#define USBD_MSC_SERIAL_LEN     24U

/* Types / Structures ---------------------------------------------------------*/
struct nu_msc_lun_ctx
{
    rt_bool_t in_use;
    rt_bool_t readonly;
    rt_bool_t dirty;
    rt_bool_t eject_logged;
    rt_device_t blk_dev;
    char target[16];
    char dev_name[RT_NAME_MAX];
    char orig_mnt_dev[RT_NAME_MAX];
    char mnt_path[USBD_MSC_PATH_MAX];
    rt_uint32_t sector_size;
    rt_uint32_t sector_count;
    rt_uint64_t read_sectors;
    rt_uint64_t write_sectors;
    rt_uint32_t io_errors;
};

struct nu_msc_remount_entry
{
    char orig_mnt_dev[RT_NAME_MAX];
    char dev_name[RT_NAME_MAX];
    char mnt_path[USBD_MSC_PATH_MAX];
};

/* Static Function Prototypes ------------------------------------------------*/
static const uint8_t *msc_device_descriptor_cb(uint8_t speed);
static const uint8_t *msc_config_descriptor_cb(uint8_t speed);
static const uint8_t *msc_device_qualifier_cb(uint8_t speed);
static const uint8_t *msc_other_speed_descriptor_cb(uint8_t speed);
static const char *msc_string_descriptor_cb(uint8_t speed, uint8_t index);
static void msc_usbd_event_handler(uint8_t busid, uint8_t event);

static int nu_usbd_msc_init(void);
static rt_err_t msc_ensure_init(void);
static void msc_build_serial_string(void);
static rt_err_t msc_sync_blk_dev(rt_device_t dev);
static rt_err_t msc_sync_all_locked(rt_bool_t dirty_only);

#if defined(RT_USING_SYSTEM_WORKQUEUE)
static void msc_sync_work_fn(struct rt_work *work, void *work_data);
#endif

#if defined(RT_USING_DFS)
static rt_bool_t msc_lookup_mounted_blk_dev(const char *mnt_path,
                                            char *dev_name_out,
                                            rt_size_t dev_name_sz);
static rt_bool_t msc_is_exact_path_mounted(const char *mnt_path);
static rt_bool_t msc_dir_exists(const char *mnt_path);
static rt_err_t msc_unmount_exact_path(const char *mnt_path);
static rt_err_t msc_unmount_device_and_siblings(rt_device_t blk_dev,
                                                const char *dev_name,
                                                const char *known_mnt_path,
                                                char *resolved_mnt_out,
                                                rt_size_t resolved_mnt_sz,
                                                char *orig_mnt_dev_out,
                                                rt_size_t orig_mnt_dev_sz);
static void msc_remount_target(const char *orig_mnt_dev,
                               const char *dev_name,
                               const char *mnt_path);
#endif

static rt_err_t msc_resolve_target(const char *target_arg,
                                   char *canonical_target,
                                   rt_size_t canonical_sz,
                                   char *dev_name,
                                   rt_size_t dev_name_sz,
                                   char *mnt_path,
                                   rt_size_t mnt_path_sz);
static rt_bool_t msc_is_duplicate_lun(const struct nu_msc_lun_ctx *luns,
                                      rt_uint8_t count,
                                      const char *dev_name);
static rt_err_t msc_prepare_one_lun(struct nu_msc_lun_ctx *lun,
                                    const char *target_arg,
                                    rt_bool_t readonly,
                                    rt_bool_t quiet_missing);
static void msc_rollback_prepared_luns(struct nu_msc_lun_ctx *luns, rt_uint8_t count);
static rt_err_t msc_stop_session_locked(rt_bool_t restore_default_usbd);
static rt_err_t msc_start_session(const char *target_arg, rt_bool_t readonly);
static rt_err_t msc_stop_session(rt_bool_t restore_default_usbd);

/* Static Variables ----------------------------------------------------------*/
static const uint8_t s_msc_device_descriptor[] =
{
    USB_DEVICE_DESCRIPTOR_INIT(USB_2_0, 0x00, 0x00, 0x00, USBD_MSC_VID, USBD_MSC_PID, 0x0200, 0x01)
};

static const uint8_t s_msc_hs_config_descriptor[] =
{
    USB_CONFIG_DESCRIPTOR_INIT(USBD_MSC_CONFIG_SIZE, 0x01, 0x01, USB_CONFIG_BUS_POWERED, USBD_MSC_MAX_POWER),
    MSC_DESCRIPTOR_INIT(0x00, USBD_MSC_OUT_EP, USBD_MSC_IN_EP, USBD_MSC_HS_MPS, 0x02)
};

static const uint8_t s_msc_fs_config_descriptor[] =
{
    USB_CONFIG_DESCRIPTOR_INIT(USBD_MSC_CONFIG_SIZE, 0x01, 0x01, USB_CONFIG_BUS_POWERED, USBD_MSC_MAX_POWER),
    MSC_DESCRIPTOR_INIT(0x00, USBD_MSC_OUT_EP, USBD_MSC_IN_EP, USBD_MSC_FS_MPS, 0x02)
};

static const uint8_t s_msc_other_speed_from_hs[] =
{
    USB_OTHER_SPEED_CONFIG_DESCRIPTOR_INIT(USBD_MSC_CONFIG_SIZE, 0x01, 0x01, USB_CONFIG_BUS_POWERED, USBD_MSC_MAX_POWER),
    MSC_DESCRIPTOR_INIT(0x00, USBD_MSC_OUT_EP, USBD_MSC_IN_EP, USBD_MSC_FS_MPS, 0x02)
};

static const uint8_t s_msc_other_speed_from_fs[] =
{
    USB_OTHER_SPEED_CONFIG_DESCRIPTOR_INIT(USBD_MSC_CONFIG_SIZE, 0x01, 0x01, USB_CONFIG_BUS_POWERED, USBD_MSC_MAX_POWER),
    MSC_DESCRIPTOR_INIT(0x00, USBD_MSC_OUT_EP, USBD_MSC_IN_EP, USBD_MSC_HS_MPS, 0x02)
};

static const uint8_t s_msc_device_qualifier[] =
{
    0x0A,
    USB_DESCRIPTOR_TYPE_DEVICE_QUALIFIER,
    0x00,
    0x02,
    0x00,
    0x00,
    0x00,
    0x40,
    0x01,
    0x00
};

static char s_msc_serial_str[USBD_MSC_SERIAL_LEN] = "041635D10001";

static const struct usb_descriptor s_msc_usb_descriptor =
{
    .device_descriptor_callback         = msc_device_descriptor_cb,
    .config_descriptor_callback         = msc_config_descriptor_cb,
    .device_quality_descriptor_callback = msc_device_qualifier_cb,
    .other_speed_descriptor_callback    = msc_other_speed_descriptor_cb,
    .string_descriptor_callback         = msc_string_descriptor_cb,
};

static struct usbd_interface s_msc_intf;
static struct rt_mutex s_msc_session_lock;
static struct rt_mutex s_msc_lock;
static rt_bool_t s_msc_init_done = RT_FALSE;

static volatile rt_bool_t s_msc_active = RT_FALSE;
static volatile rt_bool_t s_msc_stopping = RT_FALSE;
static rt_bool_t s_msc_readonly = RT_FALSE;
static rt_uint8_t s_lun_count = 0U;
static struct nu_msc_lun_ctx s_luns[CONFIG_USBDEV_MSC_MAX_LUN];

#if defined(RT_USING_SYSTEM_WORKQUEUE)
static struct rt_work s_sync_work;
#endif

/* Functions Implementation --------------------------------------------------*/
static const uint8_t *msc_device_descriptor_cb(uint8_t speed)
{
    RT_UNUSED(speed);
    return s_msc_device_descriptor;
}

static const uint8_t *msc_config_descriptor_cb(uint8_t speed)
{
    if (speed == USB_SPEED_HIGH)
    {
        return s_msc_hs_config_descriptor;
    }

    return s_msc_fs_config_descriptor;
}

static const uint8_t *msc_device_qualifier_cb(uint8_t speed)
{
    RT_UNUSED(speed);
    return s_msc_device_qualifier;
}

static const uint8_t *msc_other_speed_descriptor_cb(uint8_t speed)
{
    if (speed == USB_SPEED_HIGH)
    {
        return s_msc_other_speed_from_hs;
    }

    return s_msc_other_speed_from_fs;
}

static const char *msc_string_descriptor_cb(uint8_t speed, uint8_t index)
{
    static const char s_langid[] = { 0x09, 0x04, 0x00 };

    RT_UNUSED(speed);

    switch (index)
    {
    case 0U:
        return s_langid;
    case 1U:
        return "Nuvoton";
    case 2U:
        return "MA35D1 USB MSC";
    case 3U:
        return s_msc_serial_str;
    default:
        return RT_NULL;
    }
}

static void msc_usbd_event_handler(uint8_t busid, uint8_t event)
{
    RT_UNUSED(busid);
    RT_UNUSED(event);
}

static void msc_build_serial_string(void)
{
    uint32_t pdid = SYS->PDID;
    uint32_t mac_hi = SYS->MACAD0HSR & 0xFFFFU;
    uint32_t mac_lo = SYS->MACAD0LSR;

    if ((mac_hi != 0U) || (mac_lo != 0U))
    {
        rt_snprintf(s_msc_serial_str, sizeof(s_msc_serial_str),
                    "%08X%04X%08X",
                    (unsigned int)pdid,
                    (unsigned int)mac_hi,
                    (unsigned int)mac_lo);
    }
    else if (pdid != 0U)
    {
        rt_snprintf(s_msc_serial_str, sizeof(s_msc_serial_str),
                    "%08X35D10001",
                    (unsigned int)pdid);
    }
    else
    {
        rt_strncpy(s_msc_serial_str, "041635D10001", sizeof(s_msc_serial_str) - 1U);
        s_msc_serial_str[sizeof(s_msc_serial_str) - 1U] = '\0';
    }
}

static int nu_usbd_msc_init(void)
{
    rt_err_t ret = RT_EOK;

    rt_enter_critical();
    if (!s_msc_init_done)
    {
        ret = rt_mutex_init(&s_msc_session_lock, "mscsess", RT_IPC_FLAG_PRIO);
        if (ret == RT_EOK)
        {
            ret = rt_mutex_init(&s_msc_lock, "usbdmsc", RT_IPC_FLAG_PRIO);
            if (ret != RT_EOK)
            {
                rt_mutex_detach(&s_msc_session_lock);
            }
        }
        if (ret == RT_EOK)
        {
#if defined(RT_USING_SYSTEM_WORKQUEUE)
            rt_work_init(&s_sync_work, msc_sync_work_fn, RT_NULL);
#endif
            msc_build_serial_string();
            s_msc_init_done = RT_TRUE;
        }
    }
    rt_exit_critical();

    return (int)ret;
}
INIT_PREV_EXPORT(nu_usbd_msc_init);

static rt_err_t msc_ensure_init(void)
{
    if (!s_msc_init_done)
    {
        if (nu_usbd_msc_init() != RT_EOK)
        {
            return -RT_ERROR;
        }
    }

    return RT_EOK;
}

static rt_err_t msc_sync_blk_dev(rt_device_t dev)
{
    rt_err_t ret;

    if (dev == RT_NULL)
    {
        return -RT_EINVAL;
    }

    ret = rt_device_control(dev, RT_DEVICE_CTRL_BLK_SYNC, RT_NULL);
    if (ret == -RT_ENOSYS)
    {
        ret = RT_EOK;
    }

    return ret;
}

static rt_err_t msc_sync_all_locked(rt_bool_t dirty_only)
{
    rt_err_t final_ret = RT_EOK;
    rt_uint8_t i;

    for (i = 0U; i < s_lun_count; i++)
    {
        struct nu_msc_lun_ctx *lun = &s_luns[i];
        rt_err_t ret;

        if (!lun->in_use || (lun->blk_dev == RT_NULL) || lun->readonly)
        {
            continue;
        }

        if (dirty_only && !lun->dirty)
        {
            continue;
        }

        ret = msc_sync_blk_dev(lun->blk_dev);
        if (ret == RT_EOK)
        {
            lun->dirty = RT_FALSE;
        }
        else
        {
            LOG_E("LUN %u ('%s') sync failed (%d).", (unsigned int)i, lun->dev_name, (int)ret);
            if (final_ret == RT_EOK)
            {
                final_ret = ret;
            }
        }
    }

    return final_ret;
}

#if defined(RT_USING_SYSTEM_WORKQUEUE)
static void msc_sync_work_fn(struct rt_work *work, void *work_data)
{
    rt_bool_t any_active_unejected = RT_FALSE;
    rt_uint8_t i;

    RT_UNUSED(work);
    RT_UNUSED(work_data);

    if (!s_msc_active || s_msc_stopping)
    {
        return;
    }

    if (rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER) != RT_EOK)
    {
        return;
    }

    if (s_msc_active && !s_msc_stopping)
    {
        for (i = 0U; i < s_lun_count; i++)
        {
            struct nu_msc_lun_ctx *lun = &s_luns[i];

            if (!lun->in_use)
            {
                continue;
            }

            if (usbd_msc_get_lun_popup(USBD_MSC_BUSID, i))
            {
                if (!lun->eject_logged)
                {
                    if (!s_msc_readonly && !lun->readonly && (lun->blk_dev != RT_NULL))
                    {
                        if (msc_sync_blk_dev(lun->blk_dev) == RT_EOK)
                        {
                            lun->dirty = RT_FALSE;
                        }
                    }
                    lun->eject_logged = RT_TRUE;
                    LOG_I("USB host ejected LUN %u ('%s'); cache committed.",
                          (unsigned int)i, lun->dev_name);
                }
            }
            else
            {
                lun->eject_logged = RT_FALSE;
                any_active_unejected = RT_TRUE;
            }
        }

        (void)msc_sync_all_locked(RT_TRUE);
    }

    rt_mutex_release(&s_msc_lock);

    if (any_active_unejected && s_msc_active && !s_msc_stopping)
    {
        (void)rt_work_submit(&s_sync_work, rt_tick_from_millisecond(USBD_MSC_AUTO_SYNC_MS));
    }
}
#endif /* RT_USING_SYSTEM_WORKQUEUE */

void usbd_msc_get_cap(uint8_t busid, uint8_t lun, uint32_t *block_num, uint32_t *block_size)
{
    RT_UNUSED(busid);

    if ((block_num == RT_NULL) || (block_size == RT_NULL))
    {
        return;
    }

    *block_num = 0U;
    *block_size = 512U;

    if (msc_ensure_init() != RT_EOK)
    {
        return;
    }

    if (rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER) == RT_EOK)
    {
        if ((lun < s_lun_count) && s_luns[lun].in_use)
        {
            *block_num = s_luns[lun].sector_count;
            *block_size = s_luns[lun].sector_size;
        }
        rt_mutex_release(&s_msc_lock);
    }
}

int usbd_msc_sector_read(uint8_t busid, uint8_t lun, uint32_t sector, uint8_t *buffer, uint32_t length)
{
    struct nu_msc_lun_ctx *lun_ctx;
    rt_uint32_t sector_cnt;
    rt_ssize_t nread;
    int rc = -1;

    RT_UNUSED(busid);

    if (!s_msc_active || s_msc_stopping || (buffer == RT_NULL))
    {
        return -1;
    }

    if (rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER) != RT_EOK)
    {
        return -1;
    }

    if (s_msc_active && !s_msc_stopping && (lun < s_lun_count) && s_luns[lun].in_use)
    {
        lun_ctx = &s_luns[lun];
        if ((lun_ctx->blk_dev != RT_NULL) &&
            (lun_ctx->sector_size > 0U) &&
            ((length % lun_ctx->sector_size) == 0U))
        {
            sector_cnt = length / lun_ctx->sector_size;
            if (sector_cnt == 0U)
            {
                rc = 0;
            }
            else if (((rt_uint64_t)sector + (rt_uint64_t)sector_cnt) <= (rt_uint64_t)lun_ctx->sector_count)
            {
                nread = rt_device_read(lun_ctx->blk_dev, (rt_off_t)sector, buffer, (rt_size_t)sector_cnt);
                if (nread == (rt_ssize_t)sector_cnt)
                {
                    lun_ctx->read_sectors += (rt_uint64_t)sector_cnt;
                    rc = 0;
                }
                else
                {
                    lun_ctx->io_errors++;
                    LOG_E("LUN %u ('%s') read failed at LBA %u cnt %u (got %ld).",
                          (unsigned int)lun, lun_ctx->dev_name,
                          (unsigned int)sector, (unsigned int)sector_cnt, (long)nread);
                }
            }
        }
    }

    rt_mutex_release(&s_msc_lock);
    return rc;
}

int usbd_msc_sector_write(uint8_t busid, uint8_t lun, uint32_t sector, uint8_t *buffer, uint32_t length)
{
    struct nu_msc_lun_ctx *lun_ctx;
    rt_uint32_t sector_cnt;
    rt_ssize_t nwritten;
    rt_bool_t schedule_sync = RT_FALSE;
    int rc = -1;

    RT_UNUSED(busid);

    if (!s_msc_active || s_msc_stopping || (buffer == RT_NULL))
    {
        return -1;
    }

    if (rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER) != RT_EOK)
    {
        return -1;
    }

    if (s_msc_active && !s_msc_stopping && (lun < s_lun_count) && s_luns[lun].in_use)
    {
        lun_ctx = &s_luns[lun];
        if (!s_msc_readonly &&
            !lun_ctx->readonly &&
            (lun_ctx->blk_dev != RT_NULL) &&
            (lun_ctx->sector_size > 0U) &&
            ((length % lun_ctx->sector_size) == 0U))
        {
            sector_cnt = length / lun_ctx->sector_size;
            if (sector_cnt == 0U)
            {
                rc = 0;
            }
            else if (((rt_uint64_t)sector + (rt_uint64_t)sector_cnt) <= (rt_uint64_t)lun_ctx->sector_count)
            {
                nwritten = rt_device_write(lun_ctx->blk_dev, (rt_off_t)sector, buffer, (rt_size_t)sector_cnt);
                if (nwritten == (rt_ssize_t)sector_cnt)
                {
                    lun_ctx->write_sectors += (rt_uint64_t)sector_cnt;
                    lun_ctx->dirty = RT_TRUE;
                    if (!usbd_msc_get_lun_popup(busid, lun))
                    {
                        lun_ctx->eject_logged = RT_FALSE;
                    }
                    schedule_sync = RT_TRUE;
                    rc = 0;
                }
                else
                {
                    lun_ctx->io_errors++;
                    LOG_E("LUN %u ('%s') write failed at LBA %u cnt %u (got %ld).",
                          (unsigned int)lun, lun_ctx->dev_name,
                          (unsigned int)sector, (unsigned int)sector_cnt, (long)nwritten);
                }
            }
        }
    }

    rt_mutex_release(&s_msc_lock);

#if defined(RT_USING_SYSTEM_WORKQUEUE)
    if (schedule_sync && s_msc_active && !s_msc_stopping)
    {
        (void)rt_work_submit(&s_sync_work, rt_tick_from_millisecond(USBD_MSC_AUTO_SYNC_MS));
    }
#else
    RT_UNUSED(schedule_sync);
#endif

    return rc;
}

int usbd_msc_sector_sync(uint8_t busid, uint8_t lun)
{
    struct nu_msc_lun_ctx *lun_ctx;
    rt_err_t sret;
    int rc = -1;

    if (!s_msc_active || s_msc_stopping)
    {
        return -1;
    }

    if (rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER) != RT_EOK)
    {
        return -1;
    }

    if (s_msc_active && !s_msc_stopping && (lun < s_lun_count) && s_luns[lun].in_use)
    {
        lun_ctx = &s_luns[lun];
        if (!usbd_msc_get_lun_popup(busid, lun))
        {
            lun_ctx->eject_logged = RT_FALSE;
        }

        if (!s_msc_readonly && !lun_ctx->readonly && (lun_ctx->blk_dev != RT_NULL))
        {
            sret = msc_sync_blk_dev(lun_ctx->blk_dev);
            if (sret == RT_EOK)
            {
                lun_ctx->dirty = RT_FALSE;
                rc = 0;
            }
            else
            {
                lun_ctx->io_errors++;
                LOG_E("LUN %u ('%s') sync failed (%d).",
                      (unsigned int)lun, lun_ctx->dev_name, (int)sret);
            }
        }
        else
        {
            rc = 0;
        }

        if ((rc == 0) && usbd_msc_get_lun_popup(busid, lun) && !lun_ctx->eject_logged)
        {
            lun_ctx->eject_logged = RT_TRUE;
            LOG_I("USB host ejected LUN %u ('%s'); cache committed.",
                  (unsigned int)lun, lun_ctx->dev_name);
        }
    }

    rt_mutex_release(&s_msc_lock);
    return rc;
}

#if defined(RT_USING_DFS)
static rt_bool_t msc_lookup_mounted_blk_dev(const char *mnt_path,
                                            char *dev_name_out,
                                            rt_size_t dev_name_sz)
{
    struct dfs_filesystem *fs;

    if ((dev_name_out != RT_NULL) && (dev_name_sz > 0U))
    {
        dev_name_out[0] = '\0';
    }

    if ((mnt_path == RT_NULL) || (mnt_path[0] != '/') || (rt_strcmp(mnt_path, "/") == 0))
    {
        return RT_FALSE;
    }

    fs = dfs_filesystem_lookup(mnt_path);
    if ((fs != RT_NULL) &&
        (fs->path != RT_NULL) &&
        (rt_strcmp(fs->path, mnt_path) == 0) &&
        (fs->dev_id != RT_NULL) &&
        (fs->dev_id->type == RT_Device_Class_Block) &&
        (fs->dev_id->parent.name[0] != '\0'))
    {
        if ((dev_name_out != RT_NULL) && (dev_name_sz > 0U))
        {
            rt_strncpy(dev_name_out, fs->dev_id->parent.name, dev_name_sz - 1U);
            dev_name_out[dev_name_sz - 1U] = '\0';
        }
        return RT_TRUE;
    }

    return RT_FALSE;
}

static rt_bool_t msc_is_exact_path_mounted(const char *mnt_path)
{
    struct dfs_filesystem *fs;

    if ((mnt_path == RT_NULL) || (mnt_path[0] != '/') || (rt_strcmp(mnt_path, "/") == 0))
    {
        return RT_FALSE;
    }

    fs = dfs_filesystem_lookup(mnt_path);
    if ((fs != RT_NULL) && (fs->path != RT_NULL) && (rt_strcmp(fs->path, mnt_path) == 0))
    {
        return RT_TRUE;
    }

    return RT_FALSE;
}

static rt_bool_t msc_dir_exists(const char *mnt_path)
{
    struct stat st;

    if ((mnt_path == RT_NULL) || (mnt_path[0] != '/') || (rt_strcmp(mnt_path, "/") == 0))
    {
        return RT_FALSE;
    }

    if ((stat(mnt_path, &st) == 0) && S_ISDIR(st.st_mode))
    {
        return RT_TRUE;
    }

    return RT_FALSE;
}

static rt_err_t msc_unmount_exact_path(const char *mnt_path)
{
    char path_copy[USBD_MSC_PATH_MAX];

    if (!msc_is_exact_path_mounted(mnt_path))
    {
        return RT_EOK;
    }

    rt_strncpy(path_copy, mnt_path, sizeof(path_copy) - 1U);
    path_copy[sizeof(path_copy) - 1U] = '\0';

    if (dfs_unmount(path_copy) != 0)
    {
        LOG_E("Cannot unmount '%s' (busy/open files, errno=%d); close open files first.",
              path_copy, (int)rt_get_errno());
        return -RT_EBUSY;
    }

    LOG_I("Unmounted '%s' for USB MSC export.", path_copy);
    return RT_EOK;
}

static rt_err_t msc_unmount_device_and_siblings(rt_device_t blk_dev,
                                                const char *dev_name,
                                                const char *known_mnt_path,
                                                char *resolved_mnt_out,
                                                rt_size_t resolved_mnt_sz,
                                                char *orig_mnt_dev_out,
                                                rt_size_t orig_mnt_dev_sz)
{
    const char *mounted;
    char mounted_copy[USBD_MSC_PATH_MAX];
    char base_disk[RT_NAME_MAX];
    rt_err_t ret;

    if ((resolved_mnt_out != RT_NULL) && (resolved_mnt_sz > 0U))
    {
        resolved_mnt_out[0] = '\0';
        if ((known_mnt_path != RT_NULL) && (known_mnt_path[0] != '\0'))
        {
            rt_strncpy(resolved_mnt_out, known_mnt_path, resolved_mnt_sz - 1U);
            resolved_mnt_out[resolved_mnt_sz - 1U] = '\0';
        }
    }

    mounted = dfs_filesystem_get_mounted_path(blk_dev);
    if ((mounted != RT_NULL) && (rt_strcmp(mounted, "/") != 0))
    {
        rt_strncpy(mounted_copy, mounted, sizeof(mounted_copy) - 1U);
        mounted_copy[sizeof(mounted_copy) - 1U] = '\0';

        if ((resolved_mnt_out != RT_NULL) && (resolved_mnt_sz > 0U) && (resolved_mnt_out[0] == '\0'))
        {
            rt_strncpy(resolved_mnt_out, mounted_copy, resolved_mnt_sz - 1U);
            resolved_mnt_out[resolved_mnt_sz - 1U] = '\0';
        }

        if ((orig_mnt_dev_out != RT_NULL) && (orig_mnt_dev_sz > 0U) && (orig_mnt_dev_out[0] == '\0'))
        {
            rt_strncpy(orig_mnt_dev_out, blk_dev->parent.name, orig_mnt_dev_sz - 1U);
            orig_mnt_dev_out[orig_mnt_dev_sz - 1U] = '\0';
        }

        ret = msc_unmount_exact_path(mounted_copy);
        if (ret != RT_EOK)
        {
            return ret;
        }
    }

    if ((known_mnt_path != RT_NULL) && (known_mnt_path[0] != '\0'))
    {
        if ((orig_mnt_dev_out != RT_NULL) && (orig_mnt_dev_sz > 0U) && (orig_mnt_dev_out[0] == '\0'))
        {
            (void)msc_lookup_mounted_blk_dev(known_mnt_path, orig_mnt_dev_out, orig_mnt_dev_sz);
        }

        ret = msc_unmount_exact_path(known_mnt_path);
        if (ret != RT_EOK)
        {
            return ret;
        }
    }

    /* If exporting sd0/sd1 or sd0pX/sd1pX, also ensure sibling disk/partitions are unmounted. */
    if ((dev_name != RT_NULL) && (rt_strncmp(dev_name, "sd", 2U) == 0) &&
        (dev_name[2] >= '0') && (dev_name[2] <= '9'))
    {
        int p;

        rt_snprintf(base_disk, sizeof(base_disk), "sd%c", dev_name[2]);
        for (p = -1; p < 8; p++)
        {
            char sib_name[RT_NAME_MAX];
            rt_device_t sib_dev;

            if (p < 0)
            {
                rt_strncpy(sib_name, base_disk, sizeof(sib_name) - 1U);
                sib_name[sizeof(sib_name) - 1U] = '\0';
            }
            else
            {
                rt_snprintf(sib_name, sizeof(sib_name), "%sp%d", base_disk, p);
            }

            sib_dev = rt_device_find(sib_name);
            if (sib_dev == RT_NULL)
            {
                continue;
            }

            mounted = dfs_filesystem_get_mounted_path(sib_dev);
            if ((mounted != RT_NULL) && (rt_strcmp(mounted, "/") != 0))
            {
                rt_strncpy(mounted_copy, mounted, sizeof(mounted_copy) - 1U);
                mounted_copy[sizeof(mounted_copy) - 1U] = '\0';

                if ((resolved_mnt_out != RT_NULL) && (resolved_mnt_sz > 0U) && (resolved_mnt_out[0] == '\0'))
                {
                    rt_strncpy(resolved_mnt_out, mounted_copy, resolved_mnt_sz - 1U);
                    resolved_mnt_out[resolved_mnt_sz - 1U] = '\0';
                }

                if ((orig_mnt_dev_out != RT_NULL) && (orig_mnt_dev_sz > 0U) && (orig_mnt_dev_out[0] == '\0'))
                {
                    rt_strncpy(orig_mnt_dev_out, sib_dev->parent.name, orig_mnt_dev_sz - 1U);
                    orig_mnt_dev_out[orig_mnt_dev_sz - 1U] = '\0';
                }

                ret = msc_unmount_exact_path(mounted_copy);
                if (ret != RT_EOK)
                {
                    return ret;
                }
            }
        }
    }

    return RT_EOK;
}

static void msc_remount_target(const char *orig_mnt_dev,
                               const char *dev_name,
                               const char *mnt_path)
{
    const char *fallback_dev = dev_name;
    char part0_name[RT_NAME_MAX];
    rt_device_t dev;

    if ((mnt_path == RT_NULL) || (mnt_path[0] != '/') || (rt_strcmp(mnt_path, "/") == 0))
    {
        return;
    }

    if (msc_is_exact_path_mounted(mnt_path) || !msc_dir_exists(mnt_path))
    {
        return;
    }

    /* 1. Prefer exact originally-mounted block device if recorded. */
    if ((orig_mnt_dev != RT_NULL) && (orig_mnt_dev[0] != '\0'))
    {
        dev = rt_device_find(orig_mnt_dev);
        if ((dev != RT_NULL) && (dfs_filesystem_get_mounted_path(dev) == RT_NULL))
        {
            if (dfs_mount(orig_mnt_dev, mnt_path, "elm", 0, RT_NULL) == 0)
            {
                LOG_I("Remounted '%s' on '%s'.", orig_mnt_dev, mnt_path);
                return;
            }
        }
    }

    if ((dev_name == RT_NULL) || (dev_name[0] == '\0'))
    {
        return;
    }

    /* 2. Fallback: when whole-disk sd0/sd1 was exported, prefer sdXp0 if partitioned. */
    if ((rt_strcmp(dev_name, "sd0") == 0) || (rt_strcmp(dev_name, "sd1") == 0))
    {
        rt_snprintf(part0_name, sizeof(part0_name), "%sp0", dev_name);
        if (rt_device_find(part0_name) != RT_NULL)
        {
            fallback_dev = part0_name;
        }
    }

    if ((orig_mnt_dev == RT_NULL) || (rt_strcmp(fallback_dev, orig_mnt_dev) != 0))
    {
        dev = rt_device_find(fallback_dev);
        if ((dev != RT_NULL) && (dfs_filesystem_get_mounted_path(dev) == RT_NULL))
        {
            if (dfs_mount(fallback_dev, mnt_path, "elm", 0, RT_NULL) == 0)
            {
                LOG_I("Remounted '%s' on '%s'.", fallback_dev, mnt_path);
                return;
            }
        }
    }

    if ((fallback_dev != dev_name) &&
        ((orig_mnt_dev == RT_NULL) || (rt_strcmp(dev_name, orig_mnt_dev) != 0)))
    {
        dev = rt_device_find(dev_name);
        if ((dev != RT_NULL) && (dfs_filesystem_get_mounted_path(dev) == RT_NULL))
        {
            if (dfs_mount(dev_name, mnt_path, "elm", 0, RT_NULL) == 0)
            {
                LOG_I("Remounted '%s' on '%s'.", dev_name, mnt_path);
                return;
            }
        }
    }

    LOG_W("Could not remount '%s' on '%s' (unformatted or mount failed).",
          ((orig_mnt_dev != RT_NULL) && (orig_mnt_dev[0] != '\0')) ? orig_mnt_dev : fallback_dev,
          mnt_path);
}
#endif /* RT_USING_DFS */

static rt_err_t msc_resolve_target(const char *target_arg,
                                   char *canonical_target,
                                   rt_size_t canonical_sz,
                                   char *dev_name,
                                   rt_size_t dev_name_sz,
                                   char *mnt_path,
                                   rt_size_t mnt_path_sz)
{
    rt_device_t custom_dev;

    if ((target_arg == RT_NULL) || (target_arg[0] == '\0') ||
        (canonical_target == RT_NULL) || (dev_name == RT_NULL) || (mnt_path == RT_NULL))
    {
        return -RT_EINVAL;
    }

    canonical_target[0] = '\0';
    dev_name[0] = '\0';
    mnt_path[0] = '\0';

    if ((rt_strcmp(target_arg, "nfi") == 0) || (rt_strcmp(target_arg, "rawnand") == 0))
    {
#if defined(NU_PKG_USING_DHARA) || defined(PKG_USING_DHARA)
        if ((rt_device_find("blk_rawnd1") == RT_NULL) && (rt_device_find("rawnd1") != RT_NULL))
        {
            rt_err_t dret = nu_dhara_register_mtd("blk_rawnd1", "rawnd1", 0U);
            if (dret != RT_EOK)
            {
                LOG_E("Failed to register Dhara 'blk_rawnd1' on 'rawnd1' (%d).", (int)dret);
                return dret;
            }
        }
#endif
        rt_strncpy(canonical_target, "rawnand", canonical_sz - 1U);
        canonical_target[canonical_sz - 1U] = '\0';
        rt_strncpy(dev_name, "blk_rawnd1", dev_name_sz - 1U);
        dev_name[dev_name_sz - 1U] = '\0';
        rt_strncpy(mnt_path, "/rawnand", mnt_path_sz - 1U);
        mnt_path[mnt_path_sz - 1U] = '\0';
        return (rt_device_find(dev_name) != RT_NULL) ? RT_EOK : -RT_ENOENT;
    }

    if ((rt_strcmp(target_arg, "spinand") == 0) || (rt_strcmp(target_arg, "nand") == 0))
    {
#if defined(NU_PKG_USING_DHARA) || defined(PKG_USING_DHARA)
        if ((rt_device_find("blk_nand1") == RT_NULL) && (rt_device_find("nand1") != RT_NULL))
        {
            rt_err_t dret = nu_dhara_register_mtd("blk_nand1", "nand1", 0U);
            if (dret != RT_EOK)
            {
                LOG_E("Failed to register Dhara 'blk_nand1' on 'nand1' (%d).", (int)dret);
                return dret;
            }
        }
#endif
        rt_strncpy(canonical_target, "spinand", canonical_sz - 1U);
        canonical_target[canonical_sz - 1U] = '\0';
        rt_strncpy(dev_name, "blk_nand1", dev_name_sz - 1U);
        dev_name[dev_name_sz - 1U] = '\0';
        rt_strncpy(mnt_path, "/spinand", mnt_path_sz - 1U);
        mnt_path[mnt_path_sz - 1U] = '\0';
        return (rt_device_find(dev_name) != RT_NULL) ? RT_EOK : -RT_ENOENT;
    }

    if (rt_strcmp(target_arg, "emmc") == 0)
    {
        rt_strncpy(canonical_target, "emmc", canonical_sz - 1U);
        canonical_target[canonical_sz - 1U] = '\0';
        rt_strncpy(mnt_path, "/sd1", mnt_path_sz - 1U);
        mnt_path[mnt_path_sz - 1U] = '\0';

#if defined(RT_USING_DFS)
        if (msc_lookup_mounted_blk_dev("/sd1", dev_name, dev_name_sz))
        {
            return RT_EOK;
        }
#endif
        if (rt_device_find("sd1p0") != RT_NULL)
        {
            rt_strncpy(dev_name, "sd1p0", dev_name_sz - 1U);
            dev_name[dev_name_sz - 1U] = '\0';
            return RT_EOK;
        }
        if (rt_device_find("sd1") != RT_NULL)
        {
            rt_strncpy(dev_name, "sd1", dev_name_sz - 1U);
            dev_name[dev_name_sz - 1U] = '\0';
            return RT_EOK;
        }
        return -RT_ENOENT;
    }

    if (rt_strcmp(target_arg, "emmc_raw") == 0)
    {
        rt_strncpy(canonical_target, "emmc_raw", canonical_sz - 1U);
        canonical_target[canonical_sz - 1U] = '\0';
        rt_strncpy(dev_name, "sd1", dev_name_sz - 1U);
        dev_name[dev_name_sz - 1U] = '\0';
        rt_strncpy(mnt_path, "/sd1", mnt_path_sz - 1U);
        mnt_path[mnt_path_sz - 1U] = '\0';
        return (rt_device_find("sd1") != RT_NULL) ? RT_EOK : -RT_ENOENT;
    }

    if (rt_strcmp(target_arg, "sd") == 0)
    {
        rt_strncpy(canonical_target, "sd", canonical_sz - 1U);
        canonical_target[canonical_sz - 1U] = '\0';

#if defined(RT_USING_DFS)
        if (msc_lookup_mounted_blk_dev("/sd0", dev_name, dev_name_sz))
        {
            rt_strncpy(mnt_path, "/sd0", mnt_path_sz - 1U);
            mnt_path[mnt_path_sz - 1U] = '\0';
            return RT_EOK;
        }
#endif
        if (rt_device_find("sd0p0") != RT_NULL)
        {
            rt_strncpy(dev_name, "sd0p0", dev_name_sz - 1U);
            dev_name[dev_name_sz - 1U] = '\0';
            rt_strncpy(mnt_path, "/sd0", mnt_path_sz - 1U);
            mnt_path[mnt_path_sz - 1U] = '\0';
            return RT_EOK;
        }
        if (rt_device_find("sd0") != RT_NULL)
        {
            rt_strncpy(dev_name, "sd0", dev_name_sz - 1U);
            dev_name[dev_name_sz - 1U] = '\0';
            rt_strncpy(mnt_path, "/sd0", mnt_path_sz - 1U);
            mnt_path[mnt_path_sz - 1U] = '\0';
            return RT_EOK;
        }
#if !defined(BSP_USING_SDH0) && !defined(BOARD_USING_STORAGE_EMMC) && defined(BSP_USING_SDH1)
        /* Boards wiring MicroSD to SDH1 (e.g. numaker-iot-ma35d1) expose sd1/sd1p0 on /sd1. */
#if defined(RT_USING_DFS)
        if (msc_lookup_mounted_blk_dev("/sd1", dev_name, dev_name_sz))
        {
            rt_strncpy(mnt_path, "/sd1", mnt_path_sz - 1U);
            mnt_path[mnt_path_sz - 1U] = '\0';
            return RT_EOK;
        }
#endif
        if (rt_device_find("sd1p0") != RT_NULL)
        {
            rt_strncpy(dev_name, "sd1p0", dev_name_sz - 1U);
            dev_name[dev_name_sz - 1U] = '\0';
            rt_strncpy(mnt_path, "/sd1", mnt_path_sz - 1U);
            mnt_path[mnt_path_sz - 1U] = '\0';
            return RT_EOK;
        }
        if (rt_device_find("sd1") != RT_NULL)
        {
            rt_strncpy(dev_name, "sd1", dev_name_sz - 1U);
            dev_name[dev_name_sz - 1U] = '\0';
            rt_strncpy(mnt_path, "/sd1", mnt_path_sz - 1U);
            mnt_path[mnt_path_sz - 1U] = '\0';
            return RT_EOK;
        }
#endif
        rt_strncpy(mnt_path, "/sd0", mnt_path_sz - 1U);
        mnt_path[mnt_path_sz - 1U] = '\0';
        return -RT_ENOENT;
    }

    if (rt_strcmp(target_arg, "sd_raw") == 0)
    {
        rt_strncpy(canonical_target, "sd_raw", canonical_sz - 1U);
        canonical_target[canonical_sz - 1U] = '\0';
        if (rt_device_find("sd0") != RT_NULL)
        {
            rt_strncpy(dev_name, "sd0", dev_name_sz - 1U);
            dev_name[dev_name_sz - 1U] = '\0';
            rt_strncpy(mnt_path, "/sd0", mnt_path_sz - 1U);
            mnt_path[mnt_path_sz - 1U] = '\0';
            return RT_EOK;
        }
#if !defined(BSP_USING_SDH0) && !defined(BOARD_USING_STORAGE_EMMC) && defined(BSP_USING_SDH1)
        if (rt_device_find("sd1") != RT_NULL)
        {
            rt_strncpy(dev_name, "sd1", dev_name_sz - 1U);
            dev_name[dev_name_sz - 1U] = '\0';
            rt_strncpy(mnt_path, "/sd1", mnt_path_sz - 1U);
            mnt_path[mnt_path_sz - 1U] = '\0';
            return RT_EOK;
        }
#endif
        return -RT_ENOENT;
    }

    /* Explicit block device name (e.g., "filesystem", "sd1", "sd0", "blk_rawnd1", etc.) */
    custom_dev = rt_device_find(target_arg);
    if ((custom_dev == RT_NULL) || (custom_dev->type != RT_Device_Class_Block))
    {
        return -RT_ENOENT;
    }

    rt_strncpy(canonical_target, target_arg, canonical_sz - 1U);
    canonical_target[canonical_sz - 1U] = '\0';
    rt_strncpy(dev_name, target_arg, dev_name_sz - 1U);
    dev_name[dev_name_sz - 1U] = '\0';

    if (rt_strcmp(target_arg, "blk_rawnd1") == 0)
    {
        rt_strncpy(mnt_path, "/rawnand", mnt_path_sz - 1U);
    }
    else if (rt_strcmp(target_arg, "blk_nand1") == 0)
    {
        rt_strncpy(mnt_path, "/spinand", mnt_path_sz - 1U);
    }
    else if ((rt_strcmp(target_arg, "sd1") == 0) || (rt_strncmp(target_arg, "sd1p", 4U) == 0))
    {
        rt_strncpy(mnt_path, "/sd1", mnt_path_sz - 1U);
    }
    else if ((rt_strcmp(target_arg, "sd0") == 0) || (rt_strncmp(target_arg, "sd0p", 4U) == 0))
    {
        rt_strncpy(mnt_path, "/sd0", mnt_path_sz - 1U);
    }
    else if (rt_strcmp(target_arg, "filesystem") == 0)
    {
        rt_strncpy(mnt_path, "/spinor", mnt_path_sz - 1U);
    }
    mnt_path[mnt_path_sz - 1U] = '\0';

    return RT_EOK;
}

static rt_bool_t msc_is_duplicate_lun(const struct nu_msc_lun_ctx *luns,
                                      rt_uint8_t count,
                                      const char *dev_name)
{
    rt_uint8_t i;

    for (i = 0U; i < count; i++)
    {
        if (rt_strcmp(luns[i].dev_name, dev_name) == 0)
        {
            return RT_TRUE;
        }

        if ((rt_strncmp(luns[i].dev_name, "sd", 2U) == 0) &&
            (rt_strncmp(dev_name, "sd", 2U) == 0) &&
            (luns[i].dev_name[2] == dev_name[2]))
        {
            return RT_TRUE;
        }
    }

    return RT_FALSE;
}

static rt_err_t msc_prepare_one_lun(struct nu_msc_lun_ctx *lun,
                                    const char *target_arg,
                                    rt_bool_t readonly,
                                    rt_bool_t quiet_missing)
{
    struct rt_device_blk_geometry geom;
    rt_device_t blk_dev;
    rt_uint16_t oflag;
    rt_err_t ret;

    rt_memset(lun, 0, sizeof(*lun));
    rt_memset(&geom, 0, sizeof(geom));

    ret = msc_resolve_target(target_arg,
                             lun->target, sizeof(lun->target),
                             lun->dev_name, sizeof(lun->dev_name),
                             lun->mnt_path, sizeof(lun->mnt_path));
    if (ret != RT_EOK)
    {
        if (!quiet_missing)
        {
            LOG_E("Storage target '%s' is not available (%d).", target_arg, (int)ret);
        }
        return ret;
    }

    blk_dev = rt_device_find(lun->dev_name);
    if ((blk_dev == RT_NULL) || (blk_dev->type != RT_Device_Class_Block))
    {
        if (!quiet_missing)
        {
            LOG_E("Block device '%s' not found or not a block device.", lun->dev_name);
        }
        return -RT_ENOENT;
    }

#if defined(RT_USING_DFS)
    {
        char resolved_mnt[USBD_MSC_PATH_MAX];

        if (lun->mnt_path[0] != '\0')
        {
            (void)msc_lookup_mounted_blk_dev(lun->mnt_path,
                                             lun->orig_mnt_dev,
                                             sizeof(lun->orig_mnt_dev));
        }

        ret = msc_unmount_device_and_siblings(blk_dev,
                                              lun->dev_name,
                                              lun->mnt_path,
                                              resolved_mnt,
                                              sizeof(resolved_mnt),
                                              lun->orig_mnt_dev,
                                              sizeof(lun->orig_mnt_dev));
        if (ret != RT_EOK)
        {
            return ret;
        }
        if (resolved_mnt[0] != '\0')
        {
            rt_strncpy(lun->mnt_path, resolved_mnt, sizeof(lun->mnt_path) - 1U);
            lun->mnt_path[sizeof(lun->mnt_path) - 1U] = '\0';
        }
    }
#endif

    oflag = readonly ? RT_DEVICE_OFLAG_RDONLY : RT_DEVICE_OFLAG_RDWR;
    ret = rt_device_open(blk_dev, oflag);
    if ((ret != RT_EOK) && !readonly)
    {
        LOG_E("Failed to open '%s' for read/write (%d).", lun->dev_name, (int)ret);
        goto err_remount;
    }
    if (ret != RT_EOK)
    {
        LOG_E("Failed to open '%s' (%d).", lun->dev_name, (int)ret);
        goto err_remount;
    }

    ret = rt_device_control(blk_dev, RT_DEVICE_CTRL_BLK_GETGEOME, &geom);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to query geometry for '%s' (%d).", lun->dev_name, (int)ret);
        rt_device_close(blk_dev);
        goto err_remount;
    }

    if ((geom.bytes_per_sector == 0U) ||
        (geom.sector_count == 0ULL) ||
        ((CONFIG_USBDEV_MSC_MAX_BUFSIZE % geom.bytes_per_sector) != 0U))
    {
        LOG_E("Invalid geometry on '%s': sector=%u B, count=%llu, max_buf=%u B.",
              lun->dev_name,
              (unsigned int)geom.bytes_per_sector,
              (unsigned long long)geom.sector_count,
              (unsigned int)CONFIG_USBDEV_MSC_MAX_BUFSIZE);
        rt_device_close(blk_dev);
        ret = -RT_EINVAL;
        goto err_remount;
    }

    ret = msc_sync_blk_dev(blk_dev);
    if (ret != RT_EOK)
    {
        LOG_W("Initial sync on '%s' returned %d.", lun->dev_name, (int)ret);
    }

    lun->blk_dev = blk_dev;
    lun->readonly = readonly;
    lun->sector_size = geom.bytes_per_sector;
    lun->sector_count = (geom.sector_count > 0xFFFFFFFFULL) ? 0xFFFFFFFFU : (rt_uint32_t)geom.sector_count;
    lun->in_use = RT_TRUE;
    return RT_EOK;

err_remount:
#if defined(RT_USING_DFS)
    msc_remount_target(lun->orig_mnt_dev, lun->dev_name, lun->mnt_path);
#endif
    return ret;
}

static void msc_rollback_prepared_luns(struct nu_msc_lun_ctx *luns, rt_uint8_t count)
{
    rt_uint8_t i;

    for (i = 0U; i < count; i++)
    {
        if (luns[i].in_use && (luns[i].blk_dev != RT_NULL))
        {
            (void)msc_sync_blk_dev(luns[i].blk_dev);
            (void)rt_device_close(luns[i].blk_dev);
            luns[i].blk_dev = RT_NULL;
            luns[i].in_use = RT_FALSE;
#if defined(RT_USING_DFS)
            msc_remount_target(luns[i].orig_mnt_dev, luns[i].dev_name, luns[i].mnt_path);
#endif
        }
    }
}

static rt_err_t msc_start_session(const char *target_arg, rt_bool_t readonly)
{
    static const char *const s_all_targets[] = { "nfi", "spinand", "emmc", "sd" };
    struct nu_msc_lun_ctx prepared[CONFIG_USBDEV_MSC_MAX_LUN];
    rt_uint8_t prepared_cnt = 0U;
    rt_bool_t was_msc_active = RT_FALSE;
    rt_err_t ret;
    rt_size_t i;

    ret = msc_ensure_init();
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = rt_mutex_take(&s_msc_session_lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    if (s_msc_active)
    {
        was_msc_active = RT_TRUE;
        ret = msc_stop_session_locked(RT_FALSE);
        if (ret != RT_EOK)
        {
            rt_mutex_release(&s_msc_session_lock);
            return ret;
        }
    }

    rt_memset(prepared, 0, sizeof(prepared));

    if (rt_strcmp(target_arg, "all") == 0)
    {
        for (i = 0U; i < (sizeof(s_all_targets) / sizeof(s_all_targets[0])); i++)
        {
            char cand_target[16];
            char cand_dev[RT_NAME_MAX];
            char cand_mnt[USBD_MSC_PATH_MAX];

            if (prepared_cnt >= CONFIG_USBDEV_MSC_MAX_LUN)
            {
                break;
            }

            if (msc_resolve_target(s_all_targets[i],
                                   cand_target, sizeof(cand_target),
                                   cand_dev, sizeof(cand_dev),
                                   cand_mnt, sizeof(cand_mnt)) != RT_EOK)
            {
                continue;
            }

            if (msc_is_duplicate_lun(prepared, prepared_cnt, cand_dev))
            {
                continue;
            }

            ret = msc_prepare_one_lun(&prepared[prepared_cnt], s_all_targets[i], readonly, RT_TRUE);
            if (ret == RT_EOK)
            {
                prepared_cnt++;
            }
            else if (ret == -RT_EBUSY)
            {
                msc_rollback_prepared_luns(prepared, prepared_cnt);
                if (was_msc_active)
                {
                    (void)nu_cherryusb_usbd_restore_default();
                }
                rt_mutex_release(&s_msc_session_lock);
                return ret;
            }
        }

        if (prepared_cnt == 0U)
        {
            LOG_E("No valid storage block devices found for 'nu_usbd_msc all'.");
            if (was_msc_active)
            {
                (void)nu_cherryusb_usbd_restore_default();
            }
            rt_mutex_release(&s_msc_session_lock);
            return -RT_ENOENT;
        }
    }
    else
    {
        ret = msc_prepare_one_lun(&prepared[0], target_arg, readonly, RT_FALSE);
        if (ret != RT_EOK)
        {
            if (was_msc_active)
            {
                (void)nu_cherryusb_usbd_restore_default();
            }
            rt_mutex_release(&s_msc_session_lock);
            return ret;
        }
        prepared_cnt = 1U;
    }

    ret = nu_cherryusb_usbd_stop(USBD_MSC_BUSID);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to stop active USBD stack (%d).", (int)ret);
        msc_rollback_prepared_luns(prepared, prepared_cnt);
        rt_mutex_release(&s_msc_session_lock);
        return ret;
    }

    if (rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER) != RT_EOK)
    {
        msc_rollback_prepared_luns(prepared, prepared_cnt);
        (void)nu_cherryusb_usbd_restore_default();
        rt_mutex_release(&s_msc_session_lock);
        return -RT_ERROR;
    }

    rt_memcpy(s_luns, prepared, sizeof(s_luns));
    s_lun_count = prepared_cnt;
    s_msc_readonly = readonly;
    s_msc_stopping = RT_FALSE;
    s_msc_active = RT_TRUE;
    rt_mutex_release(&s_msc_lock);

    usbd_msc_set_lun_count(USBD_MSC_BUSID, prepared_cnt);
    usbd_desc_register(USBD_MSC_BUSID, &s_msc_usb_descriptor);
    usbd_add_interface(USBD_MSC_BUSID,
                       usbd_msc_init_intf(USBD_MSC_BUSID, &s_msc_intf, USBD_MSC_OUT_EP, USBD_MSC_IN_EP));
    usbd_msc_set_readonly(USBD_MSC_BUSID, readonly ? true : false);

    if (usbd_initialize(USBD_MSC_BUSID, (uintptr_t)HSUSBD_BASE, msc_usbd_event_handler) != 0)
    {
        LOG_E("usbd_initialize failed for USB MSC.");
        if (rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER) == RT_EOK)
        {
            s_msc_active = RT_FALSE;
            s_lun_count = 0U;
            rt_memset(s_luns, 0, sizeof(s_luns));
            rt_mutex_release(&s_msc_lock);
        }
        msc_rollback_prepared_luns(prepared, prepared_cnt);
        (void)nu_cherryusb_usbd_restore_default();
        rt_mutex_release(&s_msc_session_lock);
        return -RT_EIO;
    }

    nu_cherryusb_usbd_mark_started(RT_TRUE);

#if defined(RT_USING_SYSTEM_WORKQUEUE)
    (void)rt_work_submit(&s_sync_work, rt_tick_from_millisecond(USBD_MSC_AUTO_SYNC_MS));
#endif

    for (i = 0U; i < prepared_cnt; i++)
    {
        rt_uint64_t cap_mb = ((rt_uint64_t)prepared[i].sector_count * (rt_uint64_t)prepared[i].sector_size) >> 20;

        LOG_I("LUN %u attached: target=%s dev=%s (%u B x %u = %llu MB, %s, mnt=%s)",
              (unsigned int)i,
              prepared[i].target,
              prepared[i].dev_name,
              (unsigned int)prepared[i].sector_size,
              (unsigned int)prepared[i].sector_count,
              (unsigned long long)cap_mb,
              readonly ? "RO" : "RW",
              (prepared[i].mnt_path[0] != '\0') ? prepared[i].mnt_path : "-");
    }

    rt_mutex_release(&s_msc_session_lock);
    return RT_EOK;
}

static rt_err_t msc_stop_session_locked(rt_bool_t restore_default_usbd)
{
    struct nu_msc_remount_entry remount_list[CONFIG_USBDEV_MSC_MAX_LUN];
    rt_uint8_t remount_cnt = 0U;
    rt_uint8_t i;
    rt_err_t ret;

    ret = rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    if (!s_msc_active || s_msc_stopping)
    {
        rt_mutex_release(&s_msc_lock);
        LOG_I("USB MSC is not running.");
        return RT_EOK;
    }

    s_msc_stopping = RT_TRUE;
    rt_hw_dmb();
    rt_mutex_release(&s_msc_lock);

#if defined(RT_USING_SYSTEM_WORKQUEUE)
    (void)rt_work_cancel(&s_sync_work);
#endif

    ret = nu_cherryusb_usbd_stop(USBD_MSC_BUSID);
    if (ret != RT_EOK)
    {
        LOG_W("nu_cherryusb_usbd_stop returned %d during MSC stop.", (int)ret);
    }

    ret = rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    rt_memset(remount_list, 0, sizeof(remount_list));

    for (i = 0U; i < s_lun_count; i++)
    {
        struct nu_msc_lun_ctx *lun = &s_luns[i];

        if (!lun->in_use)
        {
            continue;
        }

        if (lun->blk_dev != RT_NULL)
        {
            if (!lun->readonly)
            {
                rt_err_t sret = msc_sync_blk_dev(lun->blk_dev);
                if (sret != RT_EOK)
                {
                    LOG_E("LUN %u ('%s') final sync failed (%d).",
                          (unsigned int)i, lun->dev_name, (int)sret);
                }
            }
            (void)rt_device_close(lun->blk_dev);
            lun->blk_dev = RT_NULL;
        }

        if ((lun->mnt_path[0] != '\0') && (remount_cnt < CONFIG_USBDEV_MSC_MAX_LUN))
        {
            rt_strncpy(remount_list[remount_cnt].orig_mnt_dev, lun->orig_mnt_dev,
                       sizeof(remount_list[remount_cnt].orig_mnt_dev) - 1U);
            rt_strncpy(remount_list[remount_cnt].dev_name, lun->dev_name,
                       sizeof(remount_list[remount_cnt].dev_name) - 1U);
            rt_strncpy(remount_list[remount_cnt].mnt_path, lun->mnt_path,
                       sizeof(remount_list[remount_cnt].mnt_path) - 1U);
            remount_cnt++;
        }
    }

    rt_memset(s_luns, 0, sizeof(s_luns));
    s_lun_count = 0U;
    s_msc_readonly = RT_FALSE;
    s_msc_active = RT_FALSE;
    s_msc_stopping = RT_FALSE;

    rt_mutex_release(&s_msc_lock);

#if defined(RT_USING_DFS)
    for (i = 0U; i < remount_cnt; i++)
    {
        msc_remount_target(remount_list[i].orig_mnt_dev,
                           remount_list[i].dev_name,
                           remount_list[i].mnt_path);
    }
#else
    RT_UNUSED(remount_cnt);
#endif

    if (restore_default_usbd)
    {
        (void)nu_cherryusb_usbd_restore_default();
    }

    LOG_I("USB MSC stopped.");
    return RT_EOK;
}

static rt_err_t msc_stop_session(rt_bool_t restore_default_usbd)
{
    rt_err_t ret;

    ret = msc_ensure_init();
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = rt_mutex_take(&s_msc_session_lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = msc_stop_session_locked(restore_default_usbd);
    rt_mutex_release(&s_msc_session_lock);
    return ret;
}

/* Other Implementations (e.g., MSH commands) --------------------------------*/
#if defined(RT_USING_FINSH)
static void msc_print_status(void)
{
    rt_uint8_t i;

    if (msc_ensure_init() != RT_EOK)
    {
        return;
    }

    if (rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER) != RT_EOK)
    {
        return;
    }

    rt_kprintf("USB MSC State : %s", s_msc_active ? "RUNNING" : "STOPPED");
    if (s_msc_active)
    {
        rt_kprintf(" (%s, configured=%s, suspended=%s, ejected=%s, LUNs=%u, buf=%u B)\n",
                   s_msc_readonly ? "RO" : "RW",
                   usb_device_is_configured(USBD_MSC_BUSID) ? "yes" : "no",
                   usb_device_is_suspend(USBD_MSC_BUSID) ? "yes" : "no",
                   usbd_msc_get_popup(USBD_MSC_BUSID) ? "yes" : "no",
                   (unsigned int)s_lun_count,
                   (unsigned int)CONFIG_USBDEV_MSC_MAX_BUFSIZE);
        rt_kprintf("LUN  Target      BlockDev      SecSize  Cap(MB)  ReadSec     WriteSec    Dirty  Eject  MountPath\n");
        rt_kprintf("---  ----------  ------------  -------  -------  ----------  ----------  -----  -----  ---------\n");

        for (i = 0U; i < s_lun_count; i++)
        {
            const struct nu_msc_lun_ctx *lun = &s_luns[i];
            rt_uint64_t cap_mb;

            if (!lun->in_use)
            {
                continue;
            }

            cap_mb = ((rt_uint64_t)lun->sector_count * (rt_uint64_t)lun->sector_size) >> 20;
            rt_kprintf("%-3u  %-10s  %-12s  %-7u  %-7llu  %-10llu  %-10llu  %-5s  %-5s  %s\n",
                       (unsigned int)i,
                       lun->target,
                       lun->dev_name,
                       (unsigned int)lun->sector_size,
                       (unsigned long long)cap_mb,
                       (unsigned long long)lun->read_sectors,
                       (unsigned long long)lun->write_sectors,
                       lun->dirty ? "yes" : "no",
                       usbd_msc_get_lun_popup(USBD_MSC_BUSID, i) ? "yes" : "no",
                       (lun->mnt_path[0] != '\0') ? lun->mnt_path : "-");
        }
    }
    else
    {
        rt_kprintf("\n");
    }

    rt_mutex_release(&s_msc_lock);
}

static void msc_print_usage(void)
{
    rt_kprintf("Usage:\n");
    rt_kprintf("  nu_usbd_msc start <nfi|spinand|emmc|sd|all|<blk_dev>> [ro]\n");
    rt_kprintf("  nu_usbd_msc <nfi|spinand|emmc|sd|all> [ro]\n");
    rt_kprintf("  nu_usbd_msc stop\n");
    rt_kprintf("  nu_usbd_msc sync\n");
    rt_kprintf("  nu_usbd_msc status\n");
}

static rt_bool_t msc_is_shorthand_target(const char *arg)
{
    rt_device_t dev;

    if (arg == RT_NULL)
    {
        return RT_FALSE;
    }

    if ((rt_strcmp(arg, "nfi") == 0) ||
        (rt_strcmp(arg, "rawnand") == 0) ||
        (rt_strcmp(arg, "spinand") == 0) ||
        (rt_strcmp(arg, "nand") == 0) ||
        (rt_strcmp(arg, "emmc") == 0) ||
        (rt_strcmp(arg, "emmc_raw") == 0) ||
        (rt_strcmp(arg, "sd") == 0) ||
        (rt_strcmp(arg, "sd_raw") == 0) ||
        (rt_strcmp(arg, "all") == 0))
    {
        return RT_TRUE;
    }

    dev = rt_device_find(arg);
    if ((dev != RT_NULL) && (dev->type == RT_Device_Class_Block))
    {
        return RT_TRUE;
    }

    return RT_FALSE;
}

static int usbd_msc(int argc, char **argv)
{
    const char *target = RT_NULL;
    rt_bool_t readonly = RT_FALSE;
    rt_err_t ret;

    if (argc < 2)
    {
        msc_print_usage();
        return 0;
    }

    if ((rt_strcmp(argv[1], "help") == 0) ||
        (rt_strcmp(argv[1], "-h") == 0) ||
        (rt_strcmp(argv[1], "--help") == 0))
    {
        msc_print_usage();
        return 0;
    }

    if (rt_strcmp(argv[1], "status") == 0)
    {
        msc_print_status();
        return 0;
    }

    if (rt_strcmp(argv[1], "stop") == 0)
    {
        ret = msc_stop_session(RT_TRUE);
        return (ret == RT_EOK) ? 0 : -1;
    }

    if (rt_strcmp(argv[1], "sync") == 0)
    {
        ret = msc_ensure_init();
        if (ret != RT_EOK)
        {
            return -1;
        }
        if (!s_msc_active)
        {
            LOG_W("USB MSC is not running.");
            return -1;
        }
        if (rt_mutex_take(&s_msc_lock, RT_WAITING_FOREVER) != RT_EOK)
        {
            return -1;
        }
        ret = msc_sync_all_locked(RT_FALSE);
        rt_mutex_release(&s_msc_lock);
        if (ret == RT_EOK)
        {
            LOG_I("All active USB MSC LUNs synced.");
            return 0;
        }
        return -1;
    }

    if (rt_strcmp(argv[1], "start") == 0)
    {
        if (argc < 3)
        {
            msc_print_usage();
            return -1;
        }
        target = argv[2];
        if (argc >= 4)
        {
            if (rt_strcmp(argv[3], "ro") == 0)
            {
                readonly = RT_TRUE;
            }
            else
            {
                LOG_E("Unknown option '%s' (expected 'ro').", argv[3]);
                msc_print_usage();
                return -1;
            }
        }
    }
    else if (msc_is_shorthand_target(argv[1]))
    {
        target = argv[1];
        if (argc >= 3)
        {
            if (rt_strcmp(argv[2], "ro") == 0)
            {
                readonly = RT_TRUE;
            }
            else
            {
                LOG_E("Unknown option '%s' (expected 'ro').", argv[2]);
                msc_print_usage();
                return -1;
            }
        }
    }
    else
    {
        LOG_E("Unknown subcommand or target '%s'.", argv[1]);
        msc_print_usage();
        return -1;
    }

    ret = msc_start_session(target, readonly);
    return (ret == RT_EOK) ? 0 : -1;
}
MSH_CMD_EXPORT_ALIAS(usbd_msc, nu_usbd_msc, CherryUSB HS Mass Storage Device control);
#endif /* RT_USING_FINSH */

#endif /* RT_USING_CHERRYUSB && RT_CHERRYUSB_DEVICE && RT_CHERRYUSB_DEVICE_MSC ... */

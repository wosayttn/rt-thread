/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"
#if defined(NU_SDH_USING_PDMA)
#include <drv_pdma.h>
#endif
#include <string.h>

#if defined(NU_SDH_HOTPLUG)
#include <dfs_fs.h>
#include <dfs_file.h>
#include <unistd.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.sdh"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#if defined(BSP_USING_SDH0) || defined(BSP_USING_SDH1)
#define NU_SDH_HAS_INSTANCE 1
#endif

#if defined(NU_SDH_MOUNT_ON_ROOT)

    #if !defined(NU_SDH_MOUNTPOINT_SDH0)
        #define NU_SDH_MOUNTPOINT_SDH0  "/"
    #endif

    #if !defined(NU_SDH_MOUNTPOINT_SDH1)
        #define NU_SDH_MOUNTPOINT_SDH1  NU_SDH_MOUNTPOINT_SDH0"/sd1"
    #endif

#else

    #if !defined(NU_SDH_MOUNTPOINT_ROOT)
        #define NU_SDH_MOUNTPOINT_ROOT  "/mnt"
    #endif

#endif

#if !defined(NU_SDH_MOUNTPOINT_SDH0)
    #define NU_SDH_MOUNTPOINT_SDH0  NU_SDH_MOUNTPOINT_ROOT"/sd0"
#endif

#if !defined(NU_SDH_MOUNTPOINT_SDH1)
    #define NU_SDH_MOUNTPOINT_SDH1  NU_SDH_MOUNTPOINT_ROOT"/sd1"
#endif

#if defined(NU_SDH_USING_PDMA)
    #define NU_SDH_MEMCPY  nu_pdma_memcpy
#else
    #define NU_SDH_MEMCPY  memcpy
#endif

//#define NU_SDH_CARD_DETECTION         CardDetect_From_DAT3
#define NU_SDH_CARD_DETECTION         CardDetect_From_GPIO

#if (NU_SDH_CARD_DETECTION == CardDetect_From_DAT3)
    #warning "You enabled card detection source from DAT3 mode."
    #warning "Please remove pull-up resistor of DAT3 pin and add a pull-down 100Kohm resistor on DAT3 pin."
    #warning "Please also check your SD card is with an internal pull-up circuit on DAT3 pin."
#endif

enum
{
    SDH_START = -1,
#if defined(BSP_USING_SDH0)
    SDH0_IDX,
#endif
#if defined(BSP_USING_SDH1)
    SDH1_IDX,
#endif
    SDH_CNT
};

#define SDH_BLOCK_SIZE   512ul

#if defined(NU_SDH_HOTPLUG)
    #define NU_SDH_TID_STACK_SIZE  4096
#endif

#if defined(NU_SDH_HOTPLUG)
enum
{
    NU_SDH_CARD_DETECTED_SD0 = (1 << 0),
    NU_SDH_CARD_DETECTED_SD1 = (1 << 1),
    NU_SDH_CARD_EVENT_ALL = (NU_SDH_CARD_DETECTED_SD0 | NU_SDH_CARD_DETECTED_SD1)
};
#endif

/* Private typedef --------------------------------------------------------------*/
struct nu_sdh
{
    struct rt_device      dev;
    char                 *name;
#if defined(NU_SDH_HOTPLUG)
    char                 *mounted_point;
#endif
    SDH_T                *base;
    IRQn_Type             irqn;
    E_SYS_IPRST           rstidx;
    E_SYS_IPCLK           clkidx;

    int                   IsCardMounted;
    SDH_INFO_T           *info;
    struct rt_semaphore   lock;
    uint8_t              *pbuf;
};
typedef struct nu_sdh *nu_sdh_t;

#if defined(NU_SDH_HOTPLUG)
    static struct rt_thread sdh_tid;
    static rt_uint8_t sdh_stack[NU_SDH_TID_STACK_SIZE];
#endif

/* Private functions ------------------------------------------------------------*/
static rt_err_t nu_sdh_init(rt_device_t dev);
static rt_err_t nu_sdh_open(rt_device_t dev, rt_uint16_t oflag);
static rt_err_t nu_sdh_close(rt_device_t dev);
static rt_ssize_t nu_sdh_read(rt_device_t dev, rt_off_t pos, void *buffer, rt_size_t blk_nb);
static rt_err_t nu_sdh_control(rt_device_t dev, int cmd, void *args);
static int rt_hw_sdh_init(void);

#if defined(NU_SDH_HOTPLUG)
    static rt_bool_t nu_sdh_hotplug_is_mounted(const char *mounting_path);
    static void sdh_hotplugger(void *param);
    static rt_err_t nu_sdh_hotplug_mount(nu_sdh_t sdh);
    static rt_err_t nu_sdh_hotplug_unmount(nu_sdh_t sdh);
#endif

/* Public functions -------------------------------------------------------------*/

/* Private variables ------------------------------------------------------------*/
#if defined(NU_SDH_HAS_INSTANCE)
static struct nu_sdh nu_sdh_arr[] =
{
#if defined(BSP_USING_SDH0)
    {
        .name = "sdh0",
#if defined(NU_SDH_HOTPLUG)
        .mounted_point = NU_SDH_MOUNTPOINT_SDH0,
#endif
        .irqn = IRQ_FMI,
        .base = SDH0,
        .rstidx = FMIRST,
        .clkidx = SD0CKEN,
        .info = &SD0,
    },
#endif
#if defined(BSP_USING_SDH1)
    {
        .name = "sdh1",
#if defined(NU_SDH_HOTPLUG)
        .mounted_point = NU_SDH_MOUNTPOINT_SDH1,
#endif
        .irqn = IRQ_SDH,
        .base = SDH1,
        .rstidx = SDHRST,
        .clkidx = SD1CKEN,
        .info = &SD1,
    },
#endif
}; /* struct nu_sdh nu_sdh_arr[] */
#endif /* NU_SDH_HAS_INSTANCE */
#if defined(NU_SDH_HOTPLUG)
static struct rt_event sdh_event;
#endif

static void SDH_IRQHandler(int vector, void *param)
{
    nu_sdh_t sdh = (nu_sdh_t)param;
    SDH_T *sdh_base = sdh->base;
    unsigned int volatile isr, ier;
    SDH_INFO_T *pSD = sdh->info;

    (void)vector;

    /* FMI data abort interrupt */
    if (sdh_base->GINTSTS & SDH_GINTSTS_DTAIF_Msk)
    {
        sdh_base->DMAINTSTS = SDH_DMAINTSTS_ABORTIF_Msk;
        sdh_base->DMACTL |= SDH_DMACTL_DMARST_Msk;
        sdh_base->GCTL |= SDH_GCTL_GCTLRST_Msk;
    }

    /* SD interrupt status */
    isr = sdh_base->INTSTS;
    ier = sdh_base->INTEN;

    if (isr & SDH_INTSTS_BLKDIF_Msk)
    {
        /* block down */
        pSD->DataReadyFlag = TRUE;
        SDH_CLR_INT_FLAG(sdh_base, SDH_INTSTS_BLKDIF_Msk);
    }

    if ((ier & SDH_INTEN_CDIEN_Msk) &&
            (isr & SDH_INTSTS_CDIF_Msk))    /* card detect */
    {
#if defined(NU_SDH_HOTPLUG)
        if (sdh->base == SDH0)
            rt_event_send(&sdh_event, NU_SDH_CARD_DETECTED_SD0);
        else if (sdh->base == SDH1)
            rt_event_send(&sdh_event, NU_SDH_CARD_DETECTED_SD1);
#endif
        /* Clear CDIF interrupt flag */
        SDH_CLR_INT_FLAG(sdh_base, SDH_INTSTS_CDIF_Msk);
    }

    /* CRC error interrupt */
    if (isr & SDH_INTSTS_CRCIF_Msk)
    {
        /* Clear CRCIF interrupt flag */
        SDH_CLR_INT_FLAG(sdh_base, SDH_INTSTS_CRCIF_Msk);
    }

    /* Data-in timeout */
    if (isr & SDH_INTSTS_DITOIF_Msk)
    {
        SDH_CLR_INT_FLAG(sdh_base, SDH_INTSTS_DITOIF_Msk);
    }

    /* Response-in timeout interrupt */
    if (isr & SDH_INTSTS_RTOIF_Msk)
    {
        SDH_CLR_INT_FLAG(sdh_base, SDH_INTSTS_RTOIF_Msk);
    }
}

/* RT-Thread Device Driver Interface */
static rt_err_t nu_sdh_init(rt_device_t dev)
{
    (void)dev;
    return RT_EOK;
}

static rt_err_t nu_sdh_open(rt_device_t dev, rt_uint16_t oflag)
{
    nu_sdh_t sdh = (nu_sdh_t)dev;

    (void)oflag;
    RT_ASSERT(dev != RT_NULL);

    return (SDH_Probe(sdh->base) == 0) ? RT_EOK : -RT_ERROR;
}

static rt_err_t nu_sdh_close(rt_device_t dev)
{
    (void)dev;
    return RT_EOK;
}

static rt_ssize_t nu_sdh_read(rt_device_t dev, rt_off_t pos, void *buffer, rt_size_t blk_nb)
{
    rt_err_t result = -RT_ERROR;
    rt_uint32_t ret = 0;
    nu_sdh_t sdh = (nu_sdh_t)dev;

    RT_ASSERT(dev != RT_NULL);
    RT_ASSERT(buffer != RT_NULL);

    if (blk_nb == 0U)
    {
        return 0;
    }

    result = rt_sem_take(&sdh->lock, RT_WAITING_FOREVER);
    RT_ASSERT(result == RT_EOK);

    /* Check cache-line alignment (32 bytes on ARM926EJ-S). */
    if ((((rt_ubase_t)buffer & (CACHE_LINE_SIZE - 1U)) != 0U) || (sdh->pbuf == RT_NULL))
    {
        /* Non-aligned bounce via cache-line aligned buffer. */
        rt_size_t i;
        uint8_t *copy_buffer = (uint8_t *)buffer;

        if (sdh->pbuf == RT_NULL)
        {
            ret = 1U;
            goto exit_nu_sdh_read;
        }

        for (i = 0; i < blk_nb; i++)
        {
#if defined(RT_USING_CACHE)
            rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)sdh->pbuf, (int)SDH_BLOCK_SIZE);
#endif
            /* Read to temp buffer from specified sector. */
            ret = SDH_Read(sdh->base, (uint8_t *)((uint32_t)&sdh->pbuf[0] | NONCACHEABLE), (uint32_t)pos, 1);
            if (ret != Successful)
                goto exit_nu_sdh_read;

#if defined(RT_USING_CACHE)
            rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, (void *)&sdh->pbuf[0], (int)SDH_BLOCK_SIZE);
#endif
            /* Move to user's buffer */
            NU_SDH_MEMCPY((void *)copy_buffer, (void *)&sdh->pbuf[0], SDH_BLOCK_SIZE);

            pos++;
            copy_buffer += SDH_BLOCK_SIZE;
        }
    }
    else
    {
#if defined(RT_USING_CACHE)
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)buffer, (int)(SDH_BLOCK_SIZE * blk_nb));
#endif

        /* Read to user's buffer from specified sector. */
        ret = SDH_Read(sdh->base, (uint8_t *)((uint32_t)buffer | NONCACHEABLE), (uint32_t)pos, (uint32_t)blk_nb);

#if defined(RT_USING_CACHE)
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, (void *)buffer, (int)(SDH_BLOCK_SIZE * blk_nb));
#endif
    }

exit_nu_sdh_read:

    result = rt_sem_release(&sdh->lock);
    RT_ASSERT(result == RT_EOK);

    if (ret == Successful)
        return (rt_ssize_t)blk_nb;

    return 0;
}

static rt_ssize_t nu_sdh_write(rt_device_t dev, rt_off_t pos, const void *buffer, rt_size_t blk_nb)
{
    rt_err_t result = -RT_ERROR;
    rt_uint32_t ret = 0;
    nu_sdh_t sdh = (nu_sdh_t)dev;

    RT_ASSERT(dev != RT_NULL);
    RT_ASSERT(buffer != RT_NULL);

    if (blk_nb == 0U)
    {
        return 0;
    }

    result = rt_sem_take(&sdh->lock, RT_WAITING_FOREVER);
    RT_ASSERT(result == RT_EOK);

    /* Check cache-line alignment (32 bytes on ARM926EJ-S). */
    if ((((rt_ubase_t)buffer & (CACHE_LINE_SIZE - 1U)) != 0U) || (sdh->pbuf == RT_NULL))
    {
        /* Non-aligned bounce via cache-line aligned buffer. */
        rt_size_t i;
        const uint8_t *copy_buffer = (const uint8_t *)buffer;

        if (sdh->pbuf == RT_NULL)
        {
            ret = 1U;
            goto exit_nu_sdh_write;
        }

        for (i = 0; i < blk_nb; i++)
        {
            NU_SDH_MEMCPY((void *)&sdh->pbuf[0], (void *)copy_buffer, SDH_BLOCK_SIZE);

#if defined(RT_USING_CACHE)
            rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)&sdh->pbuf[0], (int)SDH_BLOCK_SIZE);
#endif

            ret = SDH_Write(sdh->base, (uint8_t *)((uint32_t)&sdh->pbuf[0] | NONCACHEABLE), (uint32_t)pos, 1);
            if (ret != Successful)
                goto exit_nu_sdh_write;

            pos++;
            copy_buffer += SDH_BLOCK_SIZE;
        }
    }
    else
    {
#if defined(RT_USING_CACHE)
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)buffer, (int)(SDH_BLOCK_SIZE * blk_nb));
#endif

        /* Write to device directly. */
        ret = SDH_Write(sdh->base, (uint8_t *)((uint32_t)buffer | NONCACHEABLE), (uint32_t)pos, (uint32_t)blk_nb);
    }

exit_nu_sdh_write:

    result = rt_sem_release(&sdh->lock);
    RT_ASSERT(result == RT_EOK);

    if (ret == Successful)
        return (rt_ssize_t)blk_nb;

    return 0;
}

static rt_err_t nu_sdh_control(rt_device_t dev, int cmd, void *args)
{
    nu_sdh_t sdh = (nu_sdh_t)dev;

    RT_ASSERT(dev != RT_NULL);

    if (cmd == RT_DEVICE_CTRL_BLK_GETGEOME)
    {
        SDH_INFO_T *sdh_info = sdh->info;
        struct rt_device_blk_geometry *geometry = (struct rt_device_blk_geometry *)args;

        if (geometry == RT_NULL)
            return -RT_EINVAL;

        geometry->bytes_per_sector = sdh_info->sectorSize;
        geometry->block_size = sdh_info->sectorSize;
        geometry->sector_count = sdh_info->totalSectorN;
    }

    return RT_EOK;
}

#ifdef RT_USING_DEVICE_OPS
static const struct rt_device_ops nu_sdh_ops =
{
    nu_sdh_init,
    nu_sdh_open,
    nu_sdh_close,
    nu_sdh_read,
    nu_sdh_write,
    nu_sdh_control
};
#endif

static int rt_hw_sdh_init(void)
{
    rt_err_t ret = RT_EOK;
#if defined(NU_SDH_HAS_INSTANCE)
    int i;
    rt_uint32_t flags = RT_DEVICE_FLAG_RDWR | RT_DEVICE_FLAG_REMOVABLE | RT_DEVICE_FLAG_STANDALONE;

#if defined(NU_SDH_HOTPLUG)
    ret = rt_event_init(&sdh_event, "sdh_event", RT_IPC_FLAG_FIFO);
    RT_ASSERT(ret == RT_EOK);
#endif

#if defined(BSP_USING_SDH0)
    /* We need also enable FMI clock if we need SD0. */
    nu_sys_ipclk_enable(FMICKEN);
#endif

    for (i = (SDH_START + 1); i < SDH_CNT; i++)
    {
        /* Register sdcard device */
        nu_sdh_arr[i].dev.type = RT_Device_Class_Block;
#ifdef RT_USING_DEVICE_OPS
        nu_sdh_arr[i].dev.ops = &nu_sdh_ops;
#else
        nu_sdh_arr[i].dev.init = nu_sdh_init;
        nu_sdh_arr[i].dev.open = nu_sdh_open;
        nu_sdh_arr[i].dev.close = nu_sdh_close;
        nu_sdh_arr[i].dev.read = nu_sdh_read;
        nu_sdh_arr[i].dev.write = nu_sdh_write;
        nu_sdh_arr[i].dev.control = nu_sdh_control;
#endif

        /* Private */
        nu_sdh_arr[i].dev.user_data = (void *)&nu_sdh_arr[i];

        ret = rt_sem_init(&nu_sdh_arr[i].lock, "sdhlock", 1, RT_IPC_FLAG_FIFO);
        RT_ASSERT(ret == RT_EOK);

        rt_hw_interrupt_install(nu_sdh_arr[i].irqn, SDH_IRQHandler, (void *)&nu_sdh_arr[i], nu_sdh_arr[i].name);
        rt_hw_interrupt_umask(nu_sdh_arr[i].irqn);

        nu_sys_ipclk_enable(nu_sdh_arr[i].clkidx);

        nu_sys_ip_reset(nu_sdh_arr[i].rstidx);

        nu_sdh_arr[i].pbuf = rt_malloc_align(SDH_BLOCK_SIZE, CACHE_LINE_SIZE);
        RT_ASSERT(nu_sdh_arr[i].pbuf);

        ret = rt_device_register(&nu_sdh_arr[i].dev, nu_sdh_arr[i].name, flags);
        RT_ASSERT(ret == RT_EOK);
    }
#endif /* NU_SDH_HAS_INSTANCE */

    return (int)ret;
}
INIT_BOARD_EXPORT(rt_hw_sdh_init);

#if defined(NU_SDH_HOTPLUG) && defined(NU_SDH_HAS_INSTANCE)
static rt_bool_t nu_sdh_hotplug_is_mounted(const char *mounting_path)
{
    struct dfs_filesystem *psFS = dfs_filesystem_lookup(mounting_path);

    if (psFS == RT_NULL)
    {
        return RT_FALSE;
    }

    return (rt_strcmp(psFS->path, mounting_path) == 0) ? RT_TRUE : RT_FALSE;
}
static rt_err_t nu_sdh_hotplug_mount(nu_sdh_t sdh)
{
    rt_err_t ret = -RT_ERROR;
    DIR *t;

    if (nu_sdh_hotplug_is_mounted(sdh->mounted_point) == RT_TRUE)
    {
        ret = RT_EOK;
        goto exit_nu_sdh_hotplug_mount;
    }

    /* Check the SD folder path is valid. */
    if ((t =  opendir(sdh->mounted_point)) != RT_NULL)
    {
        closedir(t);
    }
#if !defined(NU_SDH_MOUNT_ON_ROOT)
    else
    {

        /* Check the ROOT path is valid. */
        if ((t =  opendir(NU_SDH_MOUNTPOINT_ROOT)) != RT_NULL)
        {
            closedir(t);
        }
        else if ((ret = mkdir(NU_SDH_MOUNTPOINT_ROOT, 0)) != RT_EOK)
        {
            LOG_E("Failed to mkdir %s", NU_SDH_MOUNTPOINT_ROOT);
            goto exit_nu_sdh_hotplug_mount;
        }

        if ((ret = mkdir(sdh->mounted_point, 0)) != RT_EOK)
        {
            LOG_E("Failed to mkdir %s", sdh->mounted_point);
            goto exit_nu_sdh_hotplug_mount;
        }

    } //else
#endif

    if ((ret = dfs_mount(sdh->name, sdh->mounted_point, "elm", 0, 0)) == 0)
    {
        LOG_I("Mounted %s on %s", sdh->name, sdh->mounted_point);
    }
    else
    {
        LOG_E("Failed to mount %s on %s", sdh->name, sdh->mounted_point);
        ret = -RT_ERROR;
    }

exit_nu_sdh_hotplug_mount:

    return ret;
}

static rt_err_t nu_sdh_hotplug_unmount(nu_sdh_t sdh)
{
    rt_err_t ret = -RT_ERROR;

    if (nu_sdh_hotplug_is_mounted(sdh->mounted_point) == RT_FALSE)
    {
        return RT_EOK;
    }

    ret = dfs_unmount(sdh->mounted_point);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to unmount %s.", sdh->mounted_point);
    }
    else
    {
        LOG_I("Succeed to unmount %s.", sdh->mounted_point);
        ret = RT_EOK;
    }

    return ret;
}

static void nu_card_detector(nu_sdh_t sdh)
{
    SDH_T *sdh_base = sdh->base;
    unsigned int volatile isr;

    rt_err_t result = rt_sem_take(&sdh->lock, RT_WAITING_FOREVER);
    RT_ASSERT(result == RT_EOK);

#if (NU_SDH_CARD_DETECTION == CardDetect_From_DAT3)
    SDH_CardDetection(sdh_base);
#endif

    isr = sdh_base->INTSTS;

#if (NU_SDH_CARD_DETECTION == CardDetect_From_GPIO)
    if (isr & SDH_INTSTS_CDSTS_Msk)
#else
    if (!(isr & SDH_INTSTS_CDSTS_Msk))
#endif
    {
        /* Card removed */
        sdh->info->IsCardInsert = FALSE;
        rt_memset((void *)sdh->info, 0, sizeof(SDH_INFO_T));
        if (sdh->IsCardMounted)
        {
            result = rt_sem_release(&sdh->lock);
            RT_ASSERT(result == RT_EOK);

            nu_sdh_hotplug_unmount(sdh);
            sdh->IsCardMounted = 0;
            return;
        }
    }
    else
    {
        if (!sdh->IsCardMounted)
        {
            SDH_Open(sdh_base, NU_SDH_CARD_DETECTION);
            if (!SDH_Probe(sdh_base))
            {
                /* Card inserted */
                sdh->info->IsCardInsert = TRUE;
                result = rt_sem_release(&sdh->lock);
                RT_ASSERT(result == RT_EOK);

                sdh->IsCardMounted = (nu_sdh_hotplug_mount(sdh) == RT_EOK) ? 1 : 0 ;

                return;
            }

        } //if (!sdh->IsCardMounted)
    }

    result = rt_sem_release(&sdh->lock);
    RT_ASSERT(result == RT_EOK);

    return;
}

static void sdh_hotplugger(void *param)
{
    rt_uint32_t e;
    int i;

    for (i = (SDH_START + 1); i < SDH_CNT; i++)
    {
        nu_sdh_arr[i].IsCardMounted = 0;
        /* Try to detect SD card on selected port. */
        SDH_Open(nu_sdh_arr[i].base, NU_SDH_CARD_DETECTION);
        if (!SDH_Probe(nu_sdh_arr[i].base) &&
                SDH_IS_CARD_PRESENT(nu_sdh_arr[i].base))
        {
            nu_sdh_arr[i].IsCardMounted = (nu_sdh_hotplug_mount(&nu_sdh_arr[i]) == RT_EOK) ? 1 : 0;
        }
    }

    while (1)
    {
        if (rt_event_recv(&sdh_event, (NU_SDH_CARD_EVENT_ALL),
                          RT_EVENT_FLAG_OR | RT_EVENT_FLAG_CLEAR,
#if (NU_SDH_CARD_DETECTION == CardDetect_From_GPIO)
                          RT_WAITING_FOREVER,
#elif (NU_SDH_CARD_DETECTION == CardDetect_From_DAT3)
                          1000,
#else
#error "Please specify NU_SDH_CARD_DETECTION definition."
#endif
                          &e) == RT_EOK)
        {
            /* Debounce */
            rt_thread_mdelay(500);
#if defined(BSP_USING_SDH0)
            if (e & NU_SDH_CARD_DETECTED_SD0)
            {
                nu_card_detector(&nu_sdh_arr[SDH0_IDX]);
            }
#endif
#if defined(BSP_USING_SDH1)
            if (e & NU_SDH_CARD_DETECTED_SD1)
            {
                nu_card_detector(&nu_sdh_arr[SDH1_IDX]);
            }
#endif
        }
#if (NU_SDH_CARD_DETECTION == CardDetect_From_DAT3)
        else
        {
            for (i = (SDH_START + 1); i < SDH_CNT; i++)
            {
                nu_card_detector(&nu_sdh_arr[i]);
            }
        }
#endif

    } /* while(1) */
}

static int mnt_init_sdcard_hotplug(void)
{
    rt_err_t ret = RT_EOK;

    ret = rt_thread_init(&sdh_tid, "hotplug", sdh_hotplugger, RT_NULL, sdh_stack, sizeof(sdh_stack), 5, 10);
    RT_ASSERT(ret == RT_EOK);

    ret = rt_thread_startup(&sdh_tid);
    RT_ASSERT(ret == RT_EOK);

    return 0;
}
INIT_APP_EXPORT(mnt_init_sdcard_hotplug);
#endif /* defined(NU_SDH_HOTPLUG) && defined(NU_SDH_HAS_INSTANCE) */

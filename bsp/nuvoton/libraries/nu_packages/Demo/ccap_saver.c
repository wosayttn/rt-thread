/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(BSP_USING_CCAP) && defined(RT_USING_DFS) && defined(DFS_USING_POSIX)

#include <rtthread.h>
#include <rthw.h>
#include <stdint.h>
#if defined(SOC_SERIES_MA35D1) || defined(USE_MA35_AARCH64) || defined(USE_MA35_RTP)
#include "drv_common.h"
#endif
#include "drv_ccap.h"
#include <unistd.h>
#include <fcntl.h>
#include <dfs_file.h>

#undef LOG_TAG
#define LOG_TAG                 "ccap.saver"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define THREAD_PRIORITY         5
#define THREAD_STACK_SIZE       4096
#define THREAD_TIMESLICE        5

#define DEF_FRAME_WIDTH         640
#define DEF_FRAME_HEIGHT        480

#if defined(RT_ALIGN_SIZE) && (RT_ALIGN_SIZE > 64)
#define CCAP_DMA_ALIGN          ((rt_size_t)RT_ALIGN_SIZE)
#else
#define CCAP_DMA_ALIGN          (64U)
#endif

typedef struct
{
    char *thread_name;
    char *devname_ccap;
    char *devname_sensor;
    char  save_dir[96];
} ccap_grabber_param;
typedef ccap_grabber_param *ccap_grabber_param_t;

typedef struct
{
    ccap_config sCcapConfig;
    uintptr_t   uCurFBPointer;
    uint32_t    u32FrameEnd;
    rt_sem_t    semFrameEnd;
} ccap_grabber_context;
typedef ccap_grabber_context *ccap_grabber_context_t;

static void ccap_saver_dcache_invalidate(const void *addr, size_t size)
{
#if defined(RT_USING_CACHE)
    if ((addr == RT_NULL) || (size == 0U))
    {
        return;
    }
#if defined(UNCACHEABLE) && (UNCACHEABLE != 0UL)
    if (((rt_ubase_t)addr & (rt_ubase_t)UNCACHEABLE) != 0U)
    {
        return;
    }
#endif
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE,
                         (void *)(uintptr_t)addr,
                         (int)RT_ALIGN(size, CCAP_DMA_ALIGN));
#else
    RT_UNUSED(addr);
    RT_UNUSED(size);
#endif
}

static void nu_ccap_event_hook(void *pvData, rt_uint32_t u32EvtMask)
{
    ccap_grabber_context_t psGrabberContext = (ccap_grabber_context_t)pvData;

    if (u32EvtMask & NU_CCAP_FRAME_END)
    {
        rt_sem_release(psGrabberContext->semFrameEnd);
    }

    if (u32EvtMask & NU_CCAP_ADDRESS_MATCH)
    {
        LOG_I("Address matched");
    }

    if (u32EvtMask & NU_CCAP_MEMORY_ERROR)
    {
        LOG_E("Access memory error");
    }
}

static rt_device_t ccap_sensor_init(ccap_grabber_context_t psGrabberContext, ccap_grabber_param_t psGrabberParam)
{
    rt_err_t ret;
    ccap_view_info_t psViewInfo = RT_NULL;
    sensor_mode_info *psSensorModeInfo;
    rt_device_t psDevSensor = RT_NULL;
    rt_device_t psDevCcap = RT_NULL;
    ccap_config_t    psCcapConfig = &psGrabberContext->sCcapConfig;

    psDevCcap = rt_device_find(psGrabberParam->devname_ccap);
    if (psDevCcap == RT_NULL)
    {
        LOG_E("Can't find %s", psGrabberParam->devname_ccap);
        goto exit_ccap_sensor_init;
    }

    psDevSensor = rt_device_find(psGrabberParam->devname_sensor);
    if (psDevSensor == RT_NULL)
    {
        LOG_E("Can't find %s", psGrabberParam->devname_sensor);
        goto exit_ccap_sensor_init;
    }

#if defined(CCAP_CTL_PKTEN)
    /* Packet pipe for preview */
    psCcapConfig->sPipeInfo_Packet.u32Width    = DEF_FRAME_WIDTH;
    psCcapConfig->sPipeInfo_Packet.u32Height   = DEF_FRAME_HEIGHT;
    psCcapConfig->sPipeInfo_Packet.pu8FarmAddr = rt_malloc_align(
        RT_ALIGN(psCcapConfig->sPipeInfo_Packet.u32Height * psCcapConfig->sPipeInfo_Packet.u32Width * 2U, CCAP_DMA_ALIGN),
        CCAP_DMA_ALIGN);
    if (psCcapConfig->sPipeInfo_Packet.pu8FarmAddr == RT_NULL)
    {
        LOG_E("Can't malloc");
        goto exit_ccap_sensor_init;
    }

    psCcapConfig->sPipeInfo_Packet.u32PixFmt   = CCAP_PAR_OUTFMT_RGB565;
    psCcapConfig->u32Stride_Packet             = psCcapConfig->sPipeInfo_Packet.u32Width;

    LOG_I("Packet.FarmAddr@%p", psCcapConfig->sPipeInfo_Packet.pu8FarmAddr);
    LOG_I("Packet.FarmWidth: %u", (unsigned int)psCcapConfig->sPipeInfo_Packet.u32Width);
    LOG_I("Packet.FarmHeight: %u", (unsigned int)psCcapConfig->sPipeInfo_Packet.u32Height);
#endif

#if defined(CCAP_CTL_PLNEN)
    /* Planar pipe for encoding */
    psCcapConfig->sPipeInfo_Planar.u32Width    = psCcapConfig->sPipeInfo_Packet.u32Width;
    psCcapConfig->sPipeInfo_Planar.u32Height   = psCcapConfig->sPipeInfo_Packet.u32Height;
    psCcapConfig->sPipeInfo_Planar.pu8FarmAddr = rt_malloc_align(
        RT_ALIGN(psCcapConfig->sPipeInfo_Planar.u32Height * psCcapConfig->sPipeInfo_Planar.u32Width * 2U, CCAP_DMA_ALIGN),
        CCAP_DMA_ALIGN);
    if (psCcapConfig->sPipeInfo_Planar.pu8FarmAddr == RT_NULL)
    {
        LOG_E("Can't malloc");
        goto exit_ccap_sensor_init;
    }

    psCcapConfig->sPipeInfo_Planar.u32PixFmt   = CCAP_PAR_PLNFMT_YUV422;
    psCcapConfig->u32Stride_Planar             = psCcapConfig->sPipeInfo_Planar.u32Width;

    LOG_I("Planar.FarmAddr@%p", psCcapConfig->sPipeInfo_Planar.pu8FarmAddr);
    LOG_I("Planar.FarmWidth: %u", (unsigned int)psCcapConfig->sPipeInfo_Planar.u32Width);
    LOG_I("Planar.FarmHeight: %u", (unsigned int)psCcapConfig->sPipeInfo_Planar.u32Height);
#endif

    /* open CCAP */
    ret = rt_device_open(psDevCcap, 0);
    if (ret != RT_EOK)
    {
        LOG_E("Can't open %s", psGrabberParam->devname_ccap);
        goto exit_ccap_sensor_init;
    }

#if defined(CCAP_CTL_PKTEN)
    /* Find suit mode for packet pipe */
    if (psCcapConfig->sPipeInfo_Packet.pu8FarmAddr != RT_NULL)
    {
        /* Check view window of packet pipe */
        psViewInfo = &psCcapConfig->sPipeInfo_Packet;

        if ((rt_device_control(psDevSensor, CCAP_SENSOR_CMD_GET_SUIT_MODE, (void *)&psViewInfo) != RT_EOK)
                || (psViewInfo == RT_NULL))
        {
            LOG_E("Can't get suit mode for packet.");
            goto fail_ccap_init;
        }
    }
#endif

#if defined(CCAP_CTL_PLNEN)
    /* Find suit mode for planner pipe */
    if (psCcapConfig->sPipeInfo_Planar.pu8FarmAddr != RT_NULL)
    {
        int recheck = 1;

        if (psViewInfo != RT_NULL)
        {
            if ((psCcapConfig->sPipeInfo_Planar.u32Width <= psViewInfo->u32Width) ||
                    (psCcapConfig->sPipeInfo_Planar.u32Height <= psViewInfo->u32Height))
                recheck = 0;
        }

        if (recheck)
        {
            /* Check view window of planner pipe */
            psViewInfo = &psCcapConfig->sPipeInfo_Planar;

            /* Find suit mode */
            if ((rt_device_control(psDevSensor, CCAP_SENSOR_CMD_GET_SUIT_MODE, (void *)&psViewInfo) != RT_EOK)
                    || (psViewInfo == RT_NULL))
            {
                LOG_E("Can't get suit mode for planner.");
                goto fail_ccap_init;
            }
        }
    }
#endif

    /* Set cropping rectangle */
    psCcapConfig->sRectCropping.x      = 0;
    psCcapConfig->sRectCropping.y      = 0;
    psCcapConfig->sRectCropping.width  = psViewInfo->u32Width;
    psCcapConfig->sRectCropping.height = psViewInfo->u32Height;

    /* ISR Hook */
    psCcapConfig->pfnEvHndler = nu_ccap_event_hook;
    psCcapConfig->pvData      = (void *)psGrabberContext;

    /* Get Suitable mode. */
    psSensorModeInfo = (sensor_mode_info *)psViewInfo;

    /* Feed CCAP configuration */
    ret = rt_device_control(psDevCcap, CCAP_CMD_CONFIG, (void *)psCcapConfig);
    if (ret != RT_EOK)
    {
        LOG_E("Can't feed configuration %s", psGrabberParam->devname_ccap);
        goto fail_ccap_init;
    }

    {
        int i32SenClk = psSensorModeInfo->u32SenClk;

        /* speed up pixel clock */
        if (rt_device_control(psDevCcap, CCAP_CMD_SET_SENCLK, (void *)&i32SenClk) != RT_EOK)
        {
            LOG_E("Can't feed setting.");
            goto fail_ccap_init;
        }
    }

    /* Initial CCAP sensor */
    if (rt_device_open(psDevSensor, 0) != RT_EOK)
    {
        LOG_E("Can't open sensor.");
        goto fail_sensor_init;
    }

    /* Feed settings to sensor */
    if (rt_device_control(psDevSensor, CCAP_SENSOR_CMD_SET_MODE, (void *)psSensorModeInfo) != RT_EOK)
    {
        LOG_E("Can't feed setting.");
        goto fail_sensor_init;
    }

    ret = rt_device_control(psDevCcap, CCAP_CMD_SET_PIPES, (void *)psViewInfo);
    if (ret != RT_EOK)
    {
        LOG_E("Can't set pipes %s", psGrabberParam->devname_ccap);
        goto fail_sensor_init;
    }

    return psDevCcap;

fail_sensor_init:

    if (psDevSensor != RT_NULL)
    {
        rt_device_close(psDevSensor);
    }

fail_ccap_init:

    if (psDevCcap != RT_NULL)
    {
        rt_device_close(psDevCcap);
    }

exit_ccap_sensor_init:

    if (psCcapConfig->sPipeInfo_Packet.pu8FarmAddr != RT_NULL)
    {
        rt_free_align(psCcapConfig->sPipeInfo_Packet.pu8FarmAddr);
        psCcapConfig->sPipeInfo_Packet.pu8FarmAddr = RT_NULL;
    }

    if (psCcapConfig->sPipeInfo_Planar.pu8FarmAddr != RT_NULL)
    {
        rt_free_align(psCcapConfig->sPipeInfo_Planar.pu8FarmAddr);
        psCcapConfig->sPipeInfo_Planar.pu8FarmAddr = RT_NULL;
    }

    psDevCcap = psDevSensor = RT_NULL;

    return psDevCcap;
}

static void ccap_sensor_fini(rt_device_t psDevCcap, rt_device_t psDevSensor)
{
    if (psDevSensor)
        rt_device_close(psDevSensor);

    if (psDevCcap)
        rt_device_close(psDevCcap);
}

static int ccap_save_frame(char *szFilename, const void *data, size_t size)
{
    int fd;
    int wrote_size = 0;

    if ((szFilename == RT_NULL) || (data == RT_NULL) || (size == 0U))
    {
        return -1;
    }

    ccap_saver_dcache_invalidate(data, size);

    fd = open(szFilename, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
    {
        LOG_E("Could not open %s for writing.", szFilename);
        goto exit_ccap_save_planar_frame;
    }

    if ((wrote_size = (int)write(fd, data, size)) != (int)size)
    {
        LOG_E("Could not write to %s (%d != %lu).", szFilename, wrote_size, (unsigned long)size);
        goto exit_ccap_save_planar_frame;
    }

    wrote_size = (int)size;

    LOG_I("Output %s", szFilename);

exit_ccap_save_planar_frame:

    if (fd >= 0)
    {
        close(fd);
    }

    return wrote_size;
}

static void ccap_grabber(void *parameter)
{
    ccap_grabber_param_t psGrabberParam = (ccap_grabber_param_t)parameter;
    ccap_grabber_context sGrabberContext;

    rt_device_t psDevCcap = RT_NULL;

    rt_memset((void *)&sGrabberContext, 0, sizeof(ccap_grabber_context));

    sGrabberContext.semFrameEnd = rt_sem_create(psGrabberParam->devname_ccap, 0, RT_IPC_FLAG_FIFO);
    if (sGrabberContext.semFrameEnd == RT_NULL)
    {
        LOG_E("Can't allocate sem resource %s", psGrabberParam->devname_ccap);
        goto exit_ccap_grabber;
    }

    /* initial ccap & sensor*/
    psDevCcap = ccap_sensor_init(&sGrabberContext, psGrabberParam);
    if (psDevCcap == RT_NULL)
    {
        LOG_E("Can't init %s and %s", psGrabberParam->devname_ccap, psGrabberParam->devname_sensor);
        goto exit_ccap_grabber;
    }

    ccap_saver_dcache_invalidate(
        sGrabberContext.sCcapConfig.sPipeInfo_Packet.pu8FarmAddr,
        (size_t)sGrabberContext.sCcapConfig.sPipeInfo_Packet.u32Width *
        (size_t)sGrabberContext.sCcapConfig.sPipeInfo_Packet.u32Height * 2U);
    ccap_saver_dcache_invalidate(
        sGrabberContext.sCcapConfig.sPipeInfo_Planar.pu8FarmAddr,
        (size_t)sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Width *
        (size_t)sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Height * 2U);

    /* Start to capture */
    if (rt_device_control(psDevCcap, CCAP_CMD_START_CAPTURE, RT_NULL) != RT_EOK)
    {
        LOG_E("Can't start %s", psGrabberParam->devname_ccap);
        goto exit_ccap_grabber;
    }

    while (1)
    {
        if (sGrabberContext.semFrameEnd)
        {
            rt_sem_take(sGrabberContext.semFrameEnd, RT_WAITING_FOREVER);
        }

        sGrabberContext.u32FrameEnd++;
        LOG_I("%s Grabbed %d", psGrabberParam->devname_ccap, sGrabberContext.u32FrameEnd);

        if (sGrabberContext.u32FrameEnd == 30)
        {
            char szFilename[160];
            const char *dir_prefix = (rt_strcmp(psGrabberParam->save_dir, "/") == 0) ? "" : psGrabberParam->save_dir;
            uint32_t u32Factor = 0;

            LOG_I("%s Capturing %d -> '%s'",
                  psGrabberParam->devname_ccap,
                  sGrabberContext.u32FrameEnd,
                  psGrabberParam->save_dir);

#if defined(CCAP_CTL_PLNEN)
            if (sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32PixFmt == CCAP_PAR_PLNFMT_YUV420)
            {
                u32Factor = 3;
                rt_snprintf(szFilename, sizeof(szFilename), "%s/%08u_%dx%d.yuv420p",
                            dir_prefix,
                            (unsigned int)rt_tick_get(),
                            sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Width,
                            sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Height);
            }
            else if (sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32PixFmt == CCAP_PAR_PLNFMT_YUV422)
            {
                u32Factor = 4;
                rt_snprintf(szFilename, sizeof(szFilename), "%s/%08u_%s_%dx%d.yuv422p",
                            dir_prefix,
                            (unsigned int)rt_tick_get(),
                            psGrabberParam->devname_ccap,
                            sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Width,
                            sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Height);
            }

            if (u32Factor > 0)
            {
                /* Save YUV422 or YUV420 frame from planar pipe */
                ccap_save_frame(szFilename, (const void *)sGrabberContext.sCcapConfig.sPipeInfo_Planar.pu8FarmAddr, sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Width * sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Height * u32Factor / 2);
            }
#endif

            /* Save RGB565 frame from packet pipe */
            rt_snprintf(szFilename, sizeof(szFilename), "%s/%08u_%s_%dx%d.rgb565",
                        dir_prefix,
                        (unsigned int)rt_tick_get(),
                        psGrabberParam->devname_ccap,
                        sGrabberContext.sCcapConfig.sPipeInfo_Packet.u32Width,
                        sGrabberContext.sCcapConfig.sPipeInfo_Packet.u32Height);

            ccap_save_frame(szFilename, (const void *)sGrabberContext.sCcapConfig.sPipeInfo_Packet.pu8FarmAddr, sGrabberContext.sCcapConfig.sPipeInfo_Packet.u32Width * sGrabberContext.sCcapConfig.sPipeInfo_Packet.u32Height * 2);

            break;
        }
    }

exit_ccap_grabber:

    if (psDevCcap != RT_NULL)
    {
        (void)rt_device_control(psDevCcap, CCAP_CMD_STOP_CAPTURE, RT_NULL);
        ccap_sensor_fini(psDevCcap, rt_device_find(psGrabberParam->devname_sensor));
    }

    if (sGrabberContext.sCcapConfig.sPipeInfo_Packet.pu8FarmAddr != RT_NULL)
    {
        rt_free_align(sGrabberContext.sCcapConfig.sPipeInfo_Packet.pu8FarmAddr);
    }
    if (sGrabberContext.sCcapConfig.sPipeInfo_Planar.pu8FarmAddr != RT_NULL)
    {
        rt_free_align(sGrabberContext.sCcapConfig.sPipeInfo_Planar.pu8FarmAddr);
    }
    if (sGrabberContext.semFrameEnd != RT_NULL)
    {
        (void)rt_sem_delete(sGrabberContext.semFrameEnd);
    }
}

static void ccap_grabber_create(ccap_grabber_param_t psGrabberParam)
{
    rt_thread_t ccap_thread = rt_thread_find(psGrabberParam->thread_name);
    if (ccap_thread == RT_NULL)
    {
        ccap_thread = rt_thread_create(psGrabberParam->thread_name,
                                       ccap_grabber,
                                       psGrabberParam,
                                       THREAD_STACK_SIZE,
                                       THREAD_PRIORITY,
                                       THREAD_TIMESLICE);

        if (ccap_thread != RT_NULL)
            rt_thread_startup(ccap_thread);
    }
}

static const char *ccap_saver_resolve_dir(const char *arg_dir)
{
    static const char *const s_candidates[] =
    {
        "/sd1",
        "/sd0",
        "/rawnand",
        "/spinand",
        "/udisk",
        "/spinor",
        "/nfi",
        "/nand",
        "/sf",
        "/tmp",
        "/",
    };
    rt_size_t i;

    if ((arg_dir != RT_NULL) && (arg_dir[0] != '\0'))
    {
        return arg_dir;
    }

    for (i = 0U; i < (sizeof(s_candidates) / sizeof(s_candidates[0])); i++)
    {
        char probe[64];
        int fd;

        if (rt_strcmp(s_candidates[i], "/") == 0)
        {
            rt_snprintf(probe, sizeof(probe), "/.ccap_wtest");
        }
        else
        {
            rt_snprintf(probe, sizeof(probe), "%s/.ccap_wtest", s_candidates[i]);
        }

        fd = open(probe, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd >= 0)
        {
            close(fd);
            (void)unlink(probe);
            return s_candidates[i];
        }
    }

    return RT_NULL;
}

int ccap_saver(int argc, char **argv)
{
    char dir_buf[96];
    const char *save_dir;
    rt_size_t len;

    if ((argc > 2) ||
        ((argc == 2) && ((rt_strcmp(argv[1], "-h") == 0) || (rt_strcmp(argv[1], "--help") == 0))))
    {
        rt_kprintf("Usage: nu_ccap_saver [dir]\n");
        rt_kprintf("  Capture 30 frames from CCAP and save planar/RGB565 frames to [dir].\n");
        rt_kprintf("  Example: nu_ccap_saver /sd1\n");
        return 0;
    }

    save_dir = ccap_saver_resolve_dir((argc == 2) ? argv[1] : RT_NULL);
    if (save_dir == RT_NULL)
    {
        LOG_E("No writable filesystem found (root '/' is read-only ROMFS); mount SD/NAND or pass <dir>.");
        return -1;
    }

    rt_strncpy(dir_buf, save_dir, sizeof(dir_buf) - 1U);
    dir_buf[sizeof(dir_buf) - 1U] = '\0';
    len = rt_strlen(dir_buf);
    while ((len > 1U) && (dir_buf[len - 1U] == '/'))
    {
        dir_buf[--len] = '\0';
    }

#if defined(BSP_USING_CCAP0)
    static ccap_grabber_param ccap0_grabber_param = {"grab0", "ccap0", "sensor0", ""};
    rt_strncpy(ccap0_grabber_param.save_dir, dir_buf, sizeof(ccap0_grabber_param.save_dir) - 1U);
    ccap0_grabber_param.save_dir[sizeof(ccap0_grabber_param.save_dir) - 1U] = '\0';
    ccap_grabber_create(&ccap0_grabber_param);
#endif
#if defined(BSP_USING_CCAP1)
    static ccap_grabber_param ccap1_grabber_param = {"grab1", "ccap1", "sensor1", ""};
    rt_strncpy(ccap1_grabber_param.save_dir, dir_buf, sizeof(ccap1_grabber_param.save_dir) - 1U);
    ccap1_grabber_param.save_dir[sizeof(ccap1_grabber_param.save_dir) - 1U] = '\0';
    ccap_grabber_create(&ccap1_grabber_param);
#endif
    return 0;
}
MSH_CMD_EXPORT_ALIAS(ccap_saver, nu_ccap_saver, camera saver demo: nu_ccap_saver [dir]);
#endif

/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(BSP_USING_CCAP)

#include <rtthread.h>
#include <rthw.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(SOC_SERIES_MA35D1) || defined(USE_MA35_AARCH64) || defined(USE_MA35_RTP)
#include "drv_common.h"
#endif
#include "drv_ccap.h"
#include "ccap_demo.h"
#if defined(RT_USING_DFS) && defined(DFS_USING_POSIX)
#include <unistd.h>
#include <fcntl.h>
#include <dfs_file.h>
#endif

#undef LOG_TAG
#define LOG_TAG                 "ccap.demo"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define THREAD_PRIORITY         5
#define THREAD_STACK_SIZE       4096
#define THREAD_TIMESLICE        5

#if defined(RT_ALIGN_SIZE) && (RT_ALIGN_SIZE > 64)
#define CCAP_DMA_ALIGN          ((rt_size_t)RT_ALIGN_SIZE)
#else
#define CCAP_DMA_ALIGN          (64U)
#endif

//#define DEF_CROP_PACKET_RECT
//#define DEF_SWITCH_BASE_ADDR_ISR
//#define DEF_FRAMERATE_DIV2

#define DEF_DURATION         10
#define DEF_PREVIEW

#if defined(BSP_USING_CCAP0) && defined(BSP_USING_CCAP1)
#define DEF_GRID_VIEW 1
#elif defined(BSP_USING_CCAP0) || defined(BSP_USING_CCAP1)
#define DEF_GRID_VIEW 0
#endif

#define DEF_BINARIZATION_VIEW  DEF_GRID_VIEW
#define DEF_ENABLE_PLANAR_PIPE DEF_BINARIZATION_VIEW

typedef struct
{
    char *thread_name;
    char *devname_ccap;
    char *devname_sensor;
    char *devname_lcd;

    uint32_t ccap_binarization;
    uint32_t ccap_y_threshold;

    volatile rt_bool_t running;
    volatile rt_bool_t stop_req;
    rt_sem_t           done_sem;

    ccap_view_info_t ccap_viewinfo_planar;
    ccap_view_info_t ccap_viewinfo_packet;
    ccap_view_info_t ccap_viewinfo_binarization;
} ccap_grabber_param;
typedef ccap_grabber_param *ccap_grabber_param_t;

typedef struct
{
    ccap_config    sCcapConfig;
    struct rt_device_graphic_info sLcdInfo;
    uintptr_t      uCurFBPointer;
    uint32_t       u32FrameEnd;
    volatile uint32_t u32ISRFrameEnd;
    volatile rt_tick_t tCalStart;
    volatile rt_tick_t tCalEnd;
    uint32_t       u32AppliedFlickerQ4;
    rt_sem_t       semFrameEnd;
    ccap_view_info viewinfo_binarization;
    rt_device_t    psDevCcap;
    rt_device_t    psDevLcd;
    int            i32FBSize;
    int            i32VRAMPiece;
} ccap_grabber_context;
typedef ccap_grabber_context *ccap_grabber_context_t;

static ccap_grabber_param ccap_grabber_param_array[evCCAP_Cnt] =
{
#if defined(BSP_USING_CCAP0)
    {
        .thread_name       = "grab0",
        .devname_ccap      = "ccap0",
        .devname_sensor    = "sensor0",
        .devname_lcd       = "lcd",
        .ccap_y_threshold  = 128,
        .ccap_binarization = 1,
    },
#endif
#if defined(BSP_USING_CCAP1)
    {
        .thread_name       = "grab1",
        .devname_ccap      = "ccap1",
        .devname_sensor    = "sensor1",
        .devname_lcd       = "lcd",
        .ccap_y_threshold  = 128,
        .ccap_binarization = 1,
    },
#endif
};
static uint32_t s_u32LCDToggle = 0;
static volatile rt_bool_t s_ccap_demo_active = RT_FALSE;
static rt_device_t s_psDevLcd = RT_NULL;
static rt_bool_t s_bDrawDirect = RT_FALSE;
static rt_bool_t s_bLcdOpened = RT_FALSE;
static int s_i32OrigLcdFmt = -1;

static void ccap_demo_dcache_invalidate(const void *addr, size_t size)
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

static void switch_framebuffers(ccap_grabber_context_t psGrabberContext)
{
    ccap_config sCcapConfig = { 0 };

    sCcapConfig.sPipeInfo_Packet.pu8FarmAddr = psGrabberContext->sCcapConfig.sPipeInfo_Packet.pu8FarmAddr + ((psGrabberContext->u32ISRFrameEnd + 1) % psGrabberContext->i32VRAMPiece) * psGrabberContext->i32FBSize;

#if DEF_ENABLE_PLANAR_PIPE
    sCcapConfig.sPipeInfo_Planar.pu8FarmAddr = psGrabberContext->sCcapConfig.sPipeInfo_Planar.pu8FarmAddr;
    sCcapConfig.sPipeInfo_Planar.u32Width = psGrabberContext->sCcapConfig.sPipeInfo_Planar.u32Width;
    sCcapConfig.sPipeInfo_Planar.u32Height = psGrabberContext->sCcapConfig.sPipeInfo_Planar.u32Height;
    sCcapConfig.sPipeInfo_Planar.u32PixFmt = psGrabberContext->sCcapConfig.sPipeInfo_Planar.u32PixFmt;
#endif

    ccap_demo_dcache_invalidate(sCcapConfig.sPipeInfo_Packet.pu8FarmAddr,
                                (size_t)psGrabberContext->i32FBSize);
#if DEF_ENABLE_PLANAR_PIPE
    ccap_demo_dcache_invalidate(
        sCcapConfig.sPipeInfo_Planar.pu8FarmAddr,
        (size_t)sCcapConfig.sPipeInfo_Planar.u32Width *
        (size_t)sCcapConfig.sPipeInfo_Planar.u32Height * 2U);
#endif

    /* Switch next frambuffer/ */
    rt_device_control(psGrabberContext->psDevCcap, CCAP_CMD_SET_BASEADDR, &sCcapConfig);
}

static void nu_ccap_event_hook(void *pvData, rt_uint32_t u32EvtMask)
{
    ccap_grabber_context_t psGrabberContext = (ccap_grabber_context_t)pvData;

    if (u32EvtMask & NU_CCAP_FRAME_END)
    {
#if defined(DEF_SWITCH_BASE_ADDR_ISR)
        switch_framebuffers(psGrabberContext);
#endif
        psGrabberContext->u32ISRFrameEnd++;
        if (psGrabberContext->u32ISRFrameEnd == 4U)
        {
            psGrabberContext->tCalStart = rt_tick_get();
        }
        else if (psGrabberContext->u32ISRFrameEnd == 36U)
        {
            psGrabberContext->tCalEnd = rt_tick_get();
        }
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

static void hm1055_apply_60hz_flicker_step(rt_device_t psDevSensor, uint32_t step_q4, rt_bool_t bRestartShutter)
{
    uint32_t step_int  = step_q4 >> 4;
    uint32_t step_frac = step_q4 & 0x0FU;
    sensor_reg_val sReg;
    sensor_reg_val asRegs[9];
    rt_uint32_t i;

    if ((psDevSensor == RT_NULL) ||
        (psDevSensor->user_data == RT_NULL) ||
        (((sensor_priv_t)psDevSensor->user_data)->eId != evCCAPSNR_HM1055))
    {
        return;
    }

    if (bRestartShutter)
    {
        sReg.u16Addr = 0x0005;
        sReg.u16Val  = 0x00;
        (void)rt_device_control(psDevSensor, CCAP_SENSOR_CMD_WRITE_REG, &sReg);
    }

    asRegs[0].u16Addr = 0x0540; asRegs[0].u16Val = (rt_uint16_t)((step_int >> 8) & 0xFFU);
    asRegs[1].u16Addr = 0x0541; asRegs[1].u16Val = (rt_uint16_t)(step_int & 0xFFU);
    asRegs[2].u16Addr = 0x0542; asRegs[2].u16Val = (rt_uint16_t)((step_int >> 8) & 0xFFU);
    asRegs[3].u16Addr = 0x0543; asRegs[3].u16Val = (rt_uint16_t)(step_int & 0xFFU);
    asRegs[4].u16Addr = 0x0548; asRegs[4].u16Val = (rt_uint16_t)step_frac;
    asRegs[5].u16Addr = 0x0549; asRegs[5].u16Val = (rt_uint16_t)step_frac;
    asRegs[6].u16Addr = 0x0000; asRegs[6].u16Val = 0x01;
    asRegs[7].u16Addr = 0x0100; asRegs[7].u16Val = 0x01;
    asRegs[8].u16Addr = 0x0101; asRegs[8].u16Val = 0x01;

    for (i = 0U; i < (sizeof(asRegs) / sizeof(asRegs[0])); i++)
    {
        (void)rt_device_control(psDevSensor, CCAP_SENSOR_CMD_WRITE_REG, &asRegs[i]);
    }

    if (bRestartShutter)
    {
        sReg.u16Addr = 0x0005;
        sReg.u16Val  = 0x01;
        (void)rt_device_control(psDevSensor, CCAP_SENSOR_CMD_WRITE_REG, &sReg);
    }
}

static rt_device_t ccap_sensor_init(ccap_grabber_context_t psGrabberContext, ccap_grabber_param_t psGrabberParam)
{
    rt_err_t ret;
    ccap_view_info_t psViewInfo = RT_NULL;
    sensor_mode_info *psSensorModeInfo;
    rt_device_t psDevSensor = RT_NULL;
    rt_device_t psDevCcap = RT_NULL;
    struct rt_device_graphic_info *psLcdInfo = &psGrabberContext->sLcdInfo;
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

    /* Packet pipe for preview */
    if (DEF_GRID_VIEW)
    {
        psCcapConfig->sPipeInfo_Packet.u32Width    = psLcdInfo->width / 2;
        psCcapConfig->sPipeInfo_Packet.u32Height   = psLcdInfo->height / 2;
        psCcapConfig->sPipeInfo_Packet.u32PixFmt   = (psLcdInfo->pixel_format == RTGRAPHIC_PIXEL_FORMAT_RGB565) ? CCAP_PAR_OUTFMT_RGB565 : 0;
        psCcapConfig->u32Stride_Packet             = psLcdInfo->width;
        if (!rt_strcmp(psGrabberParam->devname_ccap, "ccap1"))
            psCcapConfig->sPipeInfo_Packet.pu8FarmAddr = psLcdInfo->framebuffer + (psCcapConfig->sPipeInfo_Packet.u32Width * 2);
        else
            psCcapConfig->sPipeInfo_Packet.pu8FarmAddr = psLcdInfo->framebuffer;
    }
    else
    {
        psCcapConfig->sPipeInfo_Packet.pu8FarmAddr = psLcdInfo->framebuffer;
        psCcapConfig->sPipeInfo_Packet.u32Height   = psLcdInfo->height;
        psCcapConfig->sPipeInfo_Packet.u32Width    = psLcdInfo->width;
        psCcapConfig->sPipeInfo_Packet.u32PixFmt   = (psLcdInfo->pixel_format == RTGRAPHIC_PIXEL_FORMAT_RGB565) ? CCAP_PAR_OUTFMT_RGB565 : 0;
        psCcapConfig->u32Stride_Packet             = psLcdInfo->width;
    }

    /* Planar pipe for encoding */
#if DEF_ENABLE_PLANAR_PIPE
    psCcapConfig->sPipeInfo_Planar.u32Width    = psLcdInfo->width / 2;
    psCcapConfig->sPipeInfo_Planar.u32Height   = psLcdInfo->height / 2;
    psCcapConfig->sPipeInfo_Planar.pu8FarmAddr = rt_malloc_align(
        RT_ALIGN(psCcapConfig->sPipeInfo_Planar.u32Height * psCcapConfig->sPipeInfo_Planar.u32Width * 2U, CCAP_DMA_ALIGN),
        CCAP_DMA_ALIGN);
    psCcapConfig->sPipeInfo_Planar.u32PixFmt   = CCAP_PAR_PLNFMT_YUV420;
    psCcapConfig->u32Stride_Planar             = psCcapConfig->sPipeInfo_Planar.u32Width;

    if (psCcapConfig->sPipeInfo_Planar.pu8FarmAddr == RT_NULL)
    {
        psCcapConfig->sPipeInfo_Planar.u32Height = 0;
        psCcapConfig->sPipeInfo_Planar.u32Width  = 0;
        psCcapConfig->sPipeInfo_Planar.u32PixFmt = 0;
        psCcapConfig->u32Stride_Planar           = 0;
    }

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

#if defined(DEF_CROP_PACKET_RECT)
    /* Set cropping rectangle */
    if (psViewInfo->u32Width >= psCcapConfig->sPipeInfo_Packet.u32Width)
    {
        /* sensor.width >= preview.width */
        psCcapConfig->sRectCropping.x = (psViewInfo->u32Width - psCcapConfig->sPipeInfo_Packet.u32Width) / 2;
        psCcapConfig->sRectCropping.width  = psCcapConfig->sPipeInfo_Packet.u32Width;
    }
    else
    {
        /* sensor.width < preview.width */
        psCcapConfig->sRectCropping.x = 0;
        psCcapConfig->sRectCropping.width  = psViewInfo->u32Width;
    }

    if (psViewInfo->u32Height >= psCcapConfig->sPipeInfo_Packet.u32Height)
    {
        /* sensor.height >= preview.height */
        psCcapConfig->sRectCropping.y = (psViewInfo->u32Height - psCcapConfig->sPipeInfo_Packet.u32Height) / 2;
        psCcapConfig->sRectCropping.height = psCcapConfig->sPipeInfo_Packet.u32Height;
    }
    else
    {
        /* sensor.height < preview.height */
        psCcapConfig->sRectCropping.y = 0;
        psCcapConfig->sRectCropping.height = psViewInfo->u32Height;
    }
#else
    /* Set cropping rectangle */
    psCcapConfig->sRectCropping.x      = 0;
    psCcapConfig->sRectCropping.y      = 0;
    psCcapConfig->sRectCropping.width  = psViewInfo->u32Width;
    psCcapConfig->sRectCropping.height = psViewInfo->u32Height;
#endif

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
        if ((i32SenClk > 30000000) && DEF_GRID_VIEW && DEF_ENABLE_PLANAR_PIPE)
        {
            i32SenClk = 30000000; /* Bandwidth limitation: Slow down sensor clock (exact 1/2 of 60MHz for 60Hz anti-flicker) */
        }

        /* speed up pixel clock */
        if (rt_device_control(psDevCcap, CCAP_CMD_SET_SENCLK, (void *)&i32SenClk) != RT_EOK)
        {
            LOG_E("Can't feed setting.");
            goto fail_ccap_init;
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

        /* Pre-apply exact 60Hz flicker step BEFORE capture/AE converges */
        if ((psDevSensor->user_data != RT_NULL) &&
            (((sensor_priv_t)psDevSensor->user_data)->eId == evCCAPSNR_HM1055))
        {
            uint32_t u32InitQ4 = 0x0BC0U; /* 188.00 lines @ 30 FPS */
            if ((i32SenClk == 30000000) &&
                (psSensorModeInfo->sViewInfo.u32Width == 640U) &&
                (psSensorModeInfo->sViewInfo.u32Height == 480U))
            {
                u32InitQ4 = 0x06F8U; /* 111.50 lines @ 17.79 FPS (30 MHz VGA) */
            }
            hm1055_apply_60hz_flicker_step(psDevSensor, u32InitQ4, RT_TRUE);
            psGrabberContext->u32AppliedFlickerQ4 = u32InitQ4;
        }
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

#if DEF_BINARIZATION_VIEW
/* Software rendering. */
static void ccap_binarization_draw(rt_device_t psDevCcap, ccap_grabber_context_t psGrabberContext, uint32_t u32Thd)
{
    rt_err_t ret;
    ccap_bin_config sBinConf;

    ccap_demo_dcache_invalidate(
        psGrabberContext->sCcapConfig.sPipeInfo_Planar.pu8FarmAddr,
        (size_t)psGrabberContext->sCcapConfig.sPipeInfo_Planar.u32Width *
        (size_t)psGrabberContext->sCcapConfig.sPipeInfo_Planar.u32Height * 3U / 2U);

    rt_memcpy(&sBinConf.sPipeInfo_Src, &psGrabberContext->sCcapConfig.sPipeInfo_Planar, sizeof(ccap_view_info));
    rt_memcpy(&sBinConf.sPipeInfo_Dst, &psGrabberContext->sCcapConfig.sPipeInfo_Packet, sizeof(ccap_view_info));
    sBinConf.sPipeInfo_Dst.pu8FarmAddr = psGrabberContext->sCcapConfig.sPipeInfo_Packet.pu8FarmAddr +
                                         psGrabberContext->sCcapConfig.u32Stride_Packet *
                                             psGrabberContext->sCcapConfig.sPipeInfo_Packet.u32Height * 2;
    sBinConf.u32Threshold = u32Thd;
    sBinConf.u32Stride_Dst = psGrabberContext->sCcapConfig.u32Stride_Packet;

    ret = rt_device_control(psDevCcap, CCAP_CMD_BINARIZATION_FLUSH, &sBinConf);
    if (ret != RT_EOK)
    {
        LOG_E("Can't do binarization flush");
    }
}

static ccap_view_info_t ccap_binarization_update(rt_device_t psDevCcap, ccap_view_info_t bin, ccap_view_info_t planar, uint32_t u32Thd)
{
    rt_err_t ret;
    ccap_bin_config sBinConf;

    if ((bin == RT_NULL) || (planar == RT_NULL))
    {
        return RT_NULL;
    }

    ccap_demo_dcache_invalidate(
        planar->pu8FarmAddr,
        (size_t)planar->u32Width * (size_t)planar->u32Height * 3U / 2U);

    bin->u32Width = planar->u32Width;
    bin->u32Height = planar->u32Height;
    bin->u32PixFmt = CCAP_PAR_OUTFMT_ONLY_Y;

    rt_memcpy(&sBinConf.sPipeInfo_Src, planar, sizeof(ccap_view_info));
    rt_memcpy(&sBinConf.sPipeInfo_Dst, bin, sizeof(ccap_view_info));
    sBinConf.u32Threshold = u32Thd;
    sBinConf.u32Stride_Dst = bin->u32Width;

    ret = rt_device_control(psDevCcap, CCAP_CMD_BINARIZATION_FLUSH, &sBinConf);
    if (ret != RT_EOK)
    {
        LOG_E("Can't do binarization flush");
    }

    return bin;
}

ccap_view_info_t ccap_get_binarization(E_CCAP_INDEX evCCAPIdx)
{
    if ((rt_uint32_t)evCCAPIdx >= (rt_uint32_t)evCCAP_Cnt)
    {
        return RT_NULL;
    }

    return ccap_grabber_param_array[evCCAPIdx].ccap_viewinfo_binarization;
}

int ccap_set_y_threshold(E_CCAP_INDEX evCCAPIdx, int i32YThd)
{
    if ((rt_uint32_t)evCCAPIdx >= (rt_uint32_t)evCCAP_Cnt)
    {
        return -1;
    }

    if ((i32YThd >= 0) && (i32YThd < 256))
    {
        ccap_grabber_param_array[evCCAPIdx].ccap_y_threshold = i32YThd & 0xFF;
        return 0;
    }

    return -2;
}

int ccap_enable_binarization(E_CCAP_INDEX evCCAPIdx, int bOnOff)
{
    if ((rt_uint32_t)evCCAPIdx >= (rt_uint32_t)evCCAP_Cnt)
    {
        return -1;
    }

    ccap_grabber_param_array[evCCAPIdx].ccap_binarization = (bOnOff > 0) ? 1 : 0;

    return 0;
}

// 0: Line offset=0, others: Line offset=LCDHeight/2
int ccap_lcd_toggle(uint32_t u32LCDToggle)
{
    s_u32LCDToggle = (u32LCDToggle > 0) ? 1 : 0;
    return s_u32LCDToggle;
}

int ccap_binarization_config(int argc, char *argv[])
{
    // argc=1: thd value
    int index, y_thd, b_onoff, lcd_toggle;
    if (argc != 5)
    {
        rt_kprintf("Usage: nu_ccap_binarization_config <ccap_idx:0|1> <y_threshold:0..255> <on:0|1> <lcd_toggle:0|1>\n");
        rt_kprintf("  Example: nu_ccap_binarization_config 0 128 1 0\n");
        return -1;
    }

    index = atoi(argv[1]);
    y_thd = atoi(argv[2]);
    b_onoff = atoi(argv[3]);
    lcd_toggle = atoi(argv[4]);

    ccap_set_y_threshold(index, y_thd);
    ccap_enable_binarization(index, b_onoff);
    ccap_lcd_toggle(lcd_toggle);

    return 0;
}
MSH_CMD_EXPORT_ALIAS(ccap_binarization_config, nu_ccap_binarization_config, configure CCAP binarization: nu_ccap_binarization_config <idx> <thresh> <on> <toggle>);

#endif

#if (DEF_ENABLE_PLANAR_PIPE) && defined(RT_USING_DFS) && defined(DFS_USING_POSIX)
static int ccap_save_file(char *filepath, const void *data, size_t size)
{
    int fd;
    int wrote_size = 0;

    if ((filepath == RT_NULL) || (size == 0U) || (data == RT_NULL))
    {
        return -1;
    }

    ccap_demo_dcache_invalidate(data, size);

    fd = open(filepath, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
    {
        LOG_E("Could not open %s for writing.", filepath);
        goto exit_ccap_save_file;
    }

    if ((wrote_size = (int)write(fd, data, size)) != (int)size)
    {
        LOG_E("Could not write to %s (%d != %lu).", filepath, wrote_size, (unsigned long)size);
        goto exit_ccap_save_file;
    }

    wrote_size = (int)size;

exit_ccap_save_file:

    if (fd >= 0)
    {
        close(fd);
    }

    return wrote_size;
}

int ccap_save_image(E_CCAP_INDEX evCCAPIdx, const char *szSavedFileFolderPath, E_SAVE_PIPE evSavePipe)
{
    char szFilename[128];
    const char *folder_prefix;
    const char *lead_slash;
    ccap_view_info_t psCCAPViewInfo = RT_NULL;
    int filesize = 0;

    if (((rt_uint32_t)evCCAPIdx >= (rt_uint32_t)evCCAP_Cnt) || (szSavedFileFolderPath == RT_NULL))
    {
        return -1;
    }

    switch (evSavePipe)
    {
    case evSP_BINARIZATION:
        psCCAPViewInfo = ccap_grabber_param_array[evCCAPIdx].ccap_viewinfo_binarization;
        break;

    case evSP_PACKET:
        psCCAPViewInfo = ccap_grabber_param_array[evCCAPIdx].ccap_viewinfo_packet;
        break;

    case evSP_PLANAR:
        psCCAPViewInfo = ccap_grabber_param_array[evCCAPIdx].ccap_viewinfo_planar;
        break;

    default:
        return -1;
    }

    if ((psCCAPViewInfo == RT_NULL) ||
        (psCCAPViewInfo->pu8FarmAddr == RT_NULL) ||
        (psCCAPViewInfo->u32Width == 0U) ||
        (psCCAPViewInfo->u32Height == 0U))
    {
        LOG_W("CCAP%d pipe %d is not active; start 'nu_ccap_demo' first",
              (int)evCCAPIdx,
              (int)evSavePipe);
        return -1;
    }

    folder_prefix = (rt_strcmp(szSavedFileFolderPath, "/") == 0) ? "" : szSavedFileFolderPath;
    lead_slash    = ((folder_prefix[0] == '\0') || (folder_prefix[0] == '/')) ? "" : "/";

    switch (evSavePipe)
    {
    case evSP_BINARIZATION:
    {
        rt_snprintf(szFilename,
                    sizeof(szFilename),
                    "%s%s/%08u_binarization.bin",
                    lead_slash,
                    folder_prefix,
                    (unsigned int)rt_tick_get());
        filesize = (int)(psCCAPViewInfo->u32Width * psCCAPViewInfo->u32Height);
    }
    break;

    case evSP_PACKET:
    {
        filesize = (int)(psCCAPViewInfo->u32Width * psCCAPViewInfo->u32Height * 2U);

        switch (psCCAPViewInfo->u32PixFmt)
        {
        case CCAP_PAR_OUTFMT_ONLY_Y:
            filesize = (int)(psCCAPViewInfo->u32Width * psCCAPViewInfo->u32Height);
            rt_snprintf(szFilename,
                        sizeof(szFilename),
                        "%s%s/%08u_only_y.bin",
                        lead_slash,
                        folder_prefix,
                        (unsigned int)rt_tick_get());
            break;

        case CCAP_PAR_OUTFMT_RGB555:
            rt_snprintf(szFilename,
                        sizeof(szFilename),
                        "%s%s/%08u_rgb555.bin",
                        lead_slash,
                        folder_prefix,
                        (unsigned int)rt_tick_get());
            break;

        case CCAP_PAR_OUTFMT_RGB565:
            rt_snprintf(szFilename,
                        sizeof(szFilename),
                        "%s%s/%08u_rgb565.bin",
                        lead_slash,
                        folder_prefix,
                        (unsigned int)rt_tick_get());
            break;

        case CCAP_PAR_OUTFMT_YUV422:
            rt_snprintf(szFilename,
                        sizeof(szFilename),
                        "%s%s/%08u_yuv422.bin",
                        lead_slash,
                        folder_prefix,
                        (unsigned int)rt_tick_get());
            break;

        default:
            return -1;
        }
    }
    break;

    case evSP_PLANAR:
    {
        uint32_t u32Factor = 0;

        switch (psCCAPViewInfo->u32PixFmt)
        {
        case CCAP_PAR_PLNFMT_YUV420:
        {
            u32Factor = 3;
            rt_snprintf(szFilename,
                        sizeof(szFilename),
                        "%s%s/%08u_yuv420p.bin",
                        lead_slash,
                        folder_prefix,
                        (unsigned int)rt_tick_get());
        }
        break;

        case CCAP_PAR_PLNFMT_YUV422:
        {
            u32Factor = 4;
            rt_snprintf(szFilename,
                        sizeof(szFilename),
                        "%s%s/%08u_yuv422p.bin",
                        lead_slash,
                        folder_prefix,
                        (unsigned int)rt_tick_get());
        }
        break;

        default:
            return -1;
        }

        filesize = (int)(psCCAPViewInfo->u32Width * psCCAPViewInfo->u32Height * u32Factor / 2U);
    }
    break;

    default:
        return -1;
    }

    rt_kprintf("Will write %s %d @%p\n", szFilename, filesize, psCCAPViewInfo->pu8FarmAddr);

    return ccap_save_file(szFilename,
                          (const void *)psCCAPViewInfo->pu8FarmAddr,
                          (size_t)filesize);
}

static const char *ccap_resolve_save_dir(const char *arg_dir)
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

int ccap_save_image_test(int argc, char **argv)
{
    char dir_buf[96];
    const char *save_dir;
    rt_size_t len;

    if ((argc > 2) ||
        ((argc == 2) && ((rt_strcmp(argv[1], "-h") == 0) || (rt_strcmp(argv[1], "--help") == 0))))
    {
        rt_kprintf("Usage: nu_ccap_save_image_test [dir]\n");
        rt_kprintf("  Save active CCAP pipe frames (binarization/packet/planar) to [dir].\n");
        rt_kprintf("  When [dir] is omitted, auto-selects a writable mount (/sd1, /sd0, /rawnand, /spinand, /udisk, /spinor).\n");
        rt_kprintf("  Example: nu_ccap_save_image_test /sd1\n");
        return 0;
    }

    save_dir = ccap_resolve_save_dir((argc == 2) ? argv[1] : RT_NULL);
    if (save_dir == RT_NULL)
    {
        LOG_E("No writable filesystem found (root '/' is read-only ROMFS); mount SD/NAND or pass <dir>.");
        rt_kprintf("Usage: nu_ccap_save_image_test [dir]  (e.g. nu_ccap_save_image_test /sd1)\n");
        return -1;
    }

    rt_strncpy(dir_buf, save_dir, sizeof(dir_buf) - 1U);
    dir_buf[sizeof(dir_buf) - 1U] = '\0';
    len = rt_strlen(dir_buf);
    while ((len > 1U) && (dir_buf[len - 1U] == '/'))
    {
        dir_buf[--len] = '\0';
    }

    LOG_I("Saving CCAP images to '%s'", dir_buf);

#if defined(BSP_USING_CCAP0)
    ccap_save_image(evCCAP0, dir_buf, evSP_BINARIZATION);
    ccap_save_image(evCCAP0, dir_buf, evSP_PACKET);
    ccap_save_image(evCCAP0, dir_buf, evSP_PLANAR);
#endif
#if defined(BSP_USING_CCAP1)
    ccap_save_image(evCCAP1, dir_buf, evSP_BINARIZATION);
    ccap_save_image(evCCAP1, dir_buf, evSP_PACKET);
    ccap_save_image(evCCAP1, dir_buf, evSP_PLANAR);
#endif

    return 0;
}
MSH_CMD_EXPORT_ALIAS(ccap_save_image_test, nu_ccap_save_image_test, save CCAP frames: nu_ccap_save_image_test [dir]);

#endif

int ccap_sensor_read_register(E_CCAP_INDEX evCCAPIdx, sensor_reg_val_t psSenorRegVal)
{
    rt_device_t dev;

    if ((rt_uint32_t)evCCAPIdx >= (rt_uint32_t)evCCAP_Cnt)
    {
        return -1;
    }

    dev = rt_device_find(ccap_grabber_param_array[evCCAPIdx].devname_sensor);
    if (!dev || !psSenorRegVal)
    {
        return -2;
    }
    else if (rt_device_control(dev, CCAP_SENSOR_CMD_READ_REG, psSenorRegVal) != RT_EOK)
    {
        return -3;
    }

    return 0;
}

int ccap_sensor_write_register(E_CCAP_INDEX evCCAPIdx, sensor_reg_val_t psSenorRegVal)
{
    rt_device_t dev;

    if ((rt_uint32_t)evCCAPIdx >= (rt_uint32_t)evCCAP_Cnt)
    {
        return -1;
    }

    dev = rt_device_find(ccap_grabber_param_array[evCCAPIdx].devname_sensor);
    if (!dev || !psSenorRegVal)
    {
        return -2;
    }
    else if (rt_device_control(dev, CCAP_SENSOR_CMD_WRITE_REG, psSenorRegVal) != RT_EOK)
    {
        return -3;
    }

    return 0;
}

int ccap_sensor_set_register(int argc, char *argv[])
{
    // argc=1: thd value
    int index, mode = 0;
    unsigned int addr, value;

    if (!((argc == 3) || (argc == 4)))
    {
        rt_kprintf("Usage:\n");
        rt_kprintf("  Read : nu_ccap_sensor_set_register <ccap_idx:0|1> <addr_hex>\n");
        rt_kprintf("  Write: nu_ccap_sensor_set_register <ccap_idx:0|1> <addr_hex> <val_hex>\n");
        rt_kprintf("  Example: nu_ccap_sensor_set_register 0 0x0001\n");
        return -1;
    }

    if (argc == 4)
    {
        mode = 1; //write mode
    }

    if (sscanf(argv[1], "%d", &index) != 1)
    {
        goto exit_ccap_sensor_register;
    }

    if (sscanf(argv[2], "0x%x", &addr) != 1)
    {
        goto exit_ccap_sensor_register;
    }

    if (mode)
    {
        sensor_reg_val sSensorRegVal = { 0 };

        if (sscanf(argv[3], "0x%x", &value) != 1)
        {
            goto exit_ccap_sensor_register;
        }

        sSensorRegVal.u16Addr = (uint16_t)addr;
        sSensorRegVal.u16Val = (uint16_t)value;

        if (!ccap_sensor_write_register((E_CCAP_INDEX)index, &sSensorRegVal))
        {
            rt_kprintf("Wrote %04x@%04x!\n", sSensorRegVal.u16Val, addr);
        }
    }
    else
    {
        sensor_reg_val sSensorRegVal = { 0 };

        sSensorRegVal.u16Addr = (uint16_t)addr;

        if (!ccap_sensor_read_register((E_CCAP_INDEX)index, &sSensorRegVal))
        {
            rt_kprintf("Read %04x@%04x\n", sSensorRegVal.u16Val, addr);
        }
    }

    return 0;

exit_ccap_sensor_register:
    rt_kprintf("Usage: nu_ccap_sensor_set_register <ccap_idx:0|1> <addr_hex> [val_hex]\n");
    return -1;
}
MSH_CMD_EXPORT_ALIAS(ccap_sensor_set_register, nu_ccap_sensor_set_register, read/write CCAP sensor reg: nu_ccap_sensor_set_register <idx> <addr_hex> [val_hex]);

static void hm1055_calibrate_60hz_flicker(ccap_grabber_context_t psGrabberContext,
                                          const char *devname_sensor,
                                          rt_tick_t dt_ticks,
                                          uint32_t frames)
{
    rt_device_t psDevSensor = rt_device_find(devname_sensor);
    uint64_t dt_ms;
    uint32_t vtotal = 752U;
    uint32_t fps_x100;
    uint32_t step_q4;
    uint32_t step_int;
    uint32_t step_frac;
    uint32_t diff_q4;
    sensor_reg_val sVHi = { 0x0398, 0 };
    sensor_reg_val sVLo = { 0x0399, 0 };

    if ((psDevSensor == RT_NULL) ||
        (psDevSensor->user_data == RT_NULL) ||
        (((sensor_priv_t)psDevSensor->user_data)->eId != evCCAPSNR_HM1055) ||
        (dt_ticks == 0U) ||
        (frames == 0U))
    {
        return;
    }

    dt_ms = ((uint64_t)dt_ticks * 1000ULL) / (uint64_t)RT_TICK_PER_SECOND;
    if (dt_ms == 0ULL)
    {
        return;
    }

    if ((rt_device_control(psDevSensor, CCAP_SENSOR_CMD_READ_REG, &sVHi) == RT_EOK) &&
        (rt_device_control(psDevSensor, CCAP_SENSOR_CMD_READ_REG, &sVLo) == RT_EOK))
    {
        uint32_t rd = (((uint32_t)sVHi.u16Val & 0xFFU) << 8) | ((uint32_t)sVLo.u16Val & 0xFFU);
        if ((rd >= 480U) && (rd <= 2000U))
        {
            vtotal = rd;
        }
    }

    fps_x100 = (uint32_t)(((uint64_t)frames * 100000ULL + (dt_ms / 2ULL)) / dt_ms);
    step_q4  = (uint32_t)(((uint64_t)frames * (uint64_t)vtotal * 1000ULL * 16ULL + (dt_ms * 60ULL)) / (dt_ms * 120ULL));
    if (step_q4 < 16U)
    {
        step_q4 = 16U;
    }
    step_int  = step_q4 >> 4;
    step_frac = step_q4 & 0x0FU;

    diff_q4 = (step_q4 >= psGrabberContext->u32AppliedFlickerQ4)
              ? (step_q4 - psGrabberContext->u32AppliedFlickerQ4)
              : (psGrabberContext->u32AppliedFlickerQ4 - step_q4);

    if (diff_q4 >= 2U)
    {
        hm1055_apply_60hz_flicker_step(psDevSensor, step_q4, RT_TRUE);
        psGrabberContext->u32AppliedFlickerQ4 = step_q4;
    }

    LOG_I("%s 60Hz flicker calibrated @ %u.%02u FPS (VTotal=%u): step=0x%04X.%X (%u.%02u lines%s)",
          devname_sensor,
          (unsigned int)(fps_x100 / 100U),
          (unsigned int)(fps_x100 % 100U),
          (unsigned int)vtotal,
          (unsigned int)step_int,
          (unsigned int)step_frac,
          (unsigned int)step_int,
          (unsigned int)((step_frac * 100U) / 16U),
          (diff_q4 >= 2U) ? ", updated" : ", locked");
}

static void ccap_grabber(void *parameter)
{
    rt_err_t ret;
    ccap_grabber_param_t psGrabberParam = (ccap_grabber_param_t)parameter;
    ccap_grabber_context sGrabberContext;

    rt_device_t psDevCcap = RT_NULL;
    rt_device_t psDevLcd = s_psDevLcd;

    rt_tick_t last, now;
    rt_bool_t bDrawDirect = s_bDrawDirect;
    rt_bool_t bFlickerCalDone = RT_FALSE;

    rt_memset((void *)&sGrabberContext, 0, sizeof(ccap_grabber_context));

    if (psDevLcd == RT_NULL)
    {
        LOG_E("Can't find %s", psGrabberParam->devname_lcd);
        goto exit_ccap_grabber;
    }

    /* Get LCD Info (already configured and opened by ccap_demo) */
    ret = rt_device_control(psDevLcd, RTGRAPHIC_CTRL_GET_INFO, &sGrabberContext.sLcdInfo);
    if (ret != RT_EOK)
    {
        LOG_E("Can't get LCD info %s", psGrabberParam->devname_lcd);
        goto exit_ccap_grabber;
    }

    sGrabberContext.uCurFBPointer = (uintptr_t)sGrabberContext.sLcdInfo.framebuffer;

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

#if defined(DEF_FRAMERATE_DIV2)
    /* Set frame rate / 2 */
    if (rt_device_control(psDevCcap, CCAP_CMD_SET_FRAMERATE_NM, (void *)(1 << 16 | 2)) != RT_EOK)
    {
        LOG_W("Can't set frame rate ", psGrabberParam->devname_ccap);
    }
#endif
    sGrabberContext.psDevCcap = psDevCcap;
    sGrabberContext.psDevLcd = psDevLcd;
    sGrabberContext.i32FBSize = sGrabberContext.sLcdInfo.width * sGrabberContext.sLcdInfo.height * (sGrabberContext.sLcdInfo.bits_per_pixel >> 3);
    sGrabberContext.i32VRAMPiece = (sGrabberContext.i32FBSize > 0)
                                   ? (int)(sGrabberContext.sLcdInfo.smem_len / (rt_uint32_t)sGrabberContext.i32FBSize)
                                   : 1;
    if (sGrabberContext.i32VRAMPiece < 1)
    {
        sGrabberContext.i32VRAMPiece = 1;
    }

#if DEF_ENABLE_PLANAR_PIPE
    sGrabberContext.viewinfo_binarization.u32Width  = sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Width;
    sGrabberContext.viewinfo_binarization.u32Height = sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Height;
    sGrabberContext.viewinfo_binarization.u32PixFmt = CCAP_PAR_OUTFMT_ONLY_Y;
    sGrabberContext.viewinfo_binarization.pu8FarmAddr = rt_malloc_align(
        RT_ALIGN(sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Width *
                 sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Height,
                 CCAP_DMA_ALIGN),
        CCAP_DMA_ALIGN);
    if (sGrabberContext.viewinfo_binarization.pu8FarmAddr == RT_NULL)
    {
        LOG_E("Can't allocate binarization buffer");
        goto exit_ccap_grabber;
    }
#endif

    ccap_demo_dcache_invalidate(
        sGrabberContext.sLcdInfo.framebuffer,
        (size_t)sGrabberContext.sLcdInfo.smem_len);
    ccap_demo_dcache_invalidate(
        sGrabberContext.sCcapConfig.sPipeInfo_Planar.pu8FarmAddr,
        (size_t)sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Width *
        (size_t)sGrabberContext.sCcapConfig.sPipeInfo_Planar.u32Height * 2U);

    /* Start to capture */
    if (rt_device_control(psDevCcap, CCAP_CMD_START_CAPTURE, RT_NULL) != RT_EOK)
    {
        LOG_E("Can't start %s", psGrabberParam->devname_ccap);
        goto exit_ccap_grabber;
    }

    psGrabberParam->ccap_viewinfo_packet = &sGrabberContext.sCcapConfig.sPipeInfo_Packet;
#if DEF_ENABLE_PLANAR_PIPE
    psGrabberParam->ccap_viewinfo_planar       = &sGrabberContext.sCcapConfig.sPipeInfo_Planar;
    psGrabberParam->ccap_viewinfo_binarization = &sGrabberContext.viewinfo_binarization;
#endif

    last = now = rt_tick_get();
    while (!psGrabberParam->stop_req)
    {
        if (sGrabberContext.semFrameEnd != RT_NULL)
        {
            if (rt_sem_take(sGrabberContext.semFrameEnd, rt_tick_from_millisecond(200)) != RT_EOK)
            {
                continue;
            }
        }

        if (psGrabberParam->stop_req)
        {
            break;
        }

        if (!bFlickerCalDone && (sGrabberContext.u32ISRFrameEnd >= 36U))
        {
            bFlickerCalDone = RT_TRUE;
            hm1055_calibrate_60hz_flicker(&sGrabberContext,
                                          psGrabberParam->devname_sensor,
                                          sGrabberContext.tCalEnd - sGrabberContext.tCalStart,
                                          32U);
        }

#if DEF_BINARIZATION_VIEW
        {
            if (psGrabberParam == &ccap_grabber_param_array[0])
            {
                static uint32_t u32LastToggle = 0;
                if (s_u32LCDToggle != u32LastToggle)
                {
                    uintptr_t uToggleBufPtr = sGrabberContext.uCurFBPointer + (uintptr_t)s_u32LCDToggle *
                                                                              (((uintptr_t)sGrabberContext.sLcdInfo.width *
                                                                                (uintptr_t)sGrabberContext.sLcdInfo.height *
                                                                                (uintptr_t)sGrabberContext.sLcdInfo.bits_per_pixel / 8U) /
                                                                               2U);

                    rt_device_control(psDevLcd, RTGRAPHIC_CTRL_PAN_DISPLAY, (void *)uToggleBufPtr);

                    u32LastToggle = s_u32LCDToggle;
                }
            }

            if (psGrabberParam->ccap_binarization)
            {
                ccap_binarization_draw(psDevCcap, &sGrabberContext, psGrabberParam->ccap_y_threshold);
            }

            {
                ccap_binarization_update(psDevCcap,
                                         psGrabberParam->ccap_viewinfo_binarization,
                                         psGrabberParam->ccap_viewinfo_planar,
                                         psGrabberParam->ccap_y_threshold);
            }
        }
#endif

#if defined(DEF_PREVIEW)
        if (!bDrawDirect)
        {
            struct rt_device_rect_info sRectInfo;

            sRectInfo.x = 0;
            sRectInfo.y = 0;
            sRectInfo.height = sGrabberContext.sLcdInfo.height;
            sRectInfo.width = sGrabberContext.sLcdInfo.width;

            rt_device_control(psDevLcd, RTGRAPHIC_CTRL_RECT_UPDATE, &sRectInfo);
        }
        else if (!DEF_GRID_VIEW)
        {
            uintptr_t uBufPtr = (uintptr_t)sGrabberContext.sCcapConfig.sPipeInfo_Packet.pu8FarmAddr +
                                (uintptr_t)(sGrabberContext.u32ISRFrameEnd % (uint32_t)sGrabberContext.i32VRAMPiece) *
                                (uintptr_t)sGrabberContext.i32FBSize;

            rt_device_control(psDevLcd, RTGRAPHIC_CTRL_PAN_DISPLAY, (void *)uBufPtr);

#if !defined(DEF_SWITCH_BASE_ADDR_ISR)
            switch_framebuffers(&sGrabberContext);
#if DEF_ENABLE_PLANAR_PIPE
            {
                int OpModeShutter = 1;
                /* One-shot mode, trigger next frame */
                rt_device_control(psDevCcap, CCAP_CMD_SET_OPMODE, &OpModeShutter);
            }
#endif
#endif
        }
#endif
        sGrabberContext.u32FrameEnd++;

        /* FPS */
        now = rt_tick_get();
        if ((now - last) >= (DEF_DURATION * 1000))
        {
            uint32_t u32CurrFPS = sGrabberContext.u32FrameEnd / DEF_DURATION;

            LOG_I("%s: %d FPS", psGrabberParam->devname_ccap, u32CurrFPS);
            sGrabberContext.u32FrameEnd = 0;
            last = now;
        }
    }
exit_ccap_grabber:

    psGrabberParam->ccap_viewinfo_packet       = RT_NULL;
    psGrabberParam->ccap_viewinfo_planar       = RT_NULL;
    psGrabberParam->ccap_viewinfo_binarization = RT_NULL;

    if (psDevCcap != RT_NULL)
    {
        (void)rt_device_control(psDevCcap, CCAP_CMD_STOP_CAPTURE, RT_NULL);
        ccap_sensor_fini(psDevCcap, rt_device_find(psGrabberParam->devname_sensor));
    }

    if (sGrabberContext.sCcapConfig.sPipeInfo_Planar.pu8FarmAddr != RT_NULL)
    {
        rt_free_align(sGrabberContext.sCcapConfig.sPipeInfo_Planar.pu8FarmAddr);
    }
    if (sGrabberContext.viewinfo_binarization.pu8FarmAddr != RT_NULL)
    {
        rt_free_align(sGrabberContext.viewinfo_binarization.pu8FarmAddr);
    }
    if (sGrabberContext.semFrameEnd != RT_NULL)
    {
        (void)rt_sem_delete(sGrabberContext.semFrameEnd);
    }

    psGrabberParam->running = RT_FALSE;
    if (psGrabberParam->done_sem != RT_NULL)
    {
        (void)rt_sem_release(psGrabberParam->done_sem);
    }
}

static rt_bool_t ccap_grabber_create(ccap_grabber_param_t psGrabberParam)
{
    char sem_name[RT_NAME_MAX];
    rt_thread_t ccap_thread;

    if ((psGrabberParam == RT_NULL) || psGrabberParam->running)
    {
        return RT_FALSE;
    }

    if (psGrabberParam->done_sem == RT_NULL)
    {
        rt_snprintf(sem_name, sizeof(sem_name), "%s_d", psGrabberParam->thread_name);
        psGrabberParam->done_sem = rt_sem_create(sem_name, 0, RT_IPC_FLAG_FIFO);
        if (psGrabberParam->done_sem == RT_NULL)
        {
            LOG_E("Failed to create completion semaphore for %s", psGrabberParam->thread_name);
            return RT_FALSE;
        }
    }
    else
    {
        while (rt_sem_trytake(psGrabberParam->done_sem) == RT_EOK)
        {
        }
    }

    psGrabberParam->stop_req = RT_FALSE;
    psGrabberParam->running  = RT_TRUE;

    ccap_thread = rt_thread_create(psGrabberParam->thread_name,
                                   ccap_grabber,
                                   psGrabberParam,
                                   THREAD_STACK_SIZE,
                                   THREAD_PRIORITY,
                                   THREAD_TIMESLICE);
    if (ccap_thread == RT_NULL)
    {
        psGrabberParam->running = RT_FALSE;
        (void)rt_sem_delete(psGrabberParam->done_sem);
        psGrabberParam->done_sem = RT_NULL;
        return RT_FALSE;
    }

    (void)rt_thread_startup(ccap_thread);
    return RT_TRUE;
}

static rt_err_t ccap_demo_lcd_open(const char *devname_lcd)
{
    struct rt_device_graphic_info sLcdInfo;
    rt_err_t ret;

    s_psDevLcd = rt_device_find(devname_lcd);
    if (s_psDevLcd == RT_NULL)
    {
        LOG_E("Can't find %s", devname_lcd);
        return -RT_ERROR;
    }

    rt_memset(&sLcdInfo, 0, sizeof(sLcdInfo));
    ret = rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_GET_INFO, &sLcdInfo);
    if (ret != RT_EOK)
    {
        LOG_E("Can't get LCD info %s", devname_lcd);
        s_psDevLcd = RT_NULL;
        return ret;
    }

    s_i32OrigLcdFmt = -1;
    if (rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_PAN_DISPLAY, (void *)sLcdInfo.framebuffer) == RT_EOK)
    {
        int pixfmt = RTGRAPHIC_PIXEL_FORMAT_RGB565;

        s_bDrawDirect = RT_TRUE;
        (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_GET_MODE, &s_i32OrigLcdFmt);
        (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_SET_MODE, (void *)&pixfmt);
    }
    else
    {
        s_bDrawDirect = RT_FALSE;
    }

    ret = rt_device_open(s_psDevLcd, 0);
    if (ret != RT_EOK)
    {
        LOG_E("Can't open %s", devname_lcd);
        if (s_i32OrigLcdFmt >= 0)
        {
            (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_SET_MODE, &s_i32OrigLcdFmt);
            s_i32OrigLcdFmt = -1;
        }
        s_psDevLcd = RT_NULL;
        return ret;
    }
    s_bLcdOpened = RT_TRUE;

    (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_GET_INFO, &sLcdInfo);
    LOG_I("LCD Type: %s-type", s_bDrawDirect ? "Sync" : "MPU");
    LOG_I("LCD Width: %u", (unsigned int)sLcdInfo.width);
    LOG_I("LCD Height: %u", (unsigned int)sLcdInfo.height);
    LOG_I("LCD bpp: %u", (unsigned int)sLcdInfo.bits_per_pixel);
    LOG_I("LCD pixel format: %u", (unsigned int)sLcdInfo.pixel_format);
    LOG_I("LCD frame buffer@%p", sLcdInfo.framebuffer);
    LOG_I("LCD frame buffer size: %u", (unsigned int)sLcdInfo.smem_len);

    return RT_EOK;
}

static void ccap_demo_lcd_close(void)
{
    if (s_psDevLcd != RT_NULL)
    {
        if (s_i32OrigLcdFmt >= 0)
        {
            (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_SET_MODE, &s_i32OrigLcdFmt);
            s_i32OrigLcdFmt = -1;
        }
        if (s_bLcdOpened)
        {
            rt_device_close(s_psDevLcd);
            s_bLcdOpened = RT_FALSE;
        }
        s_psDevLcd = RT_NULL;
    }
    s_bDrawDirect = RT_FALSE;
}

int ccap_demo(void)
{
    rt_base_t level;
    rt_uint32_t idx;
    rt_uint32_t started = 0U;

    level = rt_hw_interrupt_disable();
    if (s_ccap_demo_active)
    {
        rt_hw_interrupt_enable(level);
        LOG_W("nu_ccap_demo is already running; use 'nu_ccap_demo_stop' first");
        return -1;
    }
    for (idx = 0U; idx < (rt_uint32_t)evCCAP_Cnt; idx++)
    {
        if (ccap_grabber_param_array[idx].running)
        {
            rt_hw_interrupt_enable(level);
            LOG_W("nu_ccap_demo grabber is still running; use 'nu_ccap_demo_stop' first");
            return -1;
        }
    }
    s_ccap_demo_active = RT_TRUE;
    rt_hw_interrupt_enable(level);

    if (ccap_demo_lcd_open(ccap_grabber_param_array[0].devname_lcd) != RT_EOK)
    {
        level = rt_hw_interrupt_disable();
        s_ccap_demo_active = RT_FALSE;
        rt_hw_interrupt_enable(level);
        return -1;
    }

    for (idx = 0U; idx < (rt_uint32_t)evCCAP_Cnt; idx++)
    {
        if (ccap_grabber_create(&ccap_grabber_param_array[idx]))
        {
            started++;
        }
    }

    if (started == 0U)
    {
        ccap_demo_lcd_close();
        level = rt_hw_interrupt_disable();
        s_ccap_demo_active = RT_FALSE;
        rt_hw_interrupt_enable(level);
        return -1;
    }

    return 0;
}
MSH_CMD_EXPORT_ALIAS(ccap_demo, nu_ccap_demo, camera capture demo);

int ccap_demo_stop(void)
{
    rt_base_t level;
    rt_uint32_t idx;
    rt_bool_t any_running = RT_FALSE;

    for (idx = 0U; idx < (rt_uint32_t)evCCAP_Cnt; idx++)
    {
        if (ccap_grabber_param_array[idx].running)
        {
            ccap_grabber_param_array[idx].stop_req = RT_TRUE;
            any_running = RT_TRUE;
        }
    }

    if (!s_ccap_demo_active && !any_running)
    {
        LOG_I("ccap_demo is not running");
        return 0;
    }

    for (idx = 0U; idx < (rt_uint32_t)evCCAP_Cnt; idx++)
    {
        ccap_grabber_param_t param = &ccap_grabber_param_array[idx];

        if (param->done_sem != RT_NULL)
        {
            if (param->running)
            {
                (void)rt_sem_take(param->done_sem, rt_tick_from_millisecond(2000));
            }
            if (!param->running)
            {
                (void)rt_sem_delete(param->done_sem);
                param->done_sem = RT_NULL;
            }
        }
    }

    ccap_demo_lcd_close();

    level = rt_hw_interrupt_disable();
    s_ccap_demo_active = RT_FALSE;
    rt_hw_interrupt_enable(level);

    LOG_I("ccap_demo stopped");
    return 0;
}
MSH_CMD_EXPORT_ALIAS(ccap_demo_stop, nu_ccap_demo_stop, stop camera capture demo);

#endif /* defined(BSP_USING_CCAP) */

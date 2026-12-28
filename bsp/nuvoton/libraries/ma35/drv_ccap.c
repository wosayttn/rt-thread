/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_CCAP)

#include "NuMicro.h"
#include "drv_ccap.h"
#include "drv_common.h"
#include "ccap_sensor.h"
#include <rthw.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.ccap"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define NU_CCAP_DMA_ADDR(x)     ((uint32_t)VA2PA(x))


/* Types / Structures ---------------------------------------------------------*/
enum
{
    CCAP_START = -1,
#if defined(BSP_USING_CCAP0)
    CCAP0_IDX,
#endif
#if defined(BSP_USING_CCAP1)
    CCAP1_IDX,
#endif
    CCAP_CNT
};

struct nu_ccap
{
    struct rt_device device;
    char *name;
    CCAP_T *base;
    uint32_t rstidx;
    uint32_t modid_ccap;
    IRQn_Type irqn;

    ccap_config sConfig;
};
typedef struct nu_ccap *nu_ccap_t;

/* Static Function Prototypes ------------------------------------------------*/
static void nu_ccap_isr(int vector, void *param);
static rt_err_t ccap_init(rt_device_t dev);
static rt_err_t ccap_open(rt_device_t dev, rt_uint16_t oflag);
static rt_err_t ccap_close(rt_device_t dev);
static rt_err_t ccap_control(rt_device_t dev, int cmd, void *args);

/* Static Variables ----------------------------------------------------------*/
static struct rt_spinlock s_ccap_sys_lock;
static struct nu_ccap nu_ccap_arr [] =
{
#if defined(BSP_USING_CCAP0)
    {
        .name = "ccap0",
        .base = CCAP0,
        .rstidx = CCAP0_RST,
        .modid_ccap = CCAP0_MODULE,
        .irqn = CCAP0_IRQn,
    },
#endif
#if defined(BSP_USING_CCAP1)
    {
        .name = "ccap1",
        .base = CCAP1,
        .rstidx = CCAP1_RST,
        .modid_ccap = CCAP1_MODULE,
        .irqn = CCAP1_IRQn,
    },
#endif
};

#ifdef RT_USING_DEVICE_OPS
static const struct rt_device_ops ccap_ops =
{
    .init = ccap_init,
    .open = ccap_open,
    .close = ccap_close,
    .read = RT_NULL,
    .write = RT_NULL,
    .control = ccap_control,
};
#endif

/* Functions Implementation --------------------------------------------------*/
static void nu_ccap_isr(int vector, void *param)
{
    nu_ccap_t ccap = (nu_ccap_t)param;
    CCAP_T *base = ccap->base;
    uint32_t u32CapInt, u32EvtMsk;

    RT_UNUSED(vector);

    u32CapInt = base->INT;
    u32EvtMsk = 0;

    if ((u32CapInt & (CCAP_INT_VIEN_Msk | CCAP_INT_VINTF_Msk)) == (CCAP_INT_VIEN_Msk | CCAP_INT_VINTF_Msk))
    {
        base->INT |= CCAP_INT_VINTF_Msk;     /* Clear Frame end interrupt */
        u32EvtMsk |= NU_CCAP_FRAME_END;

        if (ccap->sConfig.sPipeInfo_Packet.pu8FarmAddr)
        {
            rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE,
                                 (void *)ccap->sConfig.sPipeInfo_Packet.pu8FarmAddr,
                                 (int)(ccap->sConfig.u32Stride_Packet * ccap->sConfig.sPipeInfo_Packet.u32Height));
        }

        if (ccap->sConfig.sPipeInfo_Planar.pu8FarmAddr)
        {
            rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE,
                                 (void *)ccap->sConfig.sPipeInfo_Planar.pu8FarmAddr,
                                 (int)(ccap->sConfig.u32Stride_Planar * ccap->sConfig.sPipeInfo_Planar.u32Height));
        }
    }

    if ((u32CapInt & (CCAP_INT_ADDRMIEN_Msk | CCAP_INT_ADDRMINTF_Msk)) == (CCAP_INT_ADDRMIEN_Msk | CCAP_INT_ADDRMINTF_Msk))
    {
        base->INT |= CCAP_INT_ADDRMINTF_Msk; /* Clear Address match interrupt */
        u32EvtMsk |= NU_CCAP_ADDRESS_MATCH;
    }

    if ((u32CapInt & (CCAP_INT_MEIEN_Msk | CCAP_INT_MEINTF_Msk)) == (CCAP_INT_MEIEN_Msk | CCAP_INT_MEINTF_Msk))
    {
        base->INT |= CCAP_INT_MEINTF_Msk;    /* Clear Memory error interrupt */
        u32EvtMsk |= NU_CCAP_MEMORY_ERROR;
    }

    /* Invoke callback */
    if (ccap->device.rx_indicate != RT_NULL)
        ccap->device.rx_indicate(&ccap->device, 1);

    if (ccap->sConfig.pfnEvHndler && u32EvtMsk)
        ccap->sConfig.pfnEvHndler(ccap->sConfig.pvData, u32EvtMsk);


    base->CTL = base->CTL | CCAP_CTL_UPDATE;
}

/* common device interface */
static rt_err_t ccap_init(rt_device_t dev)
{
    RT_UNUSED(dev);
    return RT_EOK;
}

static void ccap_sensor_setfreq(nu_ccap_t psNuCcap, uint32_t u32SensorFreq)
{
    rt_base_t level;

    if (u32SensorFreq > 0)
    {
        int32_t i32Div;

        /* Specified sensor clock */
        i32Div = CLK_GetPLLClockFreq(SYSPLL) / u32SensorFreq;

        if (i32Div == 0)
            i32Div = 1;

        level = rt_spin_lock_irqsave(&s_ccap_sys_lock);
        CLK_EnableModuleClock(psNuCcap->modid_ccap);
        if (psNuCcap->base == CCAP0)
            CLK_SetModuleClock(psNuCcap->modid_ccap, CLK_CLKSEL0_CCAP0SEL_SYSPLL, CLK_CLKDIV1_CCAP0(i32Div));
        else if (psNuCcap->base == CCAP1)
            CLK_SetModuleClock(psNuCcap->modid_ccap, CLK_CLKSEL0_CCAP1SEL_SYSPLL, CLK_CLKDIV1_CCAP1(i32Div));
        else
        {
            rt_spin_unlock_irqrestore(&s_ccap_sys_lock, level);
            return;
        }
        rt_spin_unlock_irqrestore(&s_ccap_sys_lock, level);

        LOG_I("CCAP Engine clock:%d", CLK_GetPLLClockFreq(SYSPLL));
        LOG_I("CCAP Sensor preferred clock %d, divider:%d", u32SensorFreq, i32Div);
        LOG_I("CCAP Sensor actully clock:%d", CLK_GetPLLClockFreq(SYSPLL) / i32Div);
    }
    else
    {
        level = rt_spin_lock_irqsave(&s_ccap_sys_lock);
        CLK_DisableModuleClock(psNuCcap->modid_ccap);
        rt_spin_unlock_irqrestore(&s_ccap_sys_lock, level);
    }
}

static rt_err_t ccap_pipe_configure(nu_ccap_t psNuCcap, ccap_view_info_t psViewInfo)
{
    sensor_mode_info_t psSensorModeInfo = (sensor_mode_info_t)psViewInfo;
    ccap_config_t psCcapConf = &psNuCcap->sConfig;
    uint32_t u32PipeEnabling = 0;
    struct rt_device_rect_info *psRectCropping = &psCcapConf->sRectCropping;

    /* Set Cropping Window Vertical/Horizontal Starting Address and Cropping Window Size */
    CCAP_SetCroppingWindow(psNuCcap->base, psRectCropping->y, psRectCropping->x, psRectCropping->height, psRectCropping->width);

    if (psCcapConf->sPipeInfo_Packet.pu8FarmAddr)
    {
        uint32_t u32WM, u32WN, u32HM, u32HN;
        uint32_t u32PA = NU_CCAP_DMA_ADDR(psCcapConf->sPipeInfo_Packet.pu8FarmAddr);

        /* Set System Memory Packet Base Address Register */
        CCAP_SetPacketBuf(psNuCcap->base, u32PA);

        u32WM = u32WN = u32HM = u32HN = 0;
        /* Set Packet Scaling Vertical/Horizontal Factor Register */
        if (psCcapConf->sPipeInfo_Packet.u32Height < psRectCropping->height)
        {
            u32HN = psCcapConf->sPipeInfo_Packet.u32Height;
            u32HM = psRectCropping->height;
        }

        if (psCcapConf->sPipeInfo_Packet.u32Width < psRectCropping->width)
        {
            u32WN = psCcapConf->sPipeInfo_Packet.u32Width;
            u32WM = psRectCropping->width;
        }

        CCAP_SetPacketScaling(psNuCcap->base,
                              u32HN,
                              u32HM,
                              u32WN,
                              u32WM);

        /* Set Packet Frame Output Pixel Stride Width */
        CCAP_SetPacketStride(psNuCcap->base, psCcapConf->u32Stride_Packet);

        u32PipeEnabling |= CCAP_CTL_PKTEN;
    }

    if (psCcapConf->sPipeInfo_Planar.pu8FarmAddr)
    {
        uint32_t u32Offset = 0;
        uint32_t u32WM, u32WN, u32HM, u32HN;
        uint32_t u32Div = 0;
        uint32_t u32PA = NU_CCAP_DMA_ADDR(psCcapConf->sPipeInfo_Planar.pu8FarmAddr);

        if (psCcapConf->sPipeInfo_Planar.u32PixFmt  == CCAP_PAR_PLNFMT_YUV422)
        {
            /* U/V farm size equals Y/2 farm size */
            u32Div = 2;
        }
        else if (psCcapConf->sPipeInfo_Planar.u32PixFmt  == CCAP_PAR_PLNFMT_YUV420)
        {
            /* U/V farm size equals Y/4 farm size */
            u32Div = 4;
        }
        else
        {
            goto fail_ccap_pipe_configure;
        }

        /* Set System Memory Planar Y Base Address Register */
        CCAP_SetPlanarYBuf(psNuCcap->base, u32PA + u32Offset);

        u32Offset = psCcapConf->sPipeInfo_Planar.u32Height * psCcapConf->sPipeInfo_Planar.u32Width;

        /* Set System Memory Planar U Base Address Register */
        CCAP_SetPlanarUBuf(psNuCcap->base, u32PA + u32Offset);

        u32Offset += ((psCcapConf->sPipeInfo_Planar.u32Height * psCcapConf->sPipeInfo_Planar.u32Width) / u32Div);

        /* Set System Memory Planar V Base Address Register */
        CCAP_SetPlanarVBuf(psNuCcap->base, u32PA + u32Offset);

        u32WM = u32WN = u32HM = u32HN = 0;
        /* Set Planar Scaling Vertical/Horizontal Factor Register */
        if (psCcapConf->sPipeInfo_Planar.u32Height < psRectCropping->height)
        {
            u32HN = psCcapConf->sPipeInfo_Planar.u32Height;
            u32HM = psRectCropping->height;
        }

        if (psCcapConf->sPipeInfo_Planar.u32Width < psRectCropping->width)
        {
            u32WN = psCcapConf->sPipeInfo_Planar.u32Width;
            u32WM = psRectCropping->width;
        }

        /* Set Planar Scaling Vertical/Horizontal Factor Register */
        CCAP_SetPlanarScaling(psNuCcap->base,
                              u32HN,
                              u32HM,
                              u32WN,
                              u32WM);

        /* Set Planar Frame Output Pixel Stride Width */
        CCAP_SetPlanarStride(psNuCcap->base, psCcapConf->u32Stride_Planar);

        u32PipeEnabling |= CCAP_CTL_PLNEN;
    }

    /* Set Vsync polarity, Hsync polarity, pixel clock polarity, Sensor Format and Order */
    CCAP_Open(psNuCcap->base,
              psSensorModeInfo->u32Polarity |
              psViewInfo->u32PixFmt |
              psCcapConf->sPipeInfo_Packet.u32PixFmt |
              psCcapConf->sPipeInfo_Planar.u32PixFmt,
              u32PipeEnabling);

    return RT_EOK;

fail_ccap_pipe_configure:

    return -RT_ERROR;
}

static rt_err_t ccap_open(rt_device_t dev, rt_uint16_t oflag)
{
    nu_ccap_t psNuCcap = (nu_ccap_t)dev;
    rt_base_t level;

    RT_UNUSED(oflag);

    /* Enable clock */
    ccap_sensor_setfreq(psNuCcap, 24000000);

    /* Reset IP */
    level = rt_spin_lock_irqsave(&s_ccap_sys_lock);
    SYS_ResetModule(psNuCcap->rstidx);
    rt_spin_unlock_irqrestore(&s_ccap_sys_lock, level);

    /* Unmask External CCAP Interrupt */
    rt_hw_interrupt_umask(psNuCcap->irqn);

    return RT_EOK;
}

static rt_err_t ccap_close(rt_device_t dev)
{
    nu_ccap_t psNuCcap = (nu_ccap_t)dev;

    /* Stop capture engine */
    CCAP_Stop(psNuCcap->base, FALSE);

    /* Disable CCAP Interrupt */
    CCAP_DisableInt(psNuCcap->base, CCAP_INT_VIEN_Msk);

    /* Mask External CCAP Interrupt */
    rt_hw_interrupt_mask(psNuCcap->irqn);

    /* Disable clock */
    ccap_sensor_setfreq(psNuCcap, 0);

    return RT_EOK;
}

static rt_err_t ccap_control(rt_device_t dev, int cmd, void *args)
{
    nu_ccap_t psNuCcap = (nu_ccap_t)dev;
    rt_err_t ret = -RT_ERROR;

    if (psNuCcap == RT_NULL)
        goto exit_ccap_control;

    switch (cmd)
    {
    case CCAP_CMD_CONFIG:
    {
        ccap_config *psCcapConf = (ccap_config *)args;
        if (args == RT_NULL)
            goto exit_ccap_control;

        rt_memcpy(&psNuCcap->sConfig, psCcapConf, sizeof(ccap_config));
    }
    break;

    case CCAP_CMD_START_CAPTURE:

        /* Enable CCAP Interrupt */
        CCAP_EnableInt(psNuCcap->base, CCAP_INT_VIEN_Msk);

        /* Start capture engine */
        CCAP_Start(psNuCcap->base);

        break;

    case CCAP_CMD_STOP_CAPTURE:

        /* Disable CCAP Interrupt */
        CCAP_DisableInt(psNuCcap->base, CCAP_INT_VIEN_Msk);

        /* Stop capture engine */
        CCAP_Stop(psNuCcap->base, FALSE);

        break;

    case CCAP_CMD_SET_SENCLK:
    {
        rt_uint32_t u32SenClk;

        RT_ASSERT(args);

        u32SenClk = *((rt_uint32_t *)args);
        if (u32SenClk > 0)
            ccap_sensor_setfreq(psNuCcap, u32SenClk);
    }
    break;

    case CCAP_CMD_SET_PIPES:
    {
        ccap_view_info_t psViewInfo;

        RT_ASSERT(args);
        psViewInfo = (ccap_view_info_t)args;

        return ccap_pipe_configure(psNuCcap, psViewInfo);
    }

    case CCAP_CMD_SET_OPMODE:
    {
        RT_ASSERT(args);
        int i32IsOneSutterMode = *((int *)args);

        /* Set shutter or continuous mode */
        CCAP_SET_CTL(psNuCcap->base, (i32IsOneSutterMode > 0) ? CCAP_CTL_SHUTTER_Msk : 0);
    }
    break;

    case CCAP_CMD_SET_BASEADDR:
    {
        ccap_config_t psCcapConf;
        uint32_t u32BufPtr;

        RT_ASSERT(args);
        psCcapConf = (ccap_config_t)args;

        u32BufPtr = NU_CCAP_DMA_ADDR(psCcapConf->sPipeInfo_Packet.pu8FarmAddr);

        /* Set System Memory Packet Base Address Register */
        if (u32BufPtr != 0)
        {
            CCAP_SetPacketBuf(psNuCcap->base, u32BufPtr);
        }
        else
        {
            CCAP_CLR_CTL(psNuCcap->base, CCAP_CTL_PKTEN_Msk);
        }

        u32BufPtr = NU_CCAP_DMA_ADDR(psCcapConf->sPipeInfo_Planar.pu8FarmAddr);

        if (u32BufPtr != 0)
        {
            uint32_t u32Div = 0, u32Offset = 0;

            if (psCcapConf->sPipeInfo_Planar.u32PixFmt  == CCAP_PAR_PLNFMT_YUV422)
            {
                /* U/V farm size equals Y/2 farm size */
                u32Div = 2;
            }
            else if (psCcapConf->sPipeInfo_Planar.u32PixFmt  == CCAP_PAR_PLNFMT_YUV420)
            {
                /* U/V farm size equals Y/4 farm size */
                u32Div = 4;
            }
            else
            {
                RT_ASSERT(0);
            }

            /* Set System Memory Planar Y Base Address Register */
            CCAP_SetPlanarYBuf(psNuCcap->base, u32BufPtr + u32Offset);
            u32Offset = psCcapConf->sPipeInfo_Planar.u32Height * psCcapConf->sPipeInfo_Planar.u32Width;
            /* Set System Memory Planar U Base Address Register */
            CCAP_SetPlanarUBuf(psNuCcap->base, u32BufPtr + u32Offset);
            u32Offset += ((psCcapConf->sPipeInfo_Planar.u32Height * psCcapConf->sPipeInfo_Planar.u32Width) / u32Div);
            /* Set System Memory Planar V Base Address Register */
            CCAP_SetPlanarVBuf(psNuCcap->base, u32BufPtr + u32Offset);
        }
        else
        {
            CCAP_CLR_CTL(psNuCcap->base, CCAP_CTL_PLNEN_Msk);
        }

    }
    break;

    case CCAP_CMD_BINARIZATION_FLUSH:
    {
        ccap_bin_config_t psBinConf;
        ccap_view_info_t psSrcView, psDstView;

        RT_ASSERT(args);

        psBinConf = (ccap_bin_config_t)args;
        psSrcView = &psBinConf->sPipeInfo_Src;
        psDstView = &psBinConf->sPipeInfo_Dst;

        if (psSrcView->pu8FarmAddr && psDstView->pu8FarmAddr)
        {
            int x, y, w, h, dst_byte;
            uint8_t u8Thd = (uint8_t)(psBinConf->u32Threshold & 0xFFU);
            uint16_t *pu16BVFarmAddr; /* Binarization view frame address */
            uint8_t  *pu8BVFarmAddr;  /* Binarization view frame address */
            uint8_t  *pu8YFarmAddr;
            rt_bool_t bDstCached = RT_TRUE;

            w = (int)psSrcView->u32Width;
            h = (int)psSrcView->u32Height;
            pu8YFarmAddr   = (uint8_t *)psSrcView->pu8FarmAddr;
            pu16BVFarmAddr = (uint16_t *)psDstView->pu8FarmAddr;
            pu8BVFarmAddr  = (uint8_t *)psDstView->pu8FarmAddr;

            dst_byte = (psDstView->u32PixFmt == CCAP_PAR_OUTFMT_ONLY_Y) ? 1 : 2;

#if defined(UNCACHEABLE) && (UNCACHEABLE != 0UL)
            if (((rt_ubase_t)psDstView->pu8FarmAddr & (rt_ubase_t)UNCACHEABLE) != 0U)
            {
                bDstCached = RT_FALSE;
            }
#endif

            rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, pu8YFarmAddr, w * h);

            if (dst_byte == 2)
            {
                for (y = 0; y < h; y++)
                {
                    const uint8_t *pu8Row = &pu8YFarmAddr[y * w];
                    uint16_t *pu16Dst = pu16BVFarmAddr;

                    if ((((uintptr_t)pu16Dst & 0x7U) == 0U) && ((w & 0x3) == 0))
                    {
                        uint64_t *pu64Dst = (uint64_t *)pu16Dst;
                        for (x = 0; x < w; x += 4)
                        {
                            uint64_t u64Pack = 0ULL;
                            if (pu8Row[x + 0] > u8Thd) u64Pack |= 0x000000000000FFFFULL;
                            if (pu8Row[x + 1] > u8Thd) u64Pack |= 0x00000000FFFF0000ULL;
                            if (pu8Row[x + 2] > u8Thd) u64Pack |= 0x0000FFFF00000000ULL;
                            if (pu8Row[x + 3] > u8Thd) u64Pack |= 0xFFFF000000000000ULL;
                            pu64Dst[x >> 2] = u64Pack;
                        }
                    }
                    else
                    {
                        for (x = 0; x < w; x++)
                        {
                            pu16Dst[x] = (pu8Row[x] > u8Thd) ? 0xFFFFU : 0x0000U;
                        }
                    }

                    if (bDstCached)
                    {
                        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, pu16Dst, w * 2);
                    }
                    pu16BVFarmAddr += psBinConf->u32Stride_Dst;
                }
            }
            else
            {
                for (y = 0; y < h; y++)
                {
                    const uint8_t *pu8Row = &pu8YFarmAddr[y * w];
                    uint8_t *pu8Dst = pu8BVFarmAddr;

                    for (x = 0; x < w; x++)
                    {
                        pu8Dst[x] = (pu8Row[x] > u8Thd) ? 0xFFU : 0x00U;
                    }
                    if (bDstCached)
                    {
                        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, pu8Dst, w);
                    }
                    pu8BVFarmAddr += psBinConf->u32Stride_Dst;
                }
            }
        }
    }
    break;

    case CCAP_CMD_SET_FRAMERATE_NM:
    {
        uint32_t u32N = (uint32_t)(((rt_ubase_t)args >> 16) & 0x3FU);
        uint32_t u32M = (uint32_t)(((rt_ubase_t)args >> 0) & 0x3FU);

        CCAP_SET_FR(psNuCcap->base, u32N, u32M);
    }
    break;

    default:
        return -RT_ENOSYS;
    }

    ret = RT_EOK;

exit_ccap_control:

    return ret;
}

static rt_err_t ccap_register(struct rt_device *device, const char *name, void *user_data)
{
    RT_ASSERT(device);

    device->type        = RT_Device_Class_Miscellaneous;
    device->rx_indicate = RT_NULL;
    device->tx_complete = RT_NULL;

#ifdef RT_USING_DEVICE_OPS
    device->ops         = &ccap_ops;
#else
    device->init        = ccap_init;
    device->open        = ccap_open;
    device->close       = ccap_close;
    device->read        = RT_NULL;
    device->write       = RT_NULL;
    device->control     = ccap_control;
#endif
    device->user_data   = user_data;

    return rt_device_register(device, name, RT_DEVICE_FLAG_RDONLY | RT_DEVICE_FLAG_STANDALONE);
}

/**
 * Hardware CCAP Initialization
 */
int rt_hw_ccap_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;

    rt_spin_lock_init(&s_ccap_sys_lock);

    for (i = (CCAP_START + 1); i < CCAP_CNT; i++)
    {
        rt_memset(&nu_ccap_arr[i].sConfig, 0, sizeof(ccap_config));

        rt_hw_interrupt_install(nu_ccap_arr[i].irqn, nu_ccap_isr, &nu_ccap_arr[i], nu_ccap_arr[i].name);

        ret = ccap_register(&nu_ccap_arr[i].device, nu_ccap_arr[i].name, NULL);
        RT_ASSERT(ret == RT_EOK);
    }

    return ret;
}
INIT_DEVICE_EXPORT(rt_hw_ccap_init);

#endif

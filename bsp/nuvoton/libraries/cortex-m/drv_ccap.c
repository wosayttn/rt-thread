/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(BSP_USING_CCAP)

#include "drv_sys.h"
#include "drv_ccap.h"
#include <rthw.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.ccap"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#if defined(CCAP_INTEN_VIEN_Msk)
#define NU_CCAP_VIEN_MSK        CCAP_INTEN_VIEN_Msk
#else
#define NU_CCAP_VIEN_MSK        CCAP_INT_VIEN_Msk
#endif

/* Types / Structures ---------------------------------------------------------*/
enum
{
    CCAP_START = -1,
#if defined(BSP_USING_CCAP0)
    CCAP0_IDX,
#endif
    CCAP_CNT
};

struct nu_ccap
{
    struct rt_device device;
    const struct nu_module m_module;
    uint64_t modid_sensor;

    ccap_config sConfig;
};
typedef struct nu_ccap *nu_ccap_t;

/* Static Function Prototypes ------------------------------------------------*/
static void nu_ccap_isr(nu_ccap_t ccap);

/* Static Variables ----------------------------------------------------------*/
static struct nu_ccap nu_ccap_arr[] =
{
#if defined(BSP_USING_CCAP0)
    {
        .m_module = {
            .name = "ccap0",
            .base = CCAP,
#if defined(SYS_CCAP0RST)
            .RstId = SYS_CCAP0RST,
#else
            .RstId = CCAP_RST,
#endif
#if defined(CCAP0_MODULE)
            .ModId = CCAP0_MODULE,
#else
            .ModId = CCAP_MODULE,
#endif
            .eIRQn = CCAP_IRQn,
        },
#if defined(SEN_MODULE)
        .modid_sensor = SEN_MODULE,
#else
        .modid_sensor = CCAP0_MODULE,
#endif
    },
#endif
};

/* Functions Implementation --------------------------------------------------*/
static void nu_ccap_isr(nu_ccap_t ccap)
{
    CCAP_T *base = (CCAP_T *)ccap->m_module.base;
    uint32_t u32EvtMsk = 0;

#if defined(CCAP_INTEN_VIEN_Msk)
    uint32_t u32CapIntEn = base->INTEN;
    uint32_t u32CapIntSts = base->INTSTS;

    if ((u32CapIntEn & CCAP_INTEN_VIEN_Msk) && (u32CapIntSts & CCAP_INTSTS_VINTF_Msk))
    {
        CCAP_CLR_INT_FLAG(base, CCAP_INTSTS_VINTF_Msk);     /* Clear Frame end interrupt */
        u32EvtMsk |= NU_CCAP_FRAME_END;
    }

    if ((u32CapIntEn & CCAP_INTEN_ADDRMIEN_Msk) && (u32CapIntSts & CCAP_INTSTS_ADDRMINTF_Msk))
    {
        CCAP_CLR_INT_FLAG(base, CCAP_INTSTS_ADDRMINTF_Msk); /* Clear Address match interrupt */
        u32EvtMsk |= NU_CCAP_ADDRESS_MATCH;
    }

    if ((u32CapIntEn & CCAP_INTEN_MEIEN_Msk) && (u32CapIntSts & CCAP_INTSTS_MEINTF_Msk))
    {
        CCAP_CLR_INT_FLAG(base, CCAP_INTSTS_MEINTF_Msk);    /* Clear Memory error interrupt */
        u32EvtMsk |= NU_CCAP_MEMORY_ERROR;
    }
#else
    uint32_t u32CapInt = base->INT;

    if ((u32CapInt & (CCAP_INT_VIEN_Msk | CCAP_INT_VINTF_Msk)) == (CCAP_INT_VIEN_Msk | CCAP_INT_VINTF_Msk))
    {
        base->INT |= CCAP_INT_VINTF_Msk;     /* Clear Frame end interrupt */
        u32EvtMsk |= NU_CCAP_FRAME_END;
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
#endif

#if defined(RT_USING_CACHE)
    if (u32EvtMsk & NU_CCAP_FRAME_END)
    {
        if (ccap->sConfig.sPipeInfo_Packet.pu8FarmAddr)
        {
            rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE,
                                 (void *)ccap->sConfig.sPipeInfo_Packet.pu8FarmAddr,
                                 (ccap->sConfig.u32Stride_Packet * ccap->sConfig.sPipeInfo_Packet.u32Height));
        }

        if (ccap->sConfig.sPipeInfo_Planar.pu8FarmAddr)
        {
            rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE,
                                 (void *)ccap->sConfig.sPipeInfo_Planar.pu8FarmAddr,
                                 (ccap->sConfig.u32Stride_Planar * ccap->sConfig.sPipeInfo_Planar.u32Height));
        }
    }
#endif

    /* Invoke callback */
    if (ccap->device.rx_indicate != RT_NULL)
        ccap->device.rx_indicate(&ccap->device, 1);

    if (ccap->sConfig.pfnEvHndler && u32EvtMsk)
        ccap->sConfig.pfnEvHndler(ccap->sConfig.pvData, u32EvtMsk);

    base->CTL = base->CTL | CCAP_CTL_UPDATE;
}

#if defined(BSP_USING_CCAP0)
/* CCAP interrupt entry */
void CCAP_IRQHandler(void)
{
    /* enter interrupt */
    rt_interrupt_enter();
    nu_ccap_isr(&nu_ccap_arr[CCAP0_IDX]);
    /* leave interrupt */
    rt_interrupt_leave();
}
#endif

/* common device interface */
static rt_err_t ccap_init(rt_device_t dev)
{
    return RT_EOK;
}

static void ccap_sensor_setfreq(nu_ccap_t psNuCcap, uint32_t u32SensorFreq)
{
    if (u32SensorFreq > 0)
    {
#if defined(SOC_SERIES_M5531)
        uint32_t u32SrcFreq = CLK_GetHCLK2Freq();
        int32_t i32Div = (u32SrcFreq / u32SensorFreq);
        if (i32Div < 1)
        {
            i32Div = 1;
        }

        CLK_EnableModuleClock(psNuCcap->m_module.ModId);
        CLK_SetModuleClock(psNuCcap->m_module.ModId, CLK_CCAPSEL_CCAP0SEL_HCLK2, 0);
        CLK->VSENSEDIV = (CLK->VSENSEDIV & ~CLK_VSENSEDIV_VSENSEDIV_Msk) | CLK_VSENSEDIV_VSENSEDIV(i32Div);

        LOG_I("CCAP Engine clock:%d", u32SrcFreq);
        LOG_I("CCAP Sensor preferred clock %d, divider:%d", u32SensorFreq, i32Div);
        LOG_I("CCAP Sensor actual clock:%d", u32SrcFreq / i32Div);
#else
        /* Specified sensor clock */
        int32_t i32Div = (CLK_GetHCLKFreq() / u32SensorFreq);

        CLK_EnableModuleClock(psNuCcap->m_module.ModId);
        CLK_EnableModuleClock(psNuCcap->modid_sensor);

        LOG_I("CLKSEL0:%08X CLKDIV3:%08X BEFORE", CLK->CLKSEL0, CLK->CLKDIV3);
        CLK_SetModuleClock(psNuCcap->modid_sensor, CLK_CLKSEL0_CCAPSEL_HCLK, CLK_CLKDIV3_VSENSE(i32Div));
        LOG_I("CLKSEL0:%08X CLKDIV3:%08X AFTER", CLK->CLKSEL0, CLK->CLKDIV3);

        LOG_I("CCAP Engine clock:%d", CLK_GetHCLKFreq());
        LOG_I("CCAP Sensor preferred clock %d, divider:%d", u32SensorFreq, i32Div);
        LOG_I("CCAP Sensor actual clock:%d", CLK_GetHCLKFreq() / i32Div);
#endif
    }
    else
    {
        CLK_DisableModuleClock(psNuCcap->m_module.ModId);
#if defined(SEN_MODULE)
        CLK_DisableModuleClock(psNuCcap->modid_sensor);
#endif
    }
}

static rt_err_t ccap_pipe_configure(nu_ccap_t psNuCcap, ccap_view_info_t psViewInfo)
{
    sensor_mode_info_t psSensorModeInfo = (sensor_mode_info_t)psViewInfo;
    ccap_config_t psCcapConf = &psNuCcap->sConfig;
    uint32_t u32PipeEnabling = 0;
    struct rt_device_rect_info *psRectCropping = &psCcapConf->sRectCropping;

    /* Set Cropping Window Vertical/Horizontal Starting Address and Cropping Window Size */
    CCAP_SetCroppingWindow((CCAP_T *)psNuCcap->m_module.base, psRectCropping->y, psRectCropping->x, psRectCropping->height, psRectCropping->width);

#if defined(CCAP_CTL_PKTEN)
    if (psCcapConf->sPipeInfo_Packet.pu8FarmAddr)
    {
        uint32_t u32WM, u32WN, u32HM, u32HN;

        /* Set System Memory Packet Base Address Register */
        CCAP_SetPacketBuf((CCAP_T *)psNuCcap->m_module.base, (uint32_t)psCcapConf->sPipeInfo_Packet.pu8FarmAddr);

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

        CCAP_SetPacketScaling((CCAP_T *)psNuCcap->m_module.base,
                              u32HN,
                              u32HM,
                              u32WN,
                              u32WM);

        /* Set Packet Frame Output Pixel Stride Width */
        CCAP_SetPacketStride((CCAP_T *)psNuCcap->m_module.base, psCcapConf->u32Stride_Packet);

        u32PipeEnabling |= CCAP_CTL_PKTEN;
    }
#endif

#if defined(CCAP_CTL_PLNEN)
    if (psCcapConf->sPipeInfo_Planar.pu8FarmAddr)
    {
        uint32_t u32Offset = 0;
        uint32_t u32WM, u32WN, u32HM, u32HN;
        uint32_t u32Div = 0;

        if (psCcapConf->sPipeInfo_Planar.u32PixFmt == CCAP_PAR_PLNFMT_YUV422)
        {
            /* U/V farm size equals Y/2 farm size */
            u32Div = 2;
        }
        else if (psCcapConf->sPipeInfo_Planar.u32PixFmt == CCAP_PAR_PLNFMT_YUV420)
        {
            /* U/V farm size equals Y/4 farm size */
            u32Div = 4;
        }
        else
        {
            goto fail_ccap_pipe_configure;
        }

        /* Set System Memory Planar Y Base Address Register */
        CCAP_SetPlanarYBuf((CCAP_T *)psNuCcap->m_module.base, (uint32_t)psCcapConf->sPipeInfo_Planar.pu8FarmAddr + u32Offset);

        u32Offset = psCcapConf->sPipeInfo_Planar.u32Height * psCcapConf->sPipeInfo_Planar.u32Width;

        /* Set System Memory Planar U Base Address Register */
        CCAP_SetPlanarUBuf((CCAP_T *)psNuCcap->m_module.base, (uint32_t)psCcapConf->sPipeInfo_Planar.pu8FarmAddr + u32Offset);

        u32Offset += ((psCcapConf->sPipeInfo_Planar.u32Height * psCcapConf->sPipeInfo_Planar.u32Width) / u32Div);

        /* Set System Memory Planar V Base Address Register */
        CCAP_SetPlanarVBuf((CCAP_T *)psNuCcap->m_module.base, (uint32_t)psCcapConf->sPipeInfo_Planar.pu8FarmAddr + u32Offset);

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
        CCAP_SetPlanarScaling((CCAP_T *)psNuCcap->m_module.base,
                              u32HN,
                              u32HM,
                              u32WN,
                              u32WM);

        /* Set Planar Frame Output Pixel Stride Width */
        CCAP_SetPlanarStride((CCAP_T *)psNuCcap->m_module.base, psCcapConf->u32Stride_Planar);

        u32PipeEnabling |= CCAP_CTL_PLNEN;
    }
#endif

    /* Set Vsync polarity, Hsync polarity, pixel clock polarity, Sensor Format and Order */
#if defined(CCAP_PKT_DISABLED) && defined(CCAP_PLN_DISABLED)
    CCAP_OpenPipes((CCAP_T *)psNuCcap->m_module.base,
                   psSensorModeInfo->u32Polarity,
                   psViewInfo->u32PixFmt,
                   (u32PipeEnabling & CCAP_CTL_PKTEN) ? psCcapConf->sPipeInfo_Packet.u32PixFmt : CCAP_PKT_DISABLED,
                   (u32PipeEnabling & CCAP_CTL_PLNEN) ? psCcapConf->sPipeInfo_Planar.u32PixFmt : CCAP_PLN_DISABLED);
    CCAP_EnablePipes((CCAP_T *)psNuCcap->m_module.base, u32PipeEnabling);
#else
    CCAP_Open((CCAP_T *)psNuCcap->m_module.base,
              psSensorModeInfo->u32Polarity |
              psViewInfo->u32PixFmt |
              psCcapConf->sPipeInfo_Packet.u32PixFmt |
              psCcapConf->sPipeInfo_Planar.u32PixFmt,
              u32PipeEnabling);
#endif

    return RT_EOK;

#if defined(CCAP_CTL_PLNEN)
fail_ccap_pipe_configure:
    return -RT_ERROR;
#endif
}

static rt_err_t ccap_open(rt_device_t dev, rt_uint16_t oflag)
{
    nu_ccap_t psNuCcap = (nu_ccap_t)dev;

    /* Enable clock */
    ccap_sensor_setfreq(psNuCcap, 24000000);

    /* Reset IP */
    SYS_ResetModule(psNuCcap->m_module.RstId);

    /* Unmask External CCAP Interrupt */
    NVIC_EnableIRQ(psNuCcap->m_module.eIRQn);

    return RT_EOK;
}

static rt_err_t ccap_close(rt_device_t dev)
{
    nu_ccap_t psNuCcap = (nu_ccap_t)dev;

    /* Stop capture engine */
    CCAP_Stop((CCAP_T *)psNuCcap->m_module.base, FALSE);

    /* Disable CCAP Interrupt */
    CCAP_DisableInt((CCAP_T *)psNuCcap->m_module.base, NU_CCAP_VIEN_MSK);

    /* Mask External CCAP Interrupt */
    NVIC_DisableIRQ(psNuCcap->m_module.eIRQn);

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
        CCAP_EnableInt((CCAP_T *)psNuCcap->m_module.base, NU_CCAP_VIEN_MSK);

        /* Start capture engine */
        CCAP_Start((CCAP_T *)psNuCcap->m_module.base);

        break;

    case CCAP_CMD_STOP_CAPTURE:

        /* Disable CCAP Interrupt */
        CCAP_DisableInt((CCAP_T *)psNuCcap->m_module.base, NU_CCAP_VIEN_MSK);

        /* Stop capture engine */
        CCAP_Stop((CCAP_T *)psNuCcap->m_module.base, FALSE);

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

        ret = ccap_pipe_configure(psNuCcap, psViewInfo);
        goto exit_ccap_control;
    }

    case CCAP_CMD_SET_OPMODE:
    {
        RT_ASSERT(args);
        int i32IsOneSutterMode = *((int *)args);

        /* Set shutter or continuous mode */
        CCAP_SET_CTL((CCAP_T *)psNuCcap->m_module.base, (i32IsOneSutterMode > 0) ? CCAP_CTL_SHUTTER_Msk : 0);
    }
    break;

    case CCAP_CMD_SET_BASEADDR:
    {
        ccap_config_t psCcapConf;

        RT_ASSERT(args);
        psCcapConf = (ccap_config_t)args;

#if defined(CCAP_CTL_PKTEN)
        if ((uint32_t)psCcapConf->sPipeInfo_Packet.pu8FarmAddr != 0)
        {
            /* Set System Memory Packet Base Address Register */
            CCAP_SetPacketBuf((CCAP_T *)psNuCcap->m_module.base, (uint32_t)psCcapConf->sPipeInfo_Packet.pu8FarmAddr);
        }
        else
        {
            CCAP_CLR_CTL((CCAP_T *)psNuCcap->m_module.base, CCAP_CTL_PKTEN_Msk);
        }
#endif

#if defined(CCAP_CTL_PLNEN)
        if ((uint32_t)psCcapConf->sPipeInfo_Planar.pu8FarmAddr != 0)
        {
            uint32_t u32Div = 2;
            uint32_t u32Offset = 0;

            if (psCcapConf->sPipeInfo_Planar.u32PixFmt == CCAP_PAR_PLNFMT_YUV422)
            {
                u32Div = 2;
            }
            else if (psCcapConf->sPipeInfo_Planar.u32PixFmt == CCAP_PAR_PLNFMT_YUV420)
            {
                u32Div = 4;
            }
            else
            {
                RT_ASSERT(0);
            }

            /* Set System Memory Planar Y Base Address Register */
            CCAP_SetPlanarYBuf((CCAP_T *)psNuCcap->m_module.base, (uint32_t)psCcapConf->sPipeInfo_Planar.pu8FarmAddr + u32Offset);
            u32Offset = psCcapConf->sPipeInfo_Planar.u32Height * psCcapConf->sPipeInfo_Planar.u32Width;

            /* Set System Memory Planar U Base Address Register */
            CCAP_SetPlanarUBuf((CCAP_T *)psNuCcap->m_module.base, (uint32_t)psCcapConf->sPipeInfo_Planar.pu8FarmAddr + u32Offset);
            u32Offset += ((psCcapConf->sPipeInfo_Planar.u32Height * psCcapConf->sPipeInfo_Planar.u32Width) / u32Div);

            /* Set System Memory Planar V Base Address Register */
            CCAP_SetPlanarVBuf((CCAP_T *)psNuCcap->m_module.base, (uint32_t)psCcapConf->sPipeInfo_Planar.pu8FarmAddr + u32Offset);
        }
        else
        {
            CCAP_CLR_CTL((CCAP_T *)psNuCcap->m_module.base, CCAP_CTL_PLNEN_Msk);
        }
#endif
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
            int x, y, w, h;
            uint16_t *pu16BVFarmAddr;
            uint8_t  *pu8YFarmAddr;

            w = (int)psSrcView->u32Width;
            h = (int)psSrcView->u32Height;
            pu8YFarmAddr   = (uint8_t *)psSrcView->pu8FarmAddr;
            pu16BVFarmAddr = (uint16_t *)psDstView->pu8FarmAddr;

            for (y = 0; y < h; y++)
            {
                for (x = 0; x < w; x++)
                {
                    pu16BVFarmAddr[y * w + x] = (pu8YFarmAddr[y * w + x] > (psBinConf->u32Threshold & 0xFF)) ? 0xFFFF : 0x0000;
                }
                pu16BVFarmAddr += (psBinConf->u32Stride_Dst - w);
            }
        }
    }
    break;

#if defined(CCAP_FR_SET_SCALEDOWN_RATE)
    case CCAP_CMD_SET_FRAMERATE_NM:
    {
        CCAP_T *base = (CCAP_T *)psNuCcap->m_module.base;
        uint32_t u32N = (((uint32_t)args >> 16) & 0x3F);
        uint32_t u32M = (((uint32_t)args >> 0) & 0x3F);

        CCAP_FR_SET_SCALEDOWN_RATE(base, u32N, u32M);
    }
    break;
#endif

    default:
        return -RT_ENOSYS;
    }

    ret = RT_EOK;

exit_ccap_control:

    return ret;
}

#ifdef RT_USING_DEVICE_OPS
static struct rt_device_ops ccap_ops =
{
    .init = ccap_init,
    .open = ccap_open,
    .close = ccap_close,
    .read = RT_NULL,
    .write = RT_NULL,
    .control = ccap_control,
};
#endif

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

#if defined(SOC_SERIES_M5531)
    PMC_SetCCAP_SRAMPowerMode(PMC_SRAM_NORMAL);
#endif

    for (i = (CCAP_START + 1); i < CCAP_CNT; i++)
    {
        rt_memset(&nu_ccap_arr[i].sConfig, 0, sizeof(ccap_config));
        ret = ccap_register(&nu_ccap_arr[i].device, nu_ccap_arr[i].m_module.name, NULL);
        RT_ASSERT(ret == RT_EOK);
    }

    return ret;
}
INIT_DEVICE_EXPORT(rt_hw_ccap_init);

#endif /* BSP_USING_CCAP */

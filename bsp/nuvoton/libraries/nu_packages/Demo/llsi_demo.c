/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(BSP_USING_LLSI) || defined(BSP_USING_ELLSI)

#include <rtthread.h>
#include "drv_llsi.h"

#define THREAD_PRIORITY     10
#define THREAD_STACK_SIZE   1024
#define THREAD_TIMESLICE    5
#define LLSI_PIXEL_COUNT    8

#if defined(RT_ALIGN_SIZE) && (RT_ALIGN_SIZE > 4)
#define LLSI_DMA_ALIGN      ((rt_size_t)RT_ALIGN_SIZE)
#else
#define LLSI_DMA_ALIGN      (4U)
#endif

static void BuildPatterns(uint32_t *pu32LEDBuf, uint32_t u32BufLen, E_COLOR c, int reversed)
{
    int p;

    rt_memset((void *)pu32LEDBuf, 0, u32BufLen);

    for (p = 0; p < LLSI_PIXEL_COUNT; p++)
    {
        volatile uint8_t *pu8Buf = (volatile uint8_t *)&pu32LEDBuf[(LLSI_PIXEL_COUNT * p)];
        if (reversed)
        {
            pu8Buf[evCNT * (LLSI_PIXEL_COUNT - p - 1) + c] = 0xFF;
        }
        else
        {
            pu8Buf[evCNT * p + c] = 0xFF;
        }
    }
}

static void llsi_marquee_worker(void *parameter)
{
    rt_err_t err;
    rt_device_t dev = rt_device_find((const char *)parameter);
    uint32_t *pu32LEDBuf;
    S_LLSI_CONFIG_T config = NU_LLSI_CONFIG_DEFAULT;
    uint32_t u32PatternToggle = 0U;
    E_COLOR s_color = evR;
    rt_size_t buf_bytes = RT_ALIGN(LLSI_PIXEL_COUNT * LLSI_PIXEL_COUNT * sizeof(uint32_t), LLSI_DMA_ALIGN);

    if (dev == RT_NULL)
    {
        return;
    }

    pu32LEDBuf = (uint32_t *)rt_malloc_align(buf_bytes, LLSI_DMA_ALIGN);
    if (pu32LEDBuf == RT_NULL)
    {
        rt_kprintf("No memory\n");
        goto exit_llsi_marquee_worker;
    }

    config.u32PCNT = LLSI_PIXEL_COUNT;

    err = rt_device_control(dev, 0, &config);
    if (err != RT_EOK)
    {
        rt_kprintf("Failed to set llsi controlling.\n");
        goto exit_llsi_marquee_worker;
    }

    err = rt_device_open(dev, 0);
    if (err != RT_EOK)
    {
        rt_kprintf("Failed to open\n");
        goto exit_llsi_marquee_worker;
    }

    while (1)
    {
        if (u32PatternToggle == 0U)
        {
            BuildPatterns(pu32LEDBuf,
                          LLSI_PIXEL_COUNT * LLSI_PIXEL_COUNT * sizeof(uint32_t),
                          (E_COLOR)(s_color % evCNT),
                          s_color % 2);
            s_color++;
        }

        (void)rt_device_write(dev,
                              0,
                              (const void *)&pu32LEDBuf[u32PatternToggle * LLSI_PIXEL_COUNT],
                              LLSI_PIXEL_COUNT * sizeof(S_LLSI_RGB));
        rt_thread_mdelay(10);

        u32PatternToggle = (u32PatternToggle + 1U) % LLSI_PIXEL_COUNT;
    }

exit_llsi_marquee_worker:
    if (pu32LEDBuf != RT_NULL)
    {
        rt_free_align(pu32LEDBuf);
    }
}

int llsi_marquee(int argc, char **argv)
{
    rt_device_t dev;
    rt_thread_t tid;

    if (argc < 2)
    {
        rt_kprintf("input llsi device name.\n");
        return -1;
    }

    dev = rt_device_find(argv[1]);
    if (dev == RT_NULL)
    {
        return -1;
    }

    tid = rt_thread_find(dev->parent.name);
    if (tid == RT_NULL)
    {
        rt_kprintf("LLSI device name: %s\n", argv[1]);

        tid = rt_thread_create(dev->parent.name,
                               llsi_marquee_worker,
                               dev->parent.name,
                               THREAD_STACK_SIZE,
                               THREAD_PRIORITY,
                               THREAD_TIMESLICE);

        if (tid != RT_NULL)
        {
            (void)rt_thread_startup(tid);
        }
    }

    return 0;
}
MSH_CMD_EXPORT_ALIAS(llsi_marquee, nu_llsi_marquee, llsi marquee demo);

#endif /* defined(BSP_USING_LLSI) || defined(BSP_USING_ELLSI) */

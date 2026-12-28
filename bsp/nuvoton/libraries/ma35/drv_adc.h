/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __DRV_ADC_H__
#define __DRV_ADC_H__

#include <rtthread.h>
#include <rtdevice.h>
#include "nu_adc.h"

#if defined(BSP_USING_ADC_TOUCH)
    #include "adc_touch.h"
#endif

typedef enum
{
    eAdc_MF,
    eAdc_KPEF,
    eAdc_PEDEF,
    eAdc_KPUEF,
    eAdc_PEUEF,
    eAdc_TF = 8,
    eAdc_ZF,
    eAdc_NACF,
    eAdc_VBF,
    eAdc_KPCF,
    eAdc_SELFTF,
    eAdc_INTKP = 16,
    eAdc_INTTC,
    eAdc_ISR_CNT
} E_ADC_ISR_EVENT;

typedef enum
{
    eAdc_WKPEF,
    eAdc_WPEDEF,
    eAdc_WKISR_CNT
} E_ADC_WKISR_EVENT;

typedef struct
{
    ADC_CALLBACK cbfunc;
    uintptr_t private_data;
} nu_adc_cb;

typedef nu_adc_cb *nu_adc_cb_t;

#if defined(BSP_USING_ADC_TOUCH)
    void nu_adc_touch_detect(rt_bool_t bStartDetect);
    int32_t nu_adc_touch_read_xyz(uint32_t *bufX, uint32_t *bufY, uint32_t *bufZ0, uint32_t *bufZ1, int32_t dataCnt);
    rt_err_t nu_adc_touch_enable(rt_touch_t psRtTouch);
    rt_err_t nu_adc_touch_disable(void);
#endif

#endif /* __DRV_ADC_H__ */

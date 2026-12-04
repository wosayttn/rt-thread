/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtdevice.h>
#include "board.h"

#if defined(BOARD_USING_NAU8822) && defined(NU_PKG_USING_NAU8822)
#include "acodec_nau8822.h"
S_NU_NAU8822_CONFIG sCodecConfig =
{
    .i2c_bus_name = "i2c3",

    .i2s_bus_name = "sound0",

    .pin_phonejack_en = NU_GET_PININDEX(NU_PD, 1),

    .pin_phonejack_det = NU_GET_PININDEX(NU_PD, 0),
};

int rt_hw_nau8822_port(void)
{
    if (nu_hw_nau8822_init(&sCodecConfig) != RT_EOK)
        return -1;

    return 0;
}
INIT_COMPONENT_EXPORT(rt_hw_nau8822_port);
#endif /* BOARD_USING_NAU8822 */

#if defined(BOARD_USING_LCD_LT7381) && defined(NU_PKG_USING_LT7381_EBI)
#include "drv_ebi.h"
#include "lcd_lt7381.h"

int rt_hw_lt7381_port(void)
{
    // For LT7381 EBI/8080 cycle timing
#define EBI_8080_ACCESS_NS   40
#define EBI_8080_WR_IDLE_NS  50
#define EBI_8080_WR_AHD_NS   5
#define EBI_8080_RD_AHD_NS   5
#define EBI_8080_RD_IDLE_NS  EBI_8080_WR_IDLE_NS

    rt_err_t ret = RT_EOK;

    /* Open ebi BOARD_USING_LT7381_EBI_PORT */
    ret = nu_ebi_init(BOARD_USING_LT7381_EBI_PORT, EBI_BUSWIDTH_16BIT, EBI_TIMING_NORMAL, EBI_OPMODE_ADSEPARATE, EBI_CS_ACTIVE_LOW);
    if (ret != RT_EOK)
        return ret;

    /* Optimization timing. */
    nu_ebi_apply_timing(BOARD_USING_LT7381_EBI_PORT,
                        EBI_8080_ACCESS_NS,
                        EBI_8080_WR_IDLE_NS, EBI_8080_WR_AHD_NS,
                        EBI_8080_RD_AHD_NS, EBI_8080_RD_IDLE_NS);

    if (rt_hw_lcd_lt7381_ebi_init(EBI_BANK0_BASE_ADDR + BOARD_USING_LT7381_EBI_PORT * EBI_MAX_SIZE) != RT_EOK)
        return -1;

    rt_hw_lcd_lt7381_init();

    rt_kprintf("BOARD_USING_LT7381_EBI_PORT: %d\n", BOARD_USING_LT7381_EBI_PORT);
    rt_kprintf("BOARD_USING_LT7381_PIN_RESET: %d, (P%c%d)\n",
               BOARD_USING_LT7381_PIN_RESET,
               'A' + NU_GET_PORT(BOARD_USING_LT7381_PIN_RESET),
               NU_GET_PINS(BOARD_USING_LT7381_PIN_RESET));
    rt_kprintf("BOARD_USING_LT7381_PIN_BACKLIGHT: %d, (P%c%d)\n",
               BOARD_USING_LT7381_PIN_BACKLIGHT,
               'A' + NU_GET_PORT(BOARD_USING_LT7381_PIN_BACKLIGHT),
               NU_GET_PINS(BOARD_USING_LT7381_PIN_BACKLIGHT));

    return 0;
}
INIT_COMPONENT_EXPORT(rt_hw_lt7381_port);
#endif /* BOARD_USING_LCD_LT7381 */

#if defined(BOARD_USING_FT5446) && defined(NU_PKG_USING_TPC_FT5446)
#include "tpc_ft5446.h"

#define FT5446_RST_PIN   NU_GET_PININDEX(NU_PD, 10)
#define FT5446_IRQ_PIN   NU_GET_PININDEX(NU_PF, 6)

extern int tpc_sample(const char *name);
int rt_hw_ft5446_port(void)
{
    struct rt_touch_config cfg;
    rt_base_t rst_pin = FT5446_RST_PIN;
    cfg.dev_name = "i2c1";
    cfg.irq_pin.pin = FT5446_IRQ_PIN;
    cfg.irq_pin.mode = PIN_MODE_INPUT_PULLUP;
    cfg.user_data = &rst_pin;

    rt_hw_ft5446_init("ft5446", &cfg);
    return tpc_sample("ft5446");

}
INIT_ENV_EXPORT(rt_hw_ft5446_port);
#endif /* #if defined(BOARD_USING_FT5446) && defined(NU_PKG_USING_TPC_FT5446) */

#if defined(BOARD_USING_LCD_FSA506) && defined(NU_PKG_USING_FSA506_EBI)
#include "drv_ebi.h"
#include "lcd_fsa506.h"
int rt_hw_fsa506_port(void)
{
    rt_err_t ret = RT_EOK;

    /* Open ebi BOARD_USING_FSA506_EBI_PORT */
    ret = nu_ebi_init(BOARD_USING_FSA506_EBI_PORT, EBI_BUSWIDTH_16BIT, EBI_TIMING_SLOW, EBI_OPMODE_CACCESS | EBI_OPMODE_ADSEPARATE, EBI_CS_ACTIVE_LOW);
    if (ret != RT_EOK)
        return ret;

    if (rt_hw_lcd_fsa506_ebi_init(EBI_BANK0_BASE_ADDR + BOARD_USING_FSA506_EBI_PORT * EBI_MAX_SIZE) != RT_EOK)
        return -1;

    rt_hw_lcd_fsa506_init();

    rt_kprintf("BOARD_USING_FSA506_EBI_PORT: %d\n", BOARD_USING_FSA506_EBI_PORT);
    rt_kprintf("BOARD_USING_FSA506_PIN_RESET: %d, (P%c%d)\n",
               BOARD_USING_FSA506_PIN_RESET,
               'A' + NU_GET_PORT(BOARD_USING_FSA506_PIN_RESET),
               NU_GET_PINS(BOARD_USING_FSA506_PIN_RESET));
    rt_kprintf("BOARD_USING_FSA506_PIN_BACKLIGHT: %d, (P%c%d)\n",
               BOARD_USING_FSA506_PIN_BACKLIGHT,
               'A' + NU_GET_PORT(BOARD_USING_FSA506_PIN_BACKLIGHT),
               NU_GET_PINS(BOARD_USING_FSA506_PIN_BACKLIGHT));

    return 0;
}
INIT_COMPONENT_EXPORT(rt_hw_fsa506_port);
#endif /* BOARD_USING_LCD_FSA506 */

#if defined(BOARD_USING_ST1663I) && defined(NU_PKG_USING_TPC_ST1663I)
#include "tpc_st1663i.h"

#define ST1663I_RST_PIN   NU_GET_PININDEX(NU_PD, 10)
#define ST1663I_IRQ_PIN   NU_GET_PININDEX(NU_PF, 6)

extern int tpc_sample(const char *name);
int rt_hw_st1663i_port(void)
{
    struct rt_touch_config cfg;
    rt_base_t rst_pin = ST1663I_RST_PIN;
    cfg.dev_name = "i2c1";
    cfg.irq_pin.pin = ST1663I_IRQ_PIN;
    cfg.irq_pin.mode = PIN_MODE_INPUT_PULLUP;
    cfg.user_data = &rst_pin;

    rt_hw_st1663i_init("st1663i", &cfg);
    return tpc_sample("st1663i");

}
INIT_ENV_EXPORT(rt_hw_st1663i_port);
#endif /* if defined(BOARD_USING_ST1663I) && defined(NU_PKG_USING_TPC_ST1663I) */

#if defined(BOARD_USING_SENSOR0)
#include "ccap_sensor.h"

#define SENSOR0_RST_PIN    NU_GET_PININDEX(NU_PG, 11)
#define SENSOR0_PD_PIN     NU_GET_PININDEX(NU_PD, 12)

ccap_sensor_io sIo_sensor0 =
{
    .RstPin          = SENSOR0_RST_PIN,
    .PwrDwnPin       = SENSOR0_PD_PIN,
    .I2cName         = "i2c0"
};

int rt_hw_sensor0_port(void)
{
    rt_kprintf("SENSOR0_RST_PIN: %d, (P%c%d)\n",
               SENSOR0_RST_PIN,
               'A' + NU_GET_PORT(SENSOR0_RST_PIN),
               NU_GET_PINS(SENSOR0_RST_PIN));
    rt_kprintf("SENSOR0_PD_PIN: %d, (P%c%d)\n",
               SENSOR0_PD_PIN,
               'A' + NU_GET_PORT(SENSOR0_PD_PIN),
               NU_GET_PINS(SENSOR0_PD_PIN));

    return  nu_ccap_sensor_create(&sIo_sensor0, (ccap_sensor_id)BOARD_USING_SENSOR0_ID, "sensor0");
}
INIT_COMPONENT_EXPORT(rt_hw_sensor0_port);

#endif /* BOARD_USING_SENSOR0 */

#if defined(BOARD_USING_MPU6500) && defined(PKG_USING_MPU6XXX)

#include "sensor_inven_mpu6xxx.h"

int rt_hw_mpu6xxx_port(void)
{
    struct rt_sensor_config cfg;
    rt_base_t mpu_int = NU_GET_PININDEX(NU_PB, 2);

    cfg.intf.dev_name = "lpi2c0";
    cfg.intf.arg = (void *)MPU6XXX_ADDR_DEFAULT;
    cfg.irq_pin.pin = mpu_int;

    return rt_hw_mpu6xxx_init("mpu", &cfg);
}
INIT_APP_EXPORT(rt_hw_mpu6xxx_port);
#endif /* BOARD_USING_MPU6500 */


#if defined(BOARD_USING_ESP8266)

static int rt_hw_esp8266_port(void)
{
    rt_base_t esp_rst_pin = NU_GET_PININDEX(NU_PI, 13);

    /* ESP8266 reset pin PI.13 */
    rt_pin_mode(esp_rst_pin, PIN_MODE_OUTPUT);
    rt_pin_write(esp_rst_pin, 1);

    return 0;
}
INIT_COMPONENT_EXPORT(rt_hw_esp8266_port);

#endif /* BOARD_USING_ESP8266  */

#if defined(BOARD_USING_EXTERNAL_HYPERRAM) && defined(BSP_USING_SPIM0)
#include <rthw.h>
#include <string.h>
#include "nu_spim_hyper.h"

#define NU_HYPERRAM_TRIM_PAT_SIZE      32
#define NU_HYPERRAM_SPIM_DIV           1
#define NU_HYPERRAM_CSM_TIME_NS        4000
#define NU_HYPERRAM_RD_LTCY            7
#define NU_HYPERRAM_WR_LTCY            7
#define NU_HYPERRAM_RD_LTCY_OPTIM      4
#define NU_HYPERRAM_WR_LTCY_OPTIM      4
#define NU_HYPERRAM_CSHI_CYCLE         4
#define NU_HYPERRAM_RST_CNT            0xFF
#define NU_HYPERRAM_CSMAXLT_CIPHER_OFF 21
#define NU_HYPERRAM_CSMAXLT_CIPHER_ON  54

static void nu_spim_hyper_default_config(SPIM_T *spim, uint32_t u32CSM, uint32_t u32AcctRD, uint32_t u32AcctWR)
{
    uint32_t u32CoreFreq = (CLK_GetSCLKFreq() / 1000000);
    uint32_t u32DIV = SPIM_HYPER_GET_CLKDIV(spim);
    uint32_t u32CipherEn = SPIM_HYPER_GET_CIPHER(spim);
    uint32_t u32CSMAXLT = ((u32CSM * u32CoreFreq) / 1000U) -
                          (2U * 8U * u32DIV) -
                          (((!u32CipherEn) == SPIM_HYPER_OP_ENABLE) ? NU_HYPERRAM_CSMAXLT_CIPHER_ON : NU_HYPERRAM_CSMAXLT_CIPHER_OFF);

    SPIM_HYPER_SET_CSST(spim, SPIM_HYPER_CSST_3_5_HCLK);
    SPIM_HYPER_SET_CSH(spim, SPIM_HYPER_CSH_3_5_HCLK);
    SPIM_HYPER_SET_CSHI(spim, NU_HYPERRAM_CSHI_CYCLE);
    SPIM_HYPER_SET_CSMAXLT(spim, u32CSMAXLT);
    SPIM_HYPER_SET_RSTNLT(spim, NU_HYPERRAM_RST_CNT);
    SPIM_HYPER_SET_ACCTRD(spim, u32AcctRD);
    SPIM_HYPER_SET_ACCTWR(spim, u32AcctWR);
}

static uint8_t nu_hyperram_select_mid_delay(const uint8_t au8Src[], uint32_t size)
{
    uint8_t u8Find = 0, u8StartIdx = 0, u8MaxRange = 0;
    uint32_t u32i, u32j = 1;
    rt_bool_t increasing = (au8Src[1] > au8Src[0]) ? RT_TRUE : RT_FALSE;

    for (u32i = 1; u32i < size; ++u32i)
    {
        if ((increasing && au8Src[u32i] != au8Src[u32i - 1] + 1) ||
            (!increasing && au8Src[u32i] != au8Src[u32i - 1] - 1))
        {
            u8Find = (uint8_t)u32i;
            u32j = 0;
        }

        u32j++;

        if (u32j >= u8MaxRange)
        {
            u8StartIdx = u8Find;
            u8MaxRange = (uint8_t)u32j;
        }
    }

    return (u8MaxRange > 2) ?
           au8Src[((u8StartIdx + u8MaxRange / 2) + (((u8MaxRange % 2) != 0) ? 1 : 0)) - 1] :
           au8Src[u8StartIdx];
}

static uint32_t nu_hyperram_trim_dll_delay(SPIM_T *spim)
{
    static rt_align(32) uint64_t au64TrimPattern[(NU_HYPERRAM_TRIM_PAT_SIZE * 2) / 8];
    static rt_align(32) uint64_t au64VerifyBuf[NU_HYPERRAM_TRIM_PAT_SIZE / 8];
    uint8_t u8RdDelay;
    uint8_t u8RdDelayRes[SPIM_HYPER_MAX_LATENCY] = {0};
    uint32_t u32PatternSize;
    uint32_t u32LoopAddr;
    uint32_t u32Val, u32i, u32j, u32k;
    uint32_t u32SrcAddr = 0;
    uint32_t u32ReTrimCnt;
    const uint32_t u32ReTrimMaxCnt = 6;
    uint8_t *pu8TrimPattern = (uint8_t *)au64TrimPattern;
    uint8_t *pu8VerifyBuf = (uint8_t *)au64VerifyBuf;
    uint32_t u32DMMAddr = SPIM_HYPER_GET_DMMADDR(spim);

    for (u32k = 0; u32k < sizeof(au64TrimPattern); u32k++)
    {
        u32Val = (u32k & 0x0F) ^ (u32k >> 4) ^ (u32k >> 3);
        if (u32k & 0x01)
        {
            u32Val = ~u32Val;
        }
        pu8TrimPattern[u32k] = (uint8_t)(~(u32Val ^ (u32k << 3) ^ (u32k >> 2)));
    }

    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, pu8TrimPattern, sizeof(au64TrimPattern));
    SPIM_HYPER_DMAWrite(spim, u32SrcAddr, pu8TrimPattern, sizeof(au64TrimPattern));

    for (u32ReTrimCnt = 0; u32ReTrimCnt < u32ReTrimMaxCnt; u32ReTrimCnt++)
    {
        for (u8RdDelay = 0; u8RdDelay < SPIM_HYPER_MAX_LATENCY; u8RdDelay++)
        {
            SPIM_HYPER_SetDLLDelayNum(spim, u8RdDelay);
            rt_memset(pu8VerifyBuf, 0, sizeof(au64VerifyBuf));

            if (u32ReTrimCnt == 1)
            {
                rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, pu8VerifyBuf, sizeof(au64VerifyBuf));
            }
            else
            {
                rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, (void *)(u32DMMAddr + u32SrcAddr), NU_HYPERRAM_TRIM_PAT_SIZE * 2);
            }

            u32PatternSize = (((u32ReTrimCnt == 2) || (u32ReTrimCnt >= 3)) && (u8RdDelay == 0)) ?
                             (NU_HYPERRAM_TRIM_PAT_SIZE - 0x08) : NU_HYPERRAM_TRIM_PAT_SIZE;

            u32LoopAddr = 0;
            u32i = 0;
            for (u32k = 0; u32k < u32PatternSize; u32k += 0x08)
            {
                if (u32ReTrimCnt == 1)
                {
                    SPIM_HYPER_DMARead(spim, u32SrcAddr + u32LoopAddr, &pu8VerifyBuf[u32k], 8);
                    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, pu8VerifyBuf, sizeof(au64VerifyBuf));
                }
                else
                {
                    SPIM_HYPER_EnterDirectMapMode(spim);
                    *(volatile uint64_t *)&pu8VerifyBuf[u32k] = *(volatile uint64_t *)(u32DMMAddr + u32SrcAddr + u32LoopAddr);
                }

                if ((u32i = (uint32_t)memcmp(&pu8TrimPattern[u32LoopAddr], &pu8VerifyBuf[u32k], 0x08)) != 0)
                {
                    break;
                }

                u32LoopAddr += (u32ReTrimCnt >= 3) ? 0x10 : 0x08;
            }

            u8RdDelayRes[u8RdDelay] += ((u32i == 0) ? 1 : 0);
        }
    }

    u32j = 0;
    for (u32i = 0; u32i < SPIM_HYPER_MAX_LATENCY; u32i++)
    {
        if (u8RdDelayRes[u32i] == u32ReTrimMaxCnt)
        {
            u8RdDelayRes[u32j++] = (uint8_t)u32i;
        }
    }

    u8RdDelay = (u32j < 2) ? u8RdDelayRes[0] : nu_hyperram_select_mid_delay(u8RdDelayRes, u32j);
    SPIM_HYPER_SetDLLDelayNum(spim, u8RdDelay);

    return u8RdDelay;
}

static int rt_hw_hyperram_init(void)
{
    uint32_t u32RdDelay;
    uint32_t u32HRAMReg0;

    SPIM_HYPER_Init(SPIM0, SPIM_HYPERRAM_MODE, NU_HYPERRAM_SPIM_DIV);
    SPIM_HYPER_DISABLE_CIPHER(SPIM0);
    nu_spim_hyper_default_config(SPIM0, NU_HYPERRAM_CSM_TIME_NS, NU_HYPERRAM_RD_LTCY, NU_HYPERRAM_WR_LTCY);
    SPIM_HYPER_Reset(SPIM0);

    u32RdDelay = nu_hyperram_trim_dll_delay(SPIM0);

    SPIM_HYPER_ExitDirectMapMode(SPIM0);
    u32HRAMReg0 = (uint32_t)SPIM_HYPER_ReadHyperRAMReg(SPIM0, SPIM_HYPER_HRAM_CONFIG_REG0);
    u32HRAMReg0 |= 0xF0;
    SPIM_HYPER_WriteHyperRAMReg(SPIM0, SPIM_HYPER_HRAM_CONFIG_REG0, u32HRAMReg0);
    nu_spim_hyper_default_config(SPIM0, NU_HYPERRAM_CSM_TIME_NS, NU_HYPERRAM_RD_LTCY_OPTIM, NU_HYPERRAM_WR_LTCY_OPTIM);

    SPIM_HYPER_EnterDirectMapMode(SPIM0);
    rt_kprintf("spim0 HyperRAM init done (DLL delay: %u)\n", u32RdDelay);

    return 0;
}
INIT_BOARD_EXPORT(rt_hw_hyperram_init);
#endif /* BOARD_USING_EXTERNAL_HYPERRAM */

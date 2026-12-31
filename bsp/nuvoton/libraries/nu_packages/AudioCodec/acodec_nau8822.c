/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(NU_PKG_USING_NAU8822)

#include <rtthread.h>
#include <rtdevice.h>

#include "acodec_nau8822.h"
#include "drv_i2s.h"

#define DBG_ENABLE
#define DBG_LEVEL        DBG_LOG
#define DBG_SECTION_NAME "acodec.nau8822"
#define DBG_COLOR
#include <rtdbg.h>

#define DEF_NAU8822_ADDR 0x1A

static struct rt_i2c_bus_device *g_I2cBusDev = NULL;
S_NU_NAU8822_CONFIG *g_psCodecConfig = NULL;
static rt_bool_t s_bCodecInited = RT_FALSE;
static rt_bool_t s_bAnalogMuted = RT_TRUE;
static rt_bool_t s_bPhonejackEnabled = RT_FALSE;
static rt_uint32_t s_u32Volume = 60U;
static struct rt_audio_configure s_sCurDspConfig = { 0 };

static rt_err_t nau8822_init(void);
static rt_err_t nau8822_reset(void);
static rt_err_t nau8822_dsp_control(struct rt_audio_configure *config);
static rt_err_t nau8822_mixer_control(rt_uint32_t ui32Units, rt_uint32_t ui32Value);
static rt_err_t nau8822_mixer_query(rt_uint32_t ui32Units, rt_uint32_t *ui32Value);

nu_acodec_ops nu_acodec_ops_nau8822 = {
    .name = "NAU8822",
    .role = NU_ACODEC_ROLE_MASTER,
    .config = { // Default settings.
                .samplerate = 44100,
                .channels = 2,
                .samplebits = 16 },
    .nu_acodec_init = nau8822_init,
    .nu_acodec_reset = nau8822_reset,

    .nu_acodec_dsp_control = nau8822_dsp_control,
    .nu_acodec_mixer_control = nau8822_mixer_control,
    .nu_acodec_mixer_query = nau8822_mixer_query
};

static void nau8822_delay_ms(rt_uint32_t nms)
{
    rt_thread_mdelay(nms);
}

static int I2C_ReadNAU8822(uint8_t u8addr, uint16_t *pu16data)
{
    struct rt_i2c_msg msgs[2];
    uint8_t u8TxData = (uint8_t)(u8addr << 1);
    uint8_t au8RxData[2] = { 0 };

    RT_ASSERT(g_I2cBusDev != NULL);
    RT_ASSERT(pu16data != NULL);

    msgs[0].addr = DEF_NAU8822_ADDR;       /* Slave address */
    msgs[0].flags = RT_I2C_WR;             /* Write flag */
    msgs[0].buf = (rt_uint8_t *)&u8TxData; /* Register address */
    msgs[0].len = sizeof(u8TxData);

    msgs[1].addr = DEF_NAU8822_ADDR;        /* Slave address */
    msgs[1].flags = RT_I2C_RD;              /* Read flag */
    msgs[1].buf = (rt_uint8_t *)au8RxData;  /* Big-endian 9-bit data */
    msgs[1].len = sizeof(au8RxData);

    if (rt_i2c_transfer(g_I2cBusDev, &msgs[0], 2) != 2)
    {
        return -RT_ERROR;
    }

    *pu16data = (uint16_t)(((uint16_t)(au8RxData[0] & 0x01U) << 8) | au8RxData[1]);

    return RT_EOK;
}

static int I2C_WriteNAU8822(uint8_t u8addr, uint16_t u16data)
{
    /* Write 9-bit data to 7-bit address register of NAU8822 */
    struct rt_i2c_msg msg;
    uint8_t au8TxData[2];

    RT_ASSERT(g_I2cBusDev != NULL);

    au8TxData[0] = (uint8_t)((u8addr << 1) | (u16data >> 8)); //u8addr [7:1] | u16data [8]
    au8TxData[1] = (uint8_t)(u16data & 0x00FF);               //data [7:0]

    msg.addr = DEF_NAU8822_ADDR;           /* Slave address */
    msg.flags = RT_I2C_WR;                 /* Write flag */
    msg.buf = (rt_uint8_t *)&au8TxData[0]; /* Slave register address */
    msg.len = sizeof(au8TxData);           /* Number of bytes sent */

    if (g_I2cBusDev && rt_i2c_transfer(g_I2cBusDev, &msg, 1) != 1)
    {
        /* Reg 0 write triggers immediate software reset; NACK on the final byte is expected. */
        if (u8addr != 0U)
        {
            LOG_E("[Failed] addr=%d, data=%d", u8addr, u16data);
        }
        return -RT_ERROR;
    }

    if (0)
    {
        /* Verify */
        uint8_t au8RxData[2];
        I2C_ReadNAU8822(u8addr, (uint16_t *)&au8RxData[0]);
        rt_kprintf("Wrote addr %02x -> 0x%04x, read back -> 0x%02x%02x\n", u8addr, u16data, au8RxData[0], au8RxData[1]);
    }

    return RT_EOK;
}

static void nau8822_phonejack_set(S_NU_NAU8822_CONFIG *psCodecConfig, int bEnable)
{
    if ((psCodecConfig == RT_NULL) || (psCodecConfig->pin_phonejack_en < 0))
    {
        return;
    }

    rt_pin_mode(psCodecConfig->pin_phonejack_en, PIN_MODE_OUTPUT);

    if (bEnable)
    {
        rt_pin_write(psCodecConfig->pin_phonejack_en, PIN_LOW);
        s_bPhonejackEnabled = RT_TRUE;
    }
    else
    {
        rt_pin_write(psCodecConfig->pin_phonejack_en, PIN_HIGH);
        s_bPhonejackEnabled = RT_FALSE;
    }
}

static void nau8822_apply_volume_regs(rt_uint32_t ui32Value, rt_bool_t bAnalogMute)
{
    uint16_t u16MuteBit = bAnalogMute ? 0x040U : 0x000U;
    uint8_t u8DacGain;
    uint8_t u8SpkGain;

    if (ui32Value > 100U)
    {
        ui32Value = 100U;
    }

    u8DacGain = (uint8_t)((255U * ui32Value) / 100U);
    u8SpkGain = (uint8_t)((0x3FU * ui32Value) / 100U);

    I2C_WriteNAU8822(11, (uint16_t)(0x100U | u8DacGain));
    I2C_WriteNAU8822(12, (uint16_t)(0x100U | u8DacGain));

    /* Keep HP gain at 0x3F (matching legacy loudness); avoid ZC bit since Reg 7[0] CLKEN is 0 */
    I2C_WriteNAU8822(52, (uint16_t)(0x100U | u16MuteBit | (bAnalogMute ? 0x00U : 0x3FU)));
    I2C_WriteNAU8822(53, (uint16_t)(0x100U | u16MuteBit | (bAnalogMute ? 0x00U : 0x3FU)));

    /* Speaker gain; avoid ZC bit since Reg 7[0] CLKEN is 0 */
    I2C_WriteNAU8822(54, (uint16_t)(0x100U | u16MuteBit | (bAnalogMute ? 0x00U : u8SpkGain)));
    I2C_WriteNAU8822(55, (uint16_t)(0x100U | u16MuteBit | (bAnalogMute ? 0x00U : u8SpkGain)));
}

static rt_err_t nau8822_probe(void)
{
    return RT_EOK;
}

static rt_err_t nau8822_reset(void)
{
    /* Mute DAC and isolate external output before resetting internal VMID bias */
    if (s_bCodecInited)
    {
        I2C_WriteNAU8822(10, 0x048); /* DAC soft mute ON */
        nau8822_delay_ms(15);
        nau8822_apply_volume_regs(s_u32Volume, RT_TRUE);
    }
    nau8822_phonejack_set(g_psCodecConfig, 0);
    nau8822_delay_ms(10);

    I2C_WriteNAU8822(0, 0x000); /* Reset all registers */
    nau8822_delay_ms(30);

    s_bCodecInited = RT_FALSE;
    s_bAnalogMuted = RT_TRUE;
    rt_memset(&s_sCurDspConfig, 0, sizeof(s_sCurDspConfig));

    LOG_I("Software Reset.");

    return RT_EOK;
}

static rt_err_t nau8822_dsp_config(rt_uint32_t ui32SamplRate, rt_uint8_t u8ChNum, rt_uint8_t u8SamplBit)
{
    uint8_t bClkDiv;
    uint8_t mClkDiv;
    uint16_t u16AudIf = 0x010; /* I2S, 16-bit */
    uint16_t u16ClkCtrl = 0;
    uint16_t u16Smplr = 0;
    uint8_t u8WLEN;

    if (ui32SamplRate > 48000)
    {
        return -RT_ERROR;
    }

    if (u8ChNum == 2)
    {
        u16AudIf = (u16AudIf & 0x1FE) | 0x0;
    }
    else
    {
        u16AudIf = (u16AudIf & 0x1FE) | 0x1;
    }

    /* Force to set Channel number to 2 */
    u8ChNum = 2;

    switch (u8SamplBit)
    {
    case 16:
        u8WLEN = 0x0;
        break;

    case 20:
        u8WLEN = 0x1;
        break;

    case 24:
        u8WLEN = 0x2;
        break;

    case 32:
        u8WLEN = 0x3;
        break;

    default:
        LOG_E("sample rate not match!");
        return -RT_ERROR;
    }
    u16AudIf = (u16AudIf & 0x19F) | (u8WLEN << 5);

    if (ui32SamplRate % 11025)
    {
        I2C_WriteNAU8822(36, 0x008); //12.288Mhz
        I2C_WriteNAU8822(37, 0x00C);
        I2C_WriteNAU8822(38, 0x093);
        I2C_WriteNAU8822(39, 0x0E9);

        /* FIXME */
        if (ui32SamplRate > 48000)
        {
            ui32SamplRate = 8000;
        }

        mClkDiv = (48000 * 256 * u8ChNum) / (ui32SamplRate * 256);
        bClkDiv = (ui32SamplRate * 256) / (ui32SamplRate * u8ChNum * u8SamplBit);
    }
    else
    {
        I2C_WriteNAU8822(36, 0x007); //11.2896Mhz
        I2C_WriteNAU8822(37, 0x021);
        I2C_WriteNAU8822(38, 0x161);
        I2C_WriteNAU8822(39, 0x026);

        /* FIXME */
        if (ui32SamplRate > 44100)
        {
            ui32SamplRate = 11025;
        }

        mClkDiv = (44100 * 256 * u8ChNum) / (ui32SamplRate * 256);
        bClkDiv = (ui32SamplRate * 256) / (ui32SamplRate * u8ChNum * u8SamplBit);
    }

    switch (mClkDiv)
    {
    case 1:
        mClkDiv = 0;
        break;
    case 2:
        mClkDiv = 2;
        break;
    case 3:
        mClkDiv = 3;
        break;
    case 4:
        mClkDiv = 4;
        break;
    case 6:
        mClkDiv = 5;
        break;
    case 8:
        mClkDiv = 6;
        break;
    case 12:
        mClkDiv = 7;
        break;
    default:
        LOG_E("mclk divider(%d) not match!", mClkDiv);
        mClkDiv = 0;
        return -RT_ERROR;
    }

    switch (bClkDiv)
    {
    case 1:
        bClkDiv = 0;
        break;
    case 2:
        bClkDiv = 1;
        break;
    case 4:
    case 5:
    case 6:
    case 7:
        bClkDiv = 2;
        break;
    case 8:
        bClkDiv = 3;
        break;
    case 16:
        bClkDiv = 4;
        break;
    case 32:
        bClkDiv = 5;
        break;
    default:
        LOG_E("bclk(%d) divider not match!", bClkDiv);
        bClkDiv = 0;
        return -RT_ERROR;
    }

    if (nu_acodec_ops_nau8822.role == NU_ACODEC_ROLE_MASTER)
    {
        u16ClkCtrl = (1 << 8) | (1 << 0); //Use internal PLL, FS/BCLK
    }

    u16ClkCtrl = (u16ClkCtrl & 0x11F) | (mClkDiv << 5);
    u16ClkCtrl = (u16ClkCtrl & 0x1E3) | (bClkDiv << 2);

    if (ui32SamplRate >= 44100)
        u16Smplr = 0; /* 48 kHz / 44.1 kHz */
    else if (ui32SamplRate >= 32000)
        u16Smplr = 1; /* 32 kHz */
    else if (ui32SamplRate >= 22050)
        u16Smplr = 2; /* 24 kHz / 22.05 kHz */
    else if (ui32SamplRate >= 16000)
        u16Smplr = 3; /* 16 kHz */
    else if (ui32SamplRate >= 11025)
        u16Smplr = 4; /* 12 kHz / 11.025 kHz */
    else
        u16Smplr = 5; /* 8 kHz */

    I2C_WriteNAU8822(4, u16AudIf);
    I2C_WriteNAU8822(6, u16ClkCtrl);
    I2C_WriteNAU8822(7, (uint16_t)(u16Smplr << 1));

    return RT_EOK;
}

static rt_err_t nau8822_init(void)
{
    /* Keep external amp/jack disabled and DAC/outputs muted during analog bias ramp */
    nau8822_phonejack_set(g_psCodecConfig, 0);

    /* Tie disabled outputs to VREF via 30k (VROI=1) and mute DAC + HP/SPK at gain 0 first */
    I2C_WriteNAU8822(49, 0x041); /* Output control + VROI=1 (30k soft tie-off) */
    I2C_WriteNAU8822(10, 0x048); /* DAC soft mute ENABLED, 128x oversampling */
    nau8822_apply_volume_regs(s_u32Volume, RT_TRUE); /* HP/SPK muted at min gain */

    /* Step 1: Soft-charge VMID using REFIMP=80k (0b01) instead of 3k fast surge to eliminate pop */
    if (nu_acodec_ops_nau8822.role == NU_ACODEC_ROLE_MASTER)
    {
        I2C_WriteNAU8822(1, 0x03D); /* PLLEN, MICBIASEN, ABIASEN, IOBUFEN, REFIMP(80kohm) */
    }
    else
    {
        I2C_WriteNAU8822(1, 0x01D); /* MICBIASEN, ABIASEN, IOBUFEN, REFIMP(80kohm) */
    }
    nau8822_delay_ms(150);

    /* Step 2: Configure audio interface, ADC, mixers, and routing while outputs remain muted */
    I2C_WriteNAU8822(4, 0x010); /* 16-bit word length, I2S format, Stereo */
    I2C_WriteNAU8822(5, 0x000); /* Companding control and loop back mode (all disable) */
    I2C_WriteNAU8822(6, 0x1AD); /* Divide by 6, 16K */
    I2C_WriteNAU8822(7, 0x006); /* 16K for internal filter coefficients */

    I2C_WriteNAU8822(14, 0x108); /* ADC HP filter is disabled, ADC oversampling rate is 128x */
    I2C_WriteNAU8822(15, 0x1EF); /* ADC left digital volume control */
    I2C_WriteNAU8822(16, 0x1EF); /* ADC right digital volume control */
    I2C_WriteNAU8822(44, 0x033); /* LMICN/LMICP is connected to PGA */
    I2C_WriteNAU8822(47, 0x100); /* Gain value */
    I2C_WriteNAU8822(48, 0x100); /* Gain value */
    I2C_WriteNAU8822(50, 0x001); /* Left DAC connected to LMIX */
    I2C_WriteNAU8822(51, 0x001); /* Right DAC connected to RMIX */

    /* Step 3: Enable DAC, mixers, HP, and speaker output stages while still muted */
    I2C_WriteNAU8822(2, 0x1BF); /* Enable L/R Headphone, ADC Mix/Boost, ADC */
    I2C_WriteNAU8822(3, 0x07F); /* Enable L/R main mixer, DAC, Speaker */
    nau8822_delay_ms(30);

    /* Step 4: Settle analog HP/SPK stage & external phonejack once while DAC stays soft-muted */
    s_bAnalogMuted = RT_FALSE;
    nau8822_apply_volume_regs(s_u32Volume, RT_FALSE);
    nau8822_delay_ms(10);
    nau8822_phonejack_set(g_psCodecConfig, 1);
    nau8822_delay_ms(10);

    nu_acodec_ops_nau8822.config.samplerate = 16000;
    nu_acodec_ops_nau8822.config.channels   = 2;
    nu_acodec_ops_nau8822.config.samplebits = 16;

    s_bCodecInited = RT_TRUE;
    rt_memset(&s_sCurDspConfig, 0, sizeof(s_sCurDspConfig));

    LOG_I("Initialized done.");

    return RT_EOK;
}

static rt_err_t nau8822_dsp_control(struct rt_audio_configure *config)
{
    rt_err_t result = RT_EOK;
    rt_bool_t bRateChanged;
    RT_ASSERT(config != RT_NULL);

    if (s_bCodecInited &&
        (s_sCurDspConfig.samplerate == config->samplerate) &&
        (s_sCurDspConfig.channels == config->channels) &&
        (s_sCurDspConfig.samplebits == config->samplebits))
    {
        return RT_EOK;
    }

    bRateChanged = (s_sCurDspConfig.samplerate != config->samplerate) ? RT_TRUE : RT_FALSE;

    if ((result = nau8822_dsp_config(config->samplerate, config->channels, config->samplebits)) == RT_EOK)
    {
        rt_memcpy((void *)&nu_acodec_ops_nau8822.config, (void *)config, sizeof(struct rt_audio_configure));
        rt_memcpy((void *)&s_sCurDspConfig, (void *)config, sizeof(struct rt_audio_configure));
        if (bRateChanged)
        {
            /* Wait for NAU8822 internal PLL to settle cleanly while DAC is soft-muted */
            nau8822_delay_ms(20);
        }
    }
    return result;
}

static rt_err_t nau8822_mixer_control(rt_uint32_t ui32Units, rt_uint32_t ui32Value)
{
    switch (ui32Units)
    {
    case AUDIO_MIXER_MUTE:
    {
        uint16_t u16Data = 0x008U;

        if (!s_bCodecInited)
        {
            return RT_EOK;
        }

        I2C_ReadNAU8822(10, &u16Data);
        if (ui32Value)
        {
            /* Use smooth digital DAC soft-mute; keep VMID and phonejack steady to avoid amp click */
            if (!(u16Data & (1U << 6)))
            {
                I2C_WriteNAU8822(10, (uint16_t)(u16Data | (1U << 6)));
                nau8822_delay_ms(15);
            }
        }
        else
        {
            /* Release analog HP/SPK mute and enable external phonejack once after cold init */
            if (s_bAnalogMuted)
            {
                s_bAnalogMuted = RT_FALSE;
                nau8822_apply_volume_regs(s_u32Volume, RT_FALSE);
                nau8822_delay_ms(5);
            }
            if (!s_bPhonejackEnabled)
            {
                nau8822_phonejack_set(g_psCodecConfig, 1);
                nau8822_delay_ms(10);
            }
            if (u16Data & (1U << 6))
            {
                I2C_WriteNAU8822(10, (uint16_t)(u16Data & ~(1U << 6)));
            }
        }
    }
    break;
    case AUDIO_MIXER_VOLUME:
    {
        if (ui32Value > 100U)
        {
            ui32Value = 100U;
        }
        s_u32Volume = ui32Value;
        if (s_bCodecInited)
        {
            nau8822_apply_volume_regs(s_u32Volume, s_bAnalogMuted);
        }
    }
    break;
    case AUDIO_MIXER_QUERY:
    case AUDIO_MIXER_BASS:
    case AUDIO_MIXER_MID:
    case AUDIO_MIXER_TREBLE:
    case AUDIO_MIXER_EQUALIZER:
    case AUDIO_MIXER_LINE:
    case AUDIO_MIXER_DIGITAL:
    case AUDIO_MIXER_MIC:
    case AUDIO_MIXER_VITURAL:
    case AUDIO_MIXER_EXTEND:
    default:
        return -RT_ERROR;
    }

    return RT_EOK;
}

static rt_err_t nau8822_mixer_query(rt_uint32_t ui32Units, rt_uint32_t *pui32Value)
{
    RT_ASSERT(pui32Value != RT_NULL);
    rt_uint16_t u16RV = 0;

    switch (ui32Units)
    {
    case AUDIO_MIXER_QUERY:
        *pui32Value = AUDIO_MIXER_VOLUME | AUDIO_MIXER_MUTE;
        break;

    case AUDIO_MIXER_MUTE:
        I2C_ReadNAU8822(10, (uint16_t *)&u16RV);
        if (u16RV & (1 << 6))
        {
            *pui32Value = 1;
        }
        else
        {
            *pui32Value = 0;
        }
        break;

    case AUDIO_MIXER_VOLUME:
        I2C_ReadNAU8822(11, (uint16_t *)&u16RV);
        *pui32Value = (u16RV & 0xFFU) * 100U / 256U;
        break;

    case AUDIO_MIXER_BASS:
    case AUDIO_MIXER_MID:
    case AUDIO_MIXER_TREBLE:
    case AUDIO_MIXER_EQUALIZER:
    case AUDIO_MIXER_LINE:
    case AUDIO_MIXER_DIGITAL:
    case AUDIO_MIXER_MIC:
    case AUDIO_MIXER_VITURAL:
    case AUDIO_MIXER_EXTEND:
    default:
        return -RT_ERROR;
    }
    return RT_EOK;
}

int nu_hw_nau8822_init(S_NU_NAU8822_CONFIG *psCodecConfig)
{
    RT_ASSERT(psCodecConfig != RT_NULL);
    struct rt_i2c_bus_device *psI2cBusDev;
    struct rt_audio_device *psAudioDev;
    nu_i2s_t psNuI2s;

    /* Find I2C bus */
    psI2cBusDev = (struct rt_i2c_bus_device *)rt_device_find(psCodecConfig->i2c_bus_name);
    if (psI2cBusDev == RT_NULL)
    {
        LOG_E("Can't found I2C bus - %s..!", psCodecConfig->i2c_bus_name);
        goto exit_rt_hw_nau8822_init;
    }

    /* Find I2S bus */
    psAudioDev = (struct rt_audio_device *)rt_device_find(psCodecConfig->i2s_bus_name);
    if (psAudioDev == RT_NULL)
    {
        LOG_E("Can't found I2S bus - %s ..!", psCodecConfig->i2s_bus_name);
        goto exit_rt_hw_nau8822_init;
    }

    if (nau8822_probe() != RT_EOK)
    {
        LOG_E("Can't found audio codec..!");
        goto exit_rt_hw_nau8822_init;
    }

    /* Store this board setting. */
    g_psCodecConfig = psCodecConfig;
    g_I2cBusDev = psI2cBusDev;

    /* Get NuI2S device instance. */
    psNuI2s = (nu_i2s_t)psAudioDev;

    /* Register Acodec Ops */
    psNuI2s->AcodecOps = &nu_acodec_ops_nau8822;

    /* Use Acodec default settings. */
    rt_memcpy(&psNuI2s->config, &nu_acodec_ops_nau8822.config, sizeof(struct rt_audio_configure));

    return RT_EOK;

exit_rt_hw_nau8822_init:

    return -RT_ERROR;
}

#endif //#if defined(NU_PKG_USING_NAU8822)

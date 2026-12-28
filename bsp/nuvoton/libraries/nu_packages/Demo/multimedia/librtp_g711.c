/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(NU_PKG_USING_MULTIMEDIA_DEMO)

#include "librtp.h"
#include "render.h"

#undef LOG_TAG
#define LOG_TAG                 "mm.g711"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

rt_weak void audio_pcm16_play(int16_t *data, size_t len)
{
    RT_UNUSED(data);
    LOG_D("PCM16 size: %lu", (unsigned long)len);
}

static int16_t alaw_to_pcm16(uint8_t a_val)
{
    int t;
    int seg;

    a_val ^= 0x55U;
    t      = (int)(a_val & 0x0FU) << 4;
    seg    = ((int)a_val & 0x70) >> 4;

    switch (seg)
    {
    case 0:
        t += 8;
        break;

    case 1:
        t += 0x108;
        break;

    default:
        t += 0x108;
        t <<= (seg - 1);
        break;
    }

    return (int16_t)(((a_val & 0x80U) != 0U) ? t : -t);
}

static int16_t ulaw_to_pcm16(uint8_t u_val)
{
    int sign;
    int exponent;
    int mantissa;
    int t;

    u_val    = (uint8_t)(~u_val);
    sign     = (int)(u_val & 0x80U);
    exponent = ((int)u_val >> 4) & 0x07;
    mantissa = (int)(u_val & 0x0FU);

    t = ((mantissa << 1) + 33) << exponent;
    return (int16_t)((sign != 0) ? -(t - 33) : (t - 33));
}

static size_t g711_to_pcm16(const uint8_t *payload,
                            size_t payload_len,
                            uint8_t pt,
                            int16_t *pcm_out)
{
    size_t i;

    if (pt == (uint8_t)RTP_PT_PCMU)
    {
        for (i = 0U; i < payload_len; i++)
        {
            pcm_out[i] = ulaw_to_pcm16(payload[i]);
        }
    }
    else if (pt == (uint8_t)RTP_PT_PCMA)
    {
        for (i = 0U; i < payload_len; i++)
        {
            pcm_out[i] = alaw_to_pcm16(payload[i]);
        }
    }
    else
    {
        rt_memset(pcm_out, 0, payload_len * sizeof(int16_t));
    }

    return payload_len * sizeof(int16_t);
}

void rtp_g711_process(rtp_ctx_t *ctx,
                      struct pbuf *p,
                      const rtp_header_t *rtp_header,
                      size_t rtp_header_len,
                      size_t payload_len)
{
    size_t offset    = rtp_header_len;
    size_t remaining = payload_len;
    const struct pbuf *q = p;
    int16_t pcm_buf[320];
    size_t pos       = 0U;
    uint8_t pt;

    if ((ctx == RT_NULL) || (p == RT_NULL) || (rtp_header == RT_NULL))
    {
        return;
    }

    pt = RTP_HDR_PT(rtp_header);

    while ((q != RT_NULL) && (remaining > 0U) && ctx->running)
    {
        while ((offset < (pos + (size_t)q->len)) && (remaining > 0U) && ctx->running)
        {
            size_t start_in_q = (offset > pos) ? (offset - pos) : 0U;
            size_t can_copy   = (size_t)q->len - start_in_q;

            if (can_copy > remaining)
            {
                can_copy = remaining;
            }
            if (can_copy > (sizeof(pcm_buf) / sizeof(pcm_buf[0])))
            {
                can_copy = sizeof(pcm_buf) / sizeof(pcm_buf[0]);
            }

            (void)g711_to_pcm16((const uint8_t *)q->payload + start_in_q,
                                can_copy,
                                pt,
                                pcm_buf);

            audio_pcm16_play(pcm_buf, can_copy * sizeof(int16_t));

            remaining -= can_copy;
            offset    += can_copy;
        }

        pos += (size_t)q->len;
        q    = q->next;
    }
}

#endif /* defined(NU_PKG_USING_MULTIMEDIA_DEMO) */

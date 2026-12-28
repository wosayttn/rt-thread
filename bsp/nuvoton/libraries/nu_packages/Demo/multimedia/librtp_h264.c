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
#define LOG_TAG                 "mm.h264"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define MAX_NALU_SIZE           (1024U * 1024U)
#if defined(RT_ALIGN_SIZE) && (RT_ALIGN_SIZE > 64)
#define H264_NALU_DMA_ALIGN     ((size_t)RT_ALIGN_SIZE)
#else
#define H264_NALU_DMA_ALIGN     (64U)
#endif

/* Portable H.264 NAL octet bitmask accessors (RFC 6184, no C bitfields) */
#define H264_NAL_TYPE(b)        ((uint8_t)(b) & 0x1FU)
#define H264_NAL_F_NRI_MASK     (0xE0U)

#define H264_RTP_STAP_A         (24U)
#define H264_RTP_FU_A           (28U)

typedef struct
{
    uint32_t ssrc;
    uint16_t last_seq;
    uint8_t  assembling;
    size_t   buf_len;
    uint8_t *buf;
} h264_reassembly_t;

rt_weak void h264_nalu_received(uint8_t *data, size_t len)
{
    RT_UNUSED(data);
    LOG_D("NALU size: %lu", (unsigned long)len);
}

static void h264_state_reset_reassembly(h264_reassembly_t *state)
{
    if (state != RT_NULL)
    {
        state->assembling = 0U;
        state->buf_len    = 0U;
        state->last_seq   = 0U;
    }
}

static void h264_state_destroy(void *priv)
{
    h264_reassembly_t *state = (h264_reassembly_t *)priv;

    if (state != RT_NULL)
    {
        if (state->buf != RT_NULL)
        {
            rt_free_align(state->buf);
            state->buf = RT_NULL;
        }
        rt_free(state);
    }
}

static h264_reassembly_t *h264_state_get_or_create(rtp_ctx_t *ctx)
{
    h264_reassembly_t *state;

    if (ctx->private_data != RT_NULL)
    {
        return (h264_reassembly_t *)ctx->private_data;
    }

    state = (h264_reassembly_t *)rt_malloc(sizeof(h264_reassembly_t));
    if (state == RT_NULL)
    {
        return RT_NULL;
    }
    rt_memset(state, 0, sizeof(h264_reassembly_t));

    state->buf = (uint8_t *)rt_malloc_align(RT_ALIGN(MAX_NALU_SIZE, H264_NALU_DMA_ALIGN),
                                            H264_NALU_DMA_ALIGN);
    if (state->buf == RT_NULL)
    {
        rt_free(state);
        return RT_NULL;
    }

    ctx->private_data = state;
    ctx->priv_destroy = h264_state_destroy;
    return state;
}

void rtp_h264_process(rtp_ctx_t *ctx,
                      struct pbuf *p,
                      const rtp_header_t *rtp_header,
                      size_t rtp_header_len,
                      size_t payload_len)
{
    h264_reassembly_t *state;
    uint8_t nal_octet = 0U;
    uint8_t nal_type;

    if ((ctx == RT_NULL) || (p == RT_NULL) || (rtp_header == RT_NULL) || (payload_len == 0U))
    {
        return;
    }

    state = h264_state_get_or_create(ctx);
    if (state == RT_NULL)
    {
        return;
    }

    if (rtp_payload_copy(p, rtp_header_len, &nal_octet, 1U) < 1U)
    {
        goto exit_process_rtp_h264;
    }

    nal_type = H264_NAL_TYPE(nal_octet);

    if (nal_type == H264_RTP_FU_A)
    {
        uint8_t fu[2];
        uint16_t seq;
        uint32_t ssrc;
        uint8_t fu_indicator;
        uint8_t fu_header;
        uint8_t start_bit;
        uint8_t end_bit;
        uint8_t orig_nal_type;
        size_t frag_len;

        if ((payload_len < 2U) ||
            (rtp_payload_copy(p, rtp_header_len, fu, sizeof(fu)) < sizeof(fu)))
        {
            goto exit_process_rtp_h264;
        }

        seq  = (uint16_t)(((uint16_t)rtp_header->seq[0] << 8) | (uint16_t)rtp_header->seq[1]);
        ssrc = ((uint32_t)rtp_header->ssrc[0] << 24) |
               ((uint32_t)rtp_header->ssrc[1] << 16) |
               ((uint32_t)rtp_header->ssrc[2] << 8) |
               (uint32_t)rtp_header->ssrc[3];

        fu_indicator  = fu[0];
        fu_header     = fu[1];
        start_bit     = (uint8_t)((fu_header >> 7) & 0x01U);
        end_bit       = (uint8_t)((fu_header >> 6) & 0x01U);
        orig_nal_type = H264_NAL_TYPE(fu_header);
        frag_len      = payload_len - sizeof(fu);

        if ((state->assembling != 0U) && (state->ssrc != 0U) && (state->ssrc != ssrc))
        {
            h264_state_reset_reassembly(state);
        }

        if (start_bit != 0U)
        {
            uint8_t nal_hdr = (uint8_t)((fu_indicator & H264_NAL_F_NRI_MASK) | orig_nal_type);

            if ((1U + frag_len) > MAX_NALU_SIZE)
            {
                goto exit_process_rtp_h264;
            }

            state->buf[0]  = nal_hdr;
            state->buf_len = 1U;

            if ((frag_len > 0U) &&
                (rtp_payload_copy(p, rtp_header_len + sizeof(fu), state->buf + 1U, frag_len) < frag_len))
            {
                goto exit_process_rtp_h264;
            }

            state->buf_len   += frag_len;
            state->assembling = 1U;
            state->last_seq   = seq;
            state->ssrc       = ssrc;

            if (end_bit != 0U)
            {
                h264_nalu_received(state->buf, state->buf_len);
                h264_state_reset_reassembly(state);
            }
        }
        else if (state->assembling != 0U)
        {
            uint16_t expected_seq = (uint16_t)(state->last_seq + 1U);

            if (seq != expected_seq)
            {
                goto exit_process_rtp_h264;
            }

            if (((state->buf_len + frag_len) > MAX_NALU_SIZE) ||
                ((frag_len > 0U) &&
                 (rtp_payload_copy(p, rtp_header_len + sizeof(fu), state->buf + state->buf_len, frag_len) < frag_len)))
            {
                goto exit_process_rtp_h264;
            }

            state->buf_len += frag_len;
            state->last_seq = seq;

            if (end_bit != 0U)
            {
                h264_nalu_received(state->buf, state->buf_len);
                h264_state_reset_reassembly(state);
            }
        }
        return;
    }

    /* Non-FU packet interrupts any incomplete FU-A reassembly */
    h264_state_reset_reassembly(state);

    if (nal_type == H264_RTP_STAP_A)
    {
        size_t pos = 1U;

        while (((pos + 2U) <= payload_len) && ctx->running)
        {
            uint8_t size_hdr[2];
            uint16_t nalu_size;

            if (rtp_payload_copy(p, rtp_header_len + pos, size_hdr, 2U) < 2U)
            {
                break;
            }

            nalu_size = (uint16_t)(((uint16_t)size_hdr[0] << 8) | (uint16_t)size_hdr[1]);
            pos += 2U;

            if ((nalu_size == 0U) ||
                ((pos + (size_t)nalu_size) > payload_len) ||
                ((size_t)nalu_size > MAX_NALU_SIZE))
            {
                break;
            }

            /* Copy each aggregated NALU into 64B-aligned base of state->buf */
            if (rtp_payload_copy(p, rtp_header_len + pos, state->buf, (size_t)nalu_size) < (size_t)nalu_size)
            {
                break;
            }

            h264_nalu_received(state->buf, (size_t)nalu_size);
            pos += (size_t)nalu_size;
        }
        return;
    }

    if ((nal_type >= 1U) && (nal_type <= 23U))
    {
        if ((payload_len > MAX_NALU_SIZE) ||
            (rtp_payload_copy(p, rtp_header_len, state->buf, payload_len) < payload_len))
        {
            goto exit_process_rtp_h264;
        }

        h264_nalu_received(state->buf, payload_len);
    }

    return;

exit_process_rtp_h264:
    h264_state_reset_reassembly(state);
}

#endif /* defined(NU_PKG_USING_MULTIMEDIA_DEMO) */

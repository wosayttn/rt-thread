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
#define H264_START_CODE_LEN     (4U)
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
    uint32_t au_ts;
    uint16_t last_seq;
    uint8_t  has_seq;
    uint8_t  has_au;
    uint8_t  assembling;
    uint8_t  au_corrupted;
    size_t   au_len;
    size_t   fu_start_off;
    uint8_t *buf;
} h264_reassembly_t;

rt_weak void h264_nalu_received(uint8_t *data, size_t len)
{
    RT_UNUSED(data);
    LOG_D("NALU size: %lu", (unsigned long)len);
}

rt_weak void h264_stream_reset(void)
{
}

static void h264_write_start_code(uint8_t *dst)
{
    dst[0] = 0x00U;
    dst[1] = 0x00U;
    dst[2] = 0x00U;
    dst[3] = 0x01U;
}

static void h264_state_reset_au(h264_reassembly_t *state)
{
    if (state != RT_NULL)
    {
        state->has_au       = 0U;
        state->assembling   = 0U;
        state->au_corrupted = 0U;
        state->au_len       = 0U;
        state->fu_start_off = 0U;
    }
}

static void h264_state_flush_au(h264_reassembly_t *state)
{
    if (state == RT_NULL)
    {
        return;
    }

    if (state->has_au != 0U)
    {
        if ((state->au_corrupted == 0U) &&
            (state->assembling == 0U) &&
            (state->au_len > 0U))
        {
            h264_nalu_received(state->buf, state->au_len);
        }
        else if (state->au_corrupted != 0U)
        {
            h264_stream_reset();
        }
    }

    h264_state_reset_au(state);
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
    uint16_t seq;
    uint32_t ts;
    uint32_t ssrc;
    uint8_t marker;
    uint8_t nal_octet = 0U;
    uint8_t nal_type;
    rt_bool_t seq_ok = RT_TRUE;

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
        state->au_corrupted = 1U;
        return;
    }

    seq    = (uint16_t)(((uint16_t)rtp_header->seq[0] << 8) | (uint16_t)rtp_header->seq[1]);
    ts     = ((uint32_t)rtp_header->timestamp[0] << 24) |
             ((uint32_t)rtp_header->timestamp[1] << 16) |
             ((uint32_t)rtp_header->timestamp[2] << 8) |
             (uint32_t)rtp_header->timestamp[3];
    ssrc   = ((uint32_t)rtp_header->ssrc[0] << 24) |
             ((uint32_t)rtp_header->ssrc[1] << 16) |
             ((uint32_t)rtp_header->ssrc[2] << 8) |
             (uint32_t)rtp_header->ssrc[3];
    marker = RTP_HDR_MARKER(rtp_header);

    if ((state->has_seq != 0U) && (state->ssrc != ssrc))
    {
        h264_state_reset_au(state);
        state->has_seq = 0U;
    }

    if (state->has_seq != 0U)
    {
        uint16_t expected_seq = (uint16_t)(state->last_seq + 1U);
        if (seq != expected_seq)
        {
            seq_ok = RT_FALSE;
        }
    }

    /*
     * Group all NALUs sharing the same RTP timestamp into a single Access Unit
     * (critical for multi-slice IDR/P frames). Flush on RTP Marker bit or when
     * the timestamp advances with an intact previous Access Unit.
     */
    if ((state->has_au != 0U) && (state->au_ts != ts))
    {
        if (!seq_ok)
        {
            state->au_corrupted = 1U;
        }
        h264_state_flush_au(state);
    }

    if (state->has_au == 0U)
    {
        state->has_au       = 1U;
        state->au_ts        = ts;
        state->au_len       = 0U;
        state->au_corrupted = 0U;
        state->assembling   = 0U;
    }
    else if (!seq_ok)
    {
        state->au_corrupted = 1U;
        state->assembling   = 0U;
    }

    state->ssrc     = ssrc;
    state->last_seq = seq;
    state->has_seq  = 1U;

    nal_type = H264_NAL_TYPE(nal_octet);

    if (nal_type == H264_RTP_FU_A)
    {
        uint8_t fu[2];
        uint8_t fu_indicator;
        uint8_t fu_header;
        uint8_t start_bit;
        uint8_t end_bit;
        uint8_t orig_nal_type;
        size_t frag_len;

        if ((payload_len < 2U) ||
            (rtp_payload_copy(p, rtp_header_len, fu, sizeof(fu)) < sizeof(fu)))
        {
            state->au_corrupted = 1U;
            state->assembling   = 0U;
            goto check_marker;
        }

        fu_indicator  = fu[0];
        fu_header     = fu[1];
        start_bit     = (uint8_t)((fu_header >> 7) & 0x01U);
        end_bit       = (uint8_t)((fu_header >> 6) & 0x01U);
        orig_nal_type = H264_NAL_TYPE(fu_header);
        frag_len      = payload_len - sizeof(fu);

        if (start_bit != 0U)
        {
            uint8_t nal_hdr = (uint8_t)((fu_indicator & H264_NAL_F_NRI_MASK) | orig_nal_type);

            if ((state->au_corrupted != 0U) ||
                ((state->au_len + H264_START_CODE_LEN + 1U + frag_len) > MAX_NALU_SIZE))
            {
                state->au_corrupted = 1U;
                state->assembling   = 0U;
                goto check_marker;
            }

            state->fu_start_off = state->au_len;
            h264_write_start_code(state->buf + state->au_len);
            state->au_len += H264_START_CODE_LEN;
            state->buf[state->au_len++] = nal_hdr;

            if ((frag_len > 0U) &&
                (rtp_payload_copy(p, rtp_header_len + sizeof(fu), state->buf + state->au_len, frag_len) < frag_len))
            {
                state->au_corrupted = 1U;
                state->assembling   = 0U;
                goto check_marker;
            }

            state->au_len    += frag_len;
            state->assembling = (end_bit != 0U) ? 0U : 1U;
        }
        else if ((state->assembling != 0U) && (state->au_corrupted == 0U))
        {
            if (((state->au_len + frag_len) > MAX_NALU_SIZE) ||
                ((frag_len > 0U) &&
                 (rtp_payload_copy(p, rtp_header_len + sizeof(fu), state->buf + state->au_len, frag_len) < frag_len)))
            {
                state->au_corrupted = 1U;
                state->assembling   = 0U;
                goto check_marker;
            }

            state->au_len += frag_len;
            if (end_bit != 0U)
            {
                state->assembling = 0U;
            }
        }
        else
        {
            state->au_corrupted = 1U;
            state->assembling   = 0U;
        }
    }
    else if (nal_type == H264_RTP_STAP_A)
    {
        size_t pos = 1U;

        if (state->assembling != 0U)
        {
            state->au_corrupted = 1U;
            state->assembling   = 0U;
        }

        while (((pos + 2U) <= payload_len) && ctx->running && (state->au_corrupted == 0U))
        {
            uint8_t size_hdr[2];
            uint16_t nalu_size;

            if (rtp_payload_copy(p, rtp_header_len + pos, size_hdr, 2U) < 2U)
            {
                state->au_corrupted = 1U;
                break;
            }

            nalu_size = (uint16_t)(((uint16_t)size_hdr[0] << 8) | (uint16_t)size_hdr[1]);
            pos += 2U;

            if ((nalu_size == 0U) ||
                ((pos + (size_t)nalu_size) > payload_len) ||
                ((state->au_len + H264_START_CODE_LEN + (size_t)nalu_size) > MAX_NALU_SIZE))
            {
                state->au_corrupted = 1U;
                break;
            }

            h264_write_start_code(state->buf + state->au_len);
            state->au_len += H264_START_CODE_LEN;

            if (rtp_payload_copy(p, rtp_header_len + pos, state->buf + state->au_len, (size_t)nalu_size) < (size_t)nalu_size)
            {
                state->au_corrupted = 1U;
                break;
            }

            state->au_len += (size_t)nalu_size;
            pos += (size_t)nalu_size;
        }
    }
    else if ((nal_type >= 1U) && (nal_type <= 23U))
    {
        if (state->assembling != 0U)
        {
            state->au_corrupted = 1U;
            state->assembling   = 0U;
        }

        if (state->au_corrupted == 0U)
        {
            if (((state->au_len + H264_START_CODE_LEN + payload_len) > MAX_NALU_SIZE) ||
                (rtp_payload_copy(p, rtp_header_len, state->buf + state->au_len + H264_START_CODE_LEN, payload_len) < payload_len))
            {
                state->au_corrupted = 1U;
                goto check_marker;
            }

            h264_write_start_code(state->buf + state->au_len);
            state->au_len += H264_START_CODE_LEN + payload_len;
        }
    }

check_marker:
    if (marker != 0U)
    {
        h264_state_flush_au(state);
    }
}

#endif /* defined(NU_PKG_USING_MULTIMEDIA_DEMO) */

/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(NU_PKG_USING_MULTIMEDIA_DEMO)

#include "librtp.h"

#undef LOG_TAG
#define LOG_TAG                 "mm.rtp"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define RTP_RX_TIMEOUT_MS       (100)
#define RTP_RX_BUF_SIZE         (16384U)
#define RTP_SOCK_RCVBUF_BYTES   (256 * 1024)
#define RTP_VIDEO_THREAD_STACK  (32768U)
#define RTP_AUDIO_THREAD_STACK  (16384U)
#define RTP_WORKER_PRIO         (12U)
#define RTP_WORKER_TIMESLICE    (10U)

static int rtp_set_recv_timeout(int fd, int timeout_ms)
{
#if LWIP_SO_SNDRCVTIMEO_NONSTANDARD
    int tv_ms = timeout_ms;
    return lwip_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv_ms, (socklen_t)sizeof(tv_ms));
#else
    struct timeval tv;

    tv.tv_sec  = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    return lwip_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, (socklen_t)sizeof(tv));
#endif
}

size_t rtp_payload_copy(const struct pbuf *p, size_t offset, uint8_t *dst, size_t dst_max)
{
    size_t copied    = 0U;
    size_t remaining = dst_max;
    const struct pbuf *q = p;
    size_t pos       = 0U;

    if ((p == RT_NULL) || (dst == RT_NULL) || (dst_max == 0U))
    {
        return 0U;
    }

    while ((q != RT_NULL) && (remaining > 0U))
    {
        if (offset < (pos + (size_t)q->len))
        {
            size_t start_in_q = (offset > pos) ? (offset - pos) : 0U;
            size_t can_copy   = (size_t)q->len - start_in_q;

            if (can_copy > remaining)
            {
                can_copy = remaining;
            }

            rt_memcpy(dst + copied, (const uint8_t *)q->payload + start_in_q, can_copy);

            copied    += can_copy;
            remaining -= can_copy;
            offset    += can_copy;
        }

        pos += (size_t)q->len;
        q    = q->next;
    }

    return copied;
}

static void rtp_process_datagram(rtp_ctx_t *ctx, struct pbuf *p)
{
    rtp_header_t rtp_header;
    size_t rtp_header_len;
    size_t total_len;
    size_t payload_len;

    if ((p == RT_NULL) || (ctx == RT_NULL) || ((size_t)p->tot_len < RTP_FIXED_HEADER_LEN))
    {
        return;
    }

    if (rtp_payload_copy(p, 0U, (uint8_t *)&rtp_header, RTP_FIXED_HEADER_LEN) < RTP_FIXED_HEADER_LEN)
    {
        return;
    }

    if (RTP_HDR_VERSION(&rtp_header) != 2U)
    {
        return;
    }

    total_len      = (size_t)p->tot_len;
    rtp_header_len = RTP_FIXED_HEADER_LEN + ((size_t)RTP_HDR_CC(&rtp_header) * 4U);

    if (RTP_HDR_EXTENSION(&rtp_header) != 0U)
    {
        uint8_t ext_header[4];
        uint16_t ext_len_words;

        if ((total_len < (rtp_header_len + 4U)) ||
            (rtp_payload_copy(p, rtp_header_len, ext_header, 4U) < 4U))
        {
            return;
        }

        ext_len_words   = (uint16_t)(((uint16_t)ext_header[2] << 8) | (uint16_t)ext_header[3]);
        rtp_header_len += 4U + ((size_t)ext_len_words * 4U);
    }

    if (RTP_HDR_PADDING(&rtp_header) != 0U)
    {
        uint8_t pad_len = 0U;

        if ((total_len <= rtp_header_len) ||
            (rtp_payload_copy(p, total_len - 1U, &pad_len, 1U) < 1U) ||
            (pad_len == 0U) ||
            ((size_t)pad_len >= (total_len - rtp_header_len)))
        {
            return;
        }

        total_len -= (size_t)pad_len;
    }

    if (total_len <= rtp_header_len)
    {
        return;
    }

    payload_len = total_len - rtp_header_len;

    switch (RTP_HDR_PT(&rtp_header))
    {
    case RTP_PT_H264:
        rtp_h264_process(ctx, p, &rtp_header, rtp_header_len, payload_len);
        break;

    case RTP_PT_PCMU:
    case RTP_PT_PCMA:
        rtp_g711_process(ctx, p, &rtp_header, rtp_header_len, payload_len);
        break;

    default:
        break;
    }
}

static void rtp_worker_entry(void *parameter)
{
    rtp_ctx_t *ctx = (rtp_ctx_t *)parameter;

    if (ctx == RT_NULL)
    {
        return;
    }

    while (ctx->running)
    {
        struct pbuf pkt_pbuf;
        ssize_t rx_len;

        rx_len = lwip_recvfrom(ctx->sock_fd,
                               ctx->rx_buf,
                               RTP_RX_BUF_SIZE,
                               0,
                               RT_NULL,
                               RT_NULL);
        if (!ctx->running)
        {
            break;
        }

        if (rx_len < (ssize_t)RTP_FIXED_HEADER_LEN)
        {
            continue;
        }

        if (rx_len > 0xFFFF)
        {
            rx_len = 0xFFFF;
        }

        rt_memset(&pkt_pbuf, 0, sizeof(pkt_pbuf));
        pkt_pbuf.next    = RT_NULL;
        pkt_pbuf.payload = ctx->rx_buf;
        pkt_pbuf.tot_len = (u16_t)rx_len;
        pkt_pbuf.len     = (u16_t)rx_len;

        rtp_process_datagram(ctx, &pkt_pbuf);
    }

    if (ctx->done_sem != RT_NULL)
    {
        (void)rt_sem_release(ctx->done_sem);
    }
}

static rtp_ctx_t *rtp_open_internal(uint16_t port, rtp_payload_type_t pt, const char *mcast_ip)
{
    struct sockaddr_in bind_addr;
    char obj_name[RT_NAME_MAX];
    rtp_ctx_t *ctx;
    rt_uint32_t stack_size;
    int opt_on = 1;

    ctx = (rtp_ctx_t *)rt_malloc(sizeof(rtp_ctx_t));
    if (ctx == RT_NULL)
    {
        LOG_E("RTP context allocation failed");
        return RT_NULL;
    }
    rt_memset(ctx, 0, sizeof(rtp_ctx_t));
    ctx->sock_fd      = -1;
    ctx->payload_type = pt;
    ctx->port         = port;

    ctx->rx_buf = (uint8_t *)rt_malloc(RTP_RX_BUF_SIZE);
    if (ctx->rx_buf == RT_NULL)
    {
        LOG_E("RTP packet buffer allocation failed on port %u", (unsigned int)port);
        rtp_fini(ctx);
        return RT_NULL;
    }

    rt_snprintf(obj_name, sizeof(obj_name), "rtps_%u", (unsigned int)port);
    ctx->done_sem = rt_sem_create(obj_name, 0, RT_IPC_FLAG_FIFO);
    if (ctx->done_sem == RT_NULL)
    {
        LOG_E("RTP semaphore creation failed on port %u", (unsigned int)port);
        rtp_fini(ctx);
        return RT_NULL;
    }

    ctx->sock_fd = lwip_socket(AF_INET, SOCK_DGRAM, 0);
    if (ctx->sock_fd < 0)
    {
        LOG_E("lwip_socket(SOCK_DGRAM) failed on port %u", (unsigned int)port);
        rtp_fini(ctx);
        return RT_NULL;
    }

#if SO_REUSE
    (void)lwip_setsockopt(ctx->sock_fd, SOL_SOCKET, SO_REUSEADDR, &opt_on, (socklen_t)sizeof(opt_on));
#endif
    (void)lwip_setsockopt(ctx->sock_fd, SOL_SOCKET, SO_BROADCAST, &opt_on, (socklen_t)sizeof(opt_on));

#if LWIP_SO_RCVBUF
    {
        int rcvbuf = RTP_SOCK_RCVBUF_BYTES;
        (void)lwip_setsockopt(ctx->sock_fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, (socklen_t)sizeof(rcvbuf));
    }
#endif

    if (rtp_set_recv_timeout(ctx->sock_fd, RTP_RX_TIMEOUT_MS) < 0)
    {
        LOG_E("Failed to set SO_RCVTIMEO on UDP port %u", (unsigned int)port);
        rtp_fini(ctx);
        return RT_NULL;
    }

    rt_memset(&bind_addr, 0, sizeof(bind_addr));
    bind_addr.sin_family      = AF_INET;
    bind_addr.sin_port        = htons(port);
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (lwip_bind(ctx->sock_fd, (struct sockaddr *)&bind_addr, (socklen_t)sizeof(bind_addr)) < 0)
    {
        LOG_E("lwip_bind() failed on port %u", (unsigned int)port);
        rtp_fini(ctx);
        return RT_NULL;
    }

    if (mcast_ip != RT_NULL)
    {
        if ((ipaddr_aton(mcast_ip, &ctx->mcast_addr) == 0) || !ip_addr_ismulticast(&ctx->mcast_addr))
        {
            LOG_E("Invalid multicast IP address: %s", mcast_ip);
            rtp_fini(ctx);
            return RT_NULL;
        }

        if (netif_default == RT_NULL)
        {
            LOG_E("No default netif available to join multicast %s", mcast_ip);
            rtp_fini(ctx);
            return RT_NULL;
        }

#if LWIP_IGMP
        {
            struct ip_mreq mreq;

            ctx->mcast_if_addr = netif_default->ip_addr;
            inet_addr_from_ip4addr(&mreq.imr_multiaddr, ip_2_ip4(&ctx->mcast_addr));
            inet_addr_from_ip4addr(&mreq.imr_interface, ip_2_ip4(&ctx->mcast_if_addr));

            if (lwip_setsockopt(ctx->sock_fd,
                                IPPROTO_IP,
                                IP_ADD_MEMBERSHIP,
                                &mreq,
                                (socklen_t)sizeof(mreq)) < 0)
            {
                LOG_E("IP_ADD_MEMBERSHIP(%s) failed on port %u", mcast_ip, (unsigned int)port);
                rtp_fini(ctx);
                return RT_NULL;
            }
            ctx->mcast_joined = RT_TRUE;
        }
#else
        LOG_W("LWIP_IGMP is disabled; multicast group join skipped");
#endif
    }

    ctx->running = RT_TRUE;
    stack_size   = ((pt == RTP_PT_PCMU) || (pt == RTP_PT_PCMA))
                   ? RTP_AUDIO_THREAD_STACK
                   : RTP_VIDEO_THREAD_STACK;

    rt_snprintf(obj_name, sizeof(obj_name), "rtp_%u", (unsigned int)port);
    ctx->worker_tid = rt_thread_create(obj_name,
                                       rtp_worker_entry,
                                       ctx,
                                       stack_size,
                                       RTP_WORKER_PRIO,
                                       RTP_WORKER_TIMESLICE);
    if (ctx->worker_tid == RT_NULL)
    {
        ctx->running = RT_FALSE;
        LOG_E("Failed to spawn RTP worker thread on port %u", (unsigned int)port);
        rtp_fini(ctx);
        return RT_NULL;
    }

    (void)rt_thread_startup(ctx->worker_tid);
    LOG_I("Initialized on port %u for payload type %d", (unsigned int)port, (int)pt);
    return ctx;
}

rtp_ctx_t *rtp_init(uint16_t port, rtp_payload_type_t pt)
{
    return rtp_open_internal(port, pt, RT_NULL);
}

rtp_ctx_t *rtp_init_multicast(uint16_t port, rtp_payload_type_t pt, const char *mcast_ip)
{
    return rtp_open_internal(port, pt, mcast_ip);
}

void rtp_fini(rtp_ctx_t *ctx)
{
    if (ctx == RT_NULL)
    {
        return;
    }

    if (ctx->worker_tid != RT_NULL)
    {
        ctx->running = RT_FALSE;
        if (ctx->done_sem != RT_NULL)
        {
            (void)rt_sem_take(ctx->done_sem, RT_WAITING_FOREVER);
        }
        ctx->worker_tid = RT_NULL;
    }

    if (ctx->sock_fd >= 0)
    {
#if LWIP_IGMP
        if (ctx->mcast_joined)
        {
            struct ip_mreq mreq;

            inet_addr_from_ip4addr(&mreq.imr_multiaddr, ip_2_ip4(&ctx->mcast_addr));
            inet_addr_from_ip4addr(&mreq.imr_interface, ip_2_ip4(&ctx->mcast_if_addr));
            (void)lwip_setsockopt(ctx->sock_fd,
                                  IPPROTO_IP,
                                  IP_DROP_MEMBERSHIP,
                                  &mreq,
                                  (socklen_t)sizeof(mreq));
            ctx->mcast_joined = RT_FALSE;
        }
#else
        ctx->mcast_joined = RT_FALSE;
#endif
        (void)lwip_close(ctx->sock_fd);
        ctx->sock_fd = -1;
    }

    if (ctx->done_sem != RT_NULL)
    {
        (void)rt_sem_delete(ctx->done_sem);
        ctx->done_sem = RT_NULL;
    }

    if ((ctx->priv_destroy != RT_NULL) && (ctx->private_data != RT_NULL))
    {
        ctx->priv_destroy(ctx->private_data);
        ctx->private_data = RT_NULL;
    }

    if (ctx->rx_buf != RT_NULL)
    {
        rt_free(ctx->rx_buf);
        ctx->rx_buf = RT_NULL;
    }

    rt_free(ctx);
}

#endif /* defined(NU_PKG_USING_MULTIMEDIA_DEMO) */

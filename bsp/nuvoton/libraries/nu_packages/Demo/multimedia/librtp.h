/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef _LIBRTP_H_
#define _LIBRTP_H_

#include <rtthread.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "lwip/err.h"
#include "lwip/inet.h"
#include "lwip/ip_addr.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/sockets.h"

typedef enum
{
    /* Static RTP Payload Types (RFC 3551) */
    RTP_PT_PCMU       = 0,   /* G.711 u-law */
    RTP_PT_GSM        = 3,
    RTP_PT_G723       = 4,
    RTP_PT_DVI4_8000  = 5,
    RTP_PT_DVI4_16000 = 6,
    RTP_PT_LPC        = 7,
    RTP_PT_PCMA       = 8,   /* G.711 A-law */
    RTP_PT_G722       = 9,
    RTP_PT_L16_STEREO = 10,
    RTP_PT_L16_MONO   = 11,
    RTP_PT_QCELP      = 12,
    RTP_PT_CN         = 13,
    RTP_PT_MPA        = 14,
    RTP_PT_G728       = 15,
    RTP_PT_DVI4_11025 = 16,
    RTP_PT_DVI4_22050 = 17,
    RTP_PT_G729       = 18,

    RTP_PT_CELB       = 25,
    RTP_PT_JPEG       = 26,
    RTP_PT_NV         = 28,
    RTP_PT_H261       = 31,
    RTP_PT_MPV        = 32,
    RTP_PT_MP2T       = 33,
    RTP_PT_H263       = 34,

    /* Dynamic RTP Payload Types (96-127) */
    RTP_PT_H264       = 96,
    RTP_PT_H265       = 97,
    RTP_PT_AAC        = 98,
    RTP_PT_OPUS       = 99,
    RTP_PT_VP8        = 100,
    RTP_PT_VP9        = 101
} rtp_payload_type_t;

/* Portable endian-independent 12-byte RTP fixed header (no C bitfields) */
typedef struct
{
    uint8_t flags;          /* [7:6]=V, [5]=P, [4]=X, [3:0]=CC */
    uint8_t m_pt;           /* [7]=M, [6:0]=PT */
    uint8_t seq[2];         /* Sequence number (network byte order) */
    uint8_t timestamp[4];   /* Timestamp (network byte order) */
    uint8_t ssrc[4];        /* SSRC identifier (network byte order) */
} rtp_header_t;

#define RTP_FIXED_HEADER_LEN        (12U)
#define RTP_HDR_VERSION(hdr)        (((uint8_t)((hdr)->flags) >> 6) & 0x03U)
#define RTP_HDR_PADDING(hdr)        (((uint8_t)((hdr)->flags) >> 5) & 0x01U)
#define RTP_HDR_EXTENSION(hdr)      (((uint8_t)((hdr)->flags) >> 4) & 0x01U)
#define RTP_HDR_CC(hdr)             ((uint8_t)((hdr)->flags) & 0x0FU)
#define RTP_HDR_MARKER(hdr)         (((uint8_t)((hdr)->m_pt) >> 7) & 0x01U)
#define RTP_HDR_PT(hdr)             ((uint8_t)((hdr)->m_pt) & 0x7FU)

typedef struct rtp_ctx
{
    rtp_payload_type_t payload_type;
    uint16_t           port;
    int                sock_fd;
    volatile rt_bool_t running;
    rt_thread_t        worker_tid;
    rt_sem_t           done_sem;
    uint8_t           *rx_buf;
    ip_addr_t          mcast_addr;
    ip_addr_t          mcast_if_addr;
    rt_bool_t          mcast_joined;
    void              *private_data;
    void             (*priv_destroy)(void *priv);
} rtp_ctx_t;

typedef struct
{
    int        ctrl_fd;
    int        cseq;
    uint16_t   base_rtp_port;
    char       url[256];
    char       session_id[64];
    rtp_ctx_t *rtp_video;
    rtp_ctx_t *rtp_audio;
} rtsp_session_t;

/* RTP common functions */
rtp_ctx_t *rtp_init(uint16_t port, rtp_payload_type_t pt);
rtp_ctx_t *rtp_init_multicast(uint16_t port, rtp_payload_type_t pt, const char *mcast_ip);
void rtp_fini(rtp_ctx_t *ctx);
size_t rtp_payload_copy(const struct pbuf *p, size_t offset, uint8_t *dst, size_t dst_max);

/* RTP payload processors */
void rtp_h264_process(rtp_ctx_t *ctx,
                      struct pbuf *p,
                      const rtp_header_t *rtp_header,
                      size_t rtp_header_len,
                      size_t payload_len);
void rtp_g711_process(rtp_ctx_t *ctx,
                      struct pbuf *p,
                      const rtp_header_t *rtp_header,
                      size_t rtp_header_len,
                      size_t payload_len);

/* RTSP session lifecycle */
rt_err_t rtsp_client_open(rtsp_session_t *sess, const char *ip, uint16_t base_rtp_port);
void rtsp_client_close(rtsp_session_t *sess);

#endif /* _LIBRTP_H_ */

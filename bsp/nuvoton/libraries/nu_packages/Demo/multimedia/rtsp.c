/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(NU_PKG_USING_MULTIMEDIA_DEMO)

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lwip/sockets.h"
#include "librtp.h"
#include "render.h"

#undef LOG_TAG
#define LOG_TAG                 "mm.rtsp"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define RTSP_PORT_DEFAULT       (554U)
#define RTSP_CONNECT_TIMEOUT_MS (3000)
#define RTSP_RX_TIMEOUT_MS      (3000)
#define RTSP_TX_TIMEOUT_MS      (3000)
#define RTSP_BUF_SIZE           (4096U)
#define RTSP_CMD_SIZE           (512U)
#define RTSP_URL_SIZE           (256U)

static int rtsp_set_sock_timeout(int fd, int optname, int timeout_ms)
{
#if LWIP_SO_SNDRCVTIMEO_NONSTANDARD
    int tv_ms = timeout_ms;
    return lwip_setsockopt(fd, SOL_SOCKET, optname, &tv_ms, (socklen_t)sizeof(tv_ms));
#else
    struct timeval tv;

    tv.tv_sec  = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    return lwip_setsockopt(fd, SOL_SOCKET, optname, &tv, (socklen_t)sizeof(tv));
#endif
}

static rt_err_t rtsp_connect_timeout(int fd, const struct sockaddr_in *addr, int timeout_ms)
{
    fd_set wfds;
    fd_set efds;
    struct timeval tv;
    int flags;
    int rc;
    int so_error = 0;
    socklen_t optlen = (socklen_t)sizeof(so_error);

    flags = lwip_fcntl(fd, F_GETFL, 0);
    if (flags < 0)
    {
        flags = 0;
    }

    if (lwip_fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)
    {
        return -RT_EIO;
    }

    rc = lwip_connect(fd, (const struct sockaddr *)addr, (socklen_t)sizeof(*addr));
    if (rc < 0)
    {
        int err = errno;

        if ((err != EINPROGRESS) && (err != EWOULDBLOCK) && (err != EALREADY))
        {
            (void)lwip_fcntl(fd, F_SETFL, flags & (~O_NONBLOCK));
            return -RT_EIO;
        }

        FD_ZERO(&wfds);
        FD_ZERO(&efds);
        FD_SET(fd, &wfds);
        FD_SET(fd, &efds);

        tv.tv_sec  = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;

        rc = lwip_select(fd + 1, RT_NULL, &wfds, &efds, &tv);
        if (rc == 0)
        {
            (void)lwip_fcntl(fd, F_SETFL, flags & (~O_NONBLOCK));
            return -RT_ETIMEOUT;
        }
        if (rc < 0)
        {
            (void)lwip_fcntl(fd, F_SETFL, flags & (~O_NONBLOCK));
            return -RT_EIO;
        }

        if ((lwip_getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &optlen) < 0) ||
            (so_error != 0))
        {
            (void)lwip_fcntl(fd, F_SETFL, flags & (~O_NONBLOCK));
            return -RT_EIO;
        }
    }

    (void)lwip_fcntl(fd, F_SETFL, flags & (~O_NONBLOCK));
    return RT_EOK;
}

static rt_bool_t rtsp_strncase_eq(const char *a, const char *b, size_t n)
{
    size_t i;

    for (i = 0U; i < n; i++)
    {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];

        if ((ca == '\0') || (cb == '\0'))
        {
            return (ca == cb) ? RT_TRUE : RT_FALSE;
        }
        if ((ca >= 'A') && (ca <= 'Z'))
        {
            ca = (unsigned char)(ca + ('a' - 'A'));
        }
        if ((cb >= 'A') && (cb <= 'Z'))
        {
            cb = (unsigned char)(cb + ('a' - 'A'));
        }
        if (ca != cb)
        {
            return RT_FALSE;
        }
    }

    return RT_TRUE;
}

static size_t rtsp_parse_content_length(const char *hdr, size_t hdr_len)
{
    const char *cur = hdr;
    const char *end = hdr + hdr_len;

    while (cur < end)
    {
        const char *line_end = strchr(cur, '\n');

        if ((line_end == RT_NULL) || (line_end > end))
        {
            line_end = end;
        }

        if (((size_t)(line_end - cur) >= 15U) &&
            rtsp_strncase_eq(cur, "Content-Length:", 15U))
        {
            const char *val = cur + 15;
            unsigned long parsed = 0UL;

            while ((val < line_end) && ((*val == ' ') || (*val == '\t')))
            {
                val++;
            }

            while ((val < line_end) && (*val >= '0') && (*val <= '9'))
            {
                parsed = (parsed * 10UL) + (unsigned long)(*val - '0');
                val++;
            }

            return (size_t)parsed;
        }

        if (line_end >= end)
        {
            break;
        }
        cur = line_end + 1;
    }

    return 0U;
}

static rt_err_t rtsp_check_status(const char *resp)
{
    int code = 0;

    if (sscanf(resp, "%*s %d", &code) != 1)
    {
        return -RT_EIO;
    }

    if ((code >= 200) && (code < 300))
    {
        return RT_EOK;
    }

    LOG_E("RTSP server returned status %d", code);
    return -RT_ERROR;
}

static uint16_t rtsp_parse_server_rtp_port(const char *resp)
{
    const char *p;
    unsigned long port = 0UL;

    if (resp == RT_NULL)
    {
        return 0U;
    }

    p = strstr(resp, "server_port=");
    if (p == RT_NULL)
    {
        return 0U;
    }

    p += 12; /* strlen("server_port=") */
    while ((*p >= '0') && (*p <= '9'))
    {
        port = (port * 10UL) + (unsigned long)(*p - '0');
        if (port > 65535UL)
        {
            return 0U;
        }
        p++;
    }

    return (uint16_t)port;
}

static void rtsp_udp_punch(const rtp_ctx_t *rtp, const char *server_ip, uint16_t server_port)
{
    static const uint8_t punch_pkt[RTP_FIXED_HEADER_LEN] = { 0x80U };
    struct sockaddr_in dst;

    if ((rtp == RT_NULL) || (rtp->sock_fd < 0) || (server_ip == RT_NULL) || (server_port == 0U))
    {
        return;
    }

    rt_memset(&dst, 0, sizeof(dst));
    dst.sin_family      = AF_INET;
    dst.sin_port        = htons(server_port);
    dst.sin_addr.s_addr = inet_addr(server_ip);

    (void)lwip_sendto(rtp->sock_fd,
                      punch_pkt,
                      sizeof(punch_pkt),
                      0,
                      (const struct sockaddr *)&dst,
                      (socklen_t)sizeof(dst));
}

static void rtsp_parse_session_id(const char *resp, char *out, size_t out_size)
{
    const char *p = strstr(resp, "Session:");
    size_t i      = 0U;

    if (p == RT_NULL)
    {
        p = strstr(resp, "session:");
    }
    if ((p == RT_NULL) || (out == RT_NULL) || (out_size == 0U))
    {
        return;
    }

    p += 8; /* strlen("Session:") */
    while (*p == ' ')
    {
        p++;
    }

    while ((*p != '\0') && (*p != ';') && (*p != '\r') && (*p != '\n') && ((i + 1U) < out_size))
    {
        out[i++] = *p++;
    }
    out[i] = '\0';
}

static int rtsp_send_cmd(int fd, const char *cmd)
{
    if ((fd < 0) || (cmd == RT_NULL))
    {
        return -1;
    }

    return lwip_write(fd, cmd, strlen(cmd));
}

static int rtsp_recv_resp(int fd, char *buf, size_t size, int timeout_ms)
{
    rt_tick_t start_tick;
    rt_tick_t timeout_ticks;
    size_t total_read     = 0U;
    size_t expected_total = 0U;
    rt_bool_t hdr_done    = RT_FALSE;

    if ((fd < 0) || (buf == RT_NULL) || (size < 2U) || (timeout_ms <= 0))
    {
        return -1;
    }

    rt_memset(buf, 0, size);
    start_tick    = rt_tick_get();
    timeout_ticks = rt_tick_from_millisecond(timeout_ms);

    while (total_read < (size - 1U))
    {
        fd_set rfds;
        struct timeval tv;
        rt_tick_t elapsed = rt_tick_get() - start_tick;
        size_t max_chunk;
        int rem_ms;
        int n;

        if (elapsed >= timeout_ticks)
        {
            break;
        }

        rem_ms = (int)(((timeout_ticks - elapsed) * 1000U) / RT_TICK_PER_SECOND);
        if (rem_ms <= 0)
        {
            rem_ms = 1;
        }

        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);
        tv.tv_sec  = rem_ms / 1000;
        tv.tv_usec = (rem_ms % 1000) * 1000;

        if (lwip_select(fd + 1, &rfds, RT_NULL, RT_NULL, &tv) <= 0)
        {
            break;
        }

        max_chunk = (size - 1U) - total_read;
        if (hdr_done && (expected_total > total_read) && ((expected_total - total_read) < max_chunk))
        {
            max_chunk = expected_total - total_read;
        }

        n = (int)lwip_read(fd, buf + total_read, max_chunk);
        if (n <= 0)
        {
            break;
        }

        total_read     += (size_t)n;
        buf[total_read] = '\0';

        if (!hdr_done)
        {
            const char *hdr_end = strstr(buf, "\r\n\r\n");

            if (hdr_end != RT_NULL)
            {
                size_t hdr_len     = (size_t)((hdr_end - buf) + 4);
                size_t content_len = rtsp_parse_content_length(buf, hdr_len);

                hdr_done       = RT_TRUE;
                expected_total = hdr_len + content_len;
                if (expected_total > (size - 1U))
                {
                    expected_total = size - 1U;
                }
            }
        }

        if (hdr_done && (total_read >= expected_total))
        {
            return (int)total_read;
        }
    }

    if (hdr_done && (total_read >= expected_total))
    {
        return (int)total_read;
    }

    return -1;
}

static int rtsp_b64_val(char c)
{
    if ((c >= 'A') && (c <= 'Z'))
    {
        return (int)(c - 'A');
    }
    if ((c >= 'a') && (c <= 'z'))
    {
        return (int)(c - 'a') + 26;
    }
    if ((c >= '0') && (c <= '9'))
    {
        return (int)(c - '0') + 52;
    }
    if (c == '+')
    {
        return 62;
    }
    if (c == '/')
    {
        return 63;
    }
    return -1;
}

static size_t rtsp_b64_decode(const char *src, size_t src_len, uint8_t *dst, size_t dst_max)
{
    size_t out = 0U;
    uint32_t acc = 0U;
    int bits = 0;
    size_t i;

    for (i = 0U; i < src_len; i++)
    {
        char c = src[i];
        int v;

        if (c == '=')
        {
            break;
        }
        v = rtsp_b64_val(c);
        if (v < 0)
        {
            continue;
        }

        acc  = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            if (out >= dst_max)
            {
                return 0U;
            }
            dst[out++] = (uint8_t)((acc >> bits) & 0xFFU);
        }
    }

    return out;
}

static void rtsp_feed_sdp_sprop(const char *fmtp_line)
{
    const char *p = strstr(fmtp_line, "sprop-parameter-sets=");

    if (p == RT_NULL)
    {
        return;
    }

    p += 21; /* strlen("sprop-parameter-sets=") */
    while ((*p != '\0') && (*p != ';') && (*p != ' ') && (*p != '\r') && (*p != '\n'))
    {
        const char *seg_start = p;
        uint8_t nalu_buf[256];
        size_t dec_len;

        while ((*p != '\0') && (*p != ',') && (*p != ';') && (*p != ' ') && (*p != '\r') && (*p != '\n'))
        {
            p++;
        }

        if (p > seg_start)
        {
            nalu_buf[0] = 0x00U;
            nalu_buf[1] = 0x00U;
            nalu_buf[2] = 0x00U;
            nalu_buf[3] = 0x01U;
            dec_len = rtsp_b64_decode(seg_start,
                                      (size_t)(p - seg_start),
                                      nalu_buf + 4U,
                                      sizeof(nalu_buf) - 4U);
            if (dec_len > 0U)
            {
                h264_nalu_received(nalu_buf, 4U + dec_len);
            }
        }

        if (*p == ',')
        {
            p++;
        }
    }
}

static void rtsp_parse_sdp_tracks(const char *sdp,
                                  const char *base_url,
                                  char *track_url_video,
                                  char *track_url_audio)
{
    const char *line     = sdp;
    int current_is_video = 0;
    int current_is_audio = 0;

    while ((line != RT_NULL) && (*line != '\0'))
    {
        const char *next = strchr(line, '\n');
        size_t len       = (next != RT_NULL) ? (size_t)(next - line) : strlen(line);
        char buf[256];
        char *cr;

        if (len >= sizeof(buf))
        {
            len = sizeof(buf) - 1U;
        }
        rt_memcpy(buf, line, len);
        buf[len] = '\0';

        cr = strchr(buf, '\r');
        if (cr != RT_NULL)
        {
            *cr = '\0';
        }

        if (strncmp(buf, "m=video", 7U) == 0)
        {
            current_is_video = 1;
            current_is_audio = 0;
        }
        else if (strncmp(buf, "m=audio", 7U) == 0)
        {
            current_is_video = 0;
            current_is_audio = 1;
        }
        else if ((current_is_video != 0) && (strncmp(buf, "a=fmtp:", 7U) == 0))
        {
            rtsp_feed_sdp_sprop(buf + 7);
        }
        else if (strncmp(buf, "a=control:", 10U) == 0)
        {
            const char *ctrl = buf + 10;
            char *dest       = RT_NULL;

            if (current_is_video != 0)
            {
                dest = track_url_video;
            }
            else if (current_is_audio != 0)
            {
                dest = track_url_audio;
            }

            if ((dest != RT_NULL) && (strcmp(ctrl, "*") != 0))
            {
                if (strncmp(ctrl, "rtsp://", 7U) == 0)
                {
                    rt_strncpy(dest, ctrl, RTSP_URL_SIZE - 1U);
                    dest[RTSP_URL_SIZE - 1U] = '\0';
                }
                else
                {
                    size_t base_len = strlen(base_url);
                    const char *sep = ((base_len > 0U) && (base_url[base_len - 1U] == '/')) ? "" : "/";
                    rt_snprintf(dest, RTSP_URL_SIZE, "%s%s%s", base_url, sep, ctrl);
                }
            }
        }

        line = (next != RT_NULL) ? (next + 1) : RT_NULL;
    }
}

void rtsp_client_close(rtsp_session_t *sess)
{
    if (sess == RT_NULL)
    {
        return;
    }

    if (sess->ctrl_fd >= 0)
    {
        if ((sess->session_id[0] != '\0') && (sess->url[0] != '\0'))
        {
            char cmd[RTSP_CMD_SIZE];
            rt_snprintf(cmd,
                        sizeof(cmd),
                        "TEARDOWN %s RTSP/1.0\r\n"
                        "CSeq: %d\r\n"
                        "Session: %s\r\n\r\n",
                        sess->url,
                        sess->cseq++,
                        sess->session_id);
            (void)rtsp_send_cmd(sess->ctrl_fd, cmd);
        }

        (void)lwip_close(sess->ctrl_fd);
        sess->ctrl_fd = -1;
    }

    if (sess->rtp_video != RT_NULL)
    {
        rtp_fini(sess->rtp_video);
        sess->rtp_video = RT_NULL;
    }

    if (sess->rtp_audio != RT_NULL)
    {
        rtp_fini(sess->rtp_audio);
        sess->rtp_audio = RT_NULL;
    }

    sess->session_id[0] = '\0';
    sess->url[0]        = '\0';
}

rt_err_t rtsp_client_open(rtsp_session_t *sess, const char *ip, uint16_t base_rtp_port)
{
    struct sockaddr_in addr;
    char cmd[RTSP_CMD_SIZE];
    char track_url_video[RTSP_URL_SIZE];
    char track_url_audio[RTSP_URL_SIZE];
    char *buf     = RT_NULL;
    rt_err_t ret  = -RT_ERROR;

    if ((sess == RT_NULL) || (ip == RT_NULL) || (base_rtp_port == 0U) || (base_rtp_port > 65531U))
    {
        LOG_E("Invalid RTSP client parameters");
        return -RT_EINVAL;
    }

    rt_memset(sess, 0, sizeof(*sess));
    sess->ctrl_fd       = -1;
    sess->cseq          = 1;
    sess->base_rtp_port = base_rtp_port;

    rt_memset(track_url_video, 0, sizeof(track_url_video));
    rt_memset(track_url_audio, 0, sizeof(track_url_audio));

    buf = (char *)rt_malloc(RTSP_BUF_SIZE);
    if (buf == RT_NULL)
    {
        LOG_E("RTSP RX buffer allocation failed");
        return -RT_ENOMEM;
    }

    rt_snprintf(sess->url, sizeof(sess->url), "rtsp://%s", ip);

    sess->ctrl_fd = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (sess->ctrl_fd < 0)
    {
        LOG_E("RTSP socket creation failed");
        ret = -RT_EIO;
        goto fail;
    }

    (void)rtsp_set_sock_timeout(sess->ctrl_fd, SO_RCVTIMEO, RTSP_RX_TIMEOUT_MS);
    (void)rtsp_set_sock_timeout(sess->ctrl_fd, SO_SNDTIMEO, RTSP_TX_TIMEOUT_MS);

    rt_memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(RTSP_PORT_DEFAULT);
    addr.sin_addr.s_addr = inet_addr(ip);

    ret = rtsp_connect_timeout(sess->ctrl_fd, &addr, RTSP_CONNECT_TIMEOUT_MS);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to connect to RTSP server %s:%u (%d)",
              ip,
              (unsigned int)RTSP_PORT_DEFAULT,
              (int)ret);
        goto fail;
    }

    /* OPTIONS */
    rt_snprintf(cmd,
                sizeof(cmd),
                "OPTIONS %s RTSP/1.0\r\n"
                "CSeq: %d\r\n\r\n",
                sess->url,
                sess->cseq++);
    if ((rtsp_send_cmd(sess->ctrl_fd, cmd) < 0) ||
        (rtsp_recv_resp(sess->ctrl_fd, buf, RTSP_BUF_SIZE, RTSP_RX_TIMEOUT_MS) <= 0) ||
        (rtsp_check_status(buf) != RT_EOK))
    {
        ret = -RT_EIO;
        goto fail;
    }

    /* DESCRIBE */
    rt_snprintf(cmd,
                sizeof(cmd),
                "DESCRIBE %s RTSP/1.0\r\n"
                "CSeq: %d\r\n"
                "Accept: application/sdp\r\n\r\n",
                sess->url,
                sess->cseq++);
    if ((rtsp_send_cmd(sess->ctrl_fd, cmd) < 0) ||
        (rtsp_recv_resp(sess->ctrl_fd, buf, RTSP_BUF_SIZE, RTSP_RX_TIMEOUT_MS) <= 0) ||
        (rtsp_check_status(buf) != RT_EOK))
    {
        ret = -RT_EIO;
        goto fail;
    }

    rtsp_parse_sdp_tracks(buf, sess->url, track_url_video, track_url_audio);
    if ((track_url_video[0] == '\0') && (track_url_audio[0] == '\0'))
    {
        LOG_E("No supported video/audio tracks found in SDP");
        ret = -RT_ENOSYS;
        goto fail;
    }

    if (track_url_video[0] != '\0')
    {
        LOG_I("Video track: %s", track_url_video);
    }
    if (track_url_audio[0] != '\0')
    {
        LOG_I("Audio track: %s", track_url_audio);
    }

    /* SETUP Video */
    if (track_url_video[0] != '\0')
    {
        char session_hdr[96];

        session_hdr[0] = '\0';
        if (sess->session_id[0] != '\0')
        {
            rt_snprintf(session_hdr, sizeof(session_hdr), "Session: %s\r\n", sess->session_id);
        }

        sess->rtp_video = rtp_init(base_rtp_port, RTP_PT_H264);
        if (sess->rtp_video == RT_NULL)
        {
            LOG_E("RTP video port %u init failed", (unsigned int)base_rtp_port);
            ret = -RT_EIO;
            goto fail;
        }

        rt_snprintf(cmd,
                    sizeof(cmd),
                    "SETUP %s RTSP/1.0\r\n"
                    "CSeq: %d\r\n"
                    "%s"
                    "Transport: RTP/AVP;unicast;client_port=%u-%u\r\n\r\n",
                    track_url_video,
                    sess->cseq++,
                    session_hdr,
                    (unsigned int)base_rtp_port,
                    (unsigned int)(base_rtp_port + 1U));

        if ((rtsp_send_cmd(sess->ctrl_fd, cmd) < 0) ||
            (rtsp_recv_resp(sess->ctrl_fd, buf, RTSP_BUF_SIZE, RTSP_RX_TIMEOUT_MS) <= 0) ||
            (rtsp_check_status(buf) != RT_EOK))
        {
            ret = -RT_EIO;
            goto fail;
        }

        if (sess->session_id[0] == '\0')
        {
            rtsp_parse_session_id(buf, sess->session_id, sizeof(sess->session_id));
        }

        rtsp_udp_punch(sess->rtp_video, ip, rtsp_parse_server_rtp_port(buf));
    }

    /* SETUP Audio */
    if (track_url_audio[0] != '\0')
    {
        char session_hdr[96];

        session_hdr[0] = '\0';
        if (sess->session_id[0] != '\0')
        {
            rt_snprintf(session_hdr, sizeof(session_hdr), "Session: %s\r\n", sess->session_id);
        }

        sess->rtp_audio = rtp_init((uint16_t)(base_rtp_port + 2U), RTP_PT_PCMA);
        if (sess->rtp_audio == RT_NULL)
        {
            LOG_E("RTP audio port %u init failed", (unsigned int)(base_rtp_port + 2U));
            ret = -RT_EIO;
            goto fail;
        }

        rt_snprintf(cmd,
                    sizeof(cmd),
                    "SETUP %s RTSP/1.0\r\n"
                    "CSeq: %d\r\n"
                    "%s"
                    "Transport: RTP/AVP;unicast;client_port=%u-%u\r\n\r\n",
                    track_url_audio,
                    sess->cseq++,
                    session_hdr,
                    (unsigned int)(base_rtp_port + 2U),
                    (unsigned int)(base_rtp_port + 3U));

        if ((rtsp_send_cmd(sess->ctrl_fd, cmd) < 0) ||
            (rtsp_recv_resp(sess->ctrl_fd, buf, RTSP_BUF_SIZE, RTSP_RX_TIMEOUT_MS) <= 0) ||
            (rtsp_check_status(buf) != RT_EOK))
        {
            ret = -RT_EIO;
            goto fail;
        }

        if (sess->session_id[0] == '\0')
        {
            rtsp_parse_session_id(buf, sess->session_id, sizeof(sess->session_id));
        }

        rtsp_udp_punch(sess->rtp_audio, ip, rtsp_parse_server_rtp_port(buf));
    }

    if (sess->session_id[0] == '\0')
    {
        LOG_E("Failed to acquire RTSP Session ID");
        ret = -RT_ERROR;
        goto fail;
    }

    /* PLAY */
    rt_snprintf(cmd,
                sizeof(cmd),
                "PLAY %s RTSP/1.0\r\n"
                "CSeq: %d\r\n"
                "Session: %s\r\n"
                "Range: npt=0.000-\r\n\r\n",
                sess->url,
                sess->cseq++,
                sess->session_id);

    if ((rtsp_send_cmd(sess->ctrl_fd, cmd) < 0) ||
        (rtsp_recv_resp(sess->ctrl_fd, buf, RTSP_BUF_SIZE, RTSP_RX_TIMEOUT_MS) <= 0) ||
        (rtsp_check_status(buf) != RT_EOK))
    {
        ret = -RT_EIO;
        goto fail;
    }

    LOG_I("RTSP client started (Session: %s)", sess->session_id);
    rt_free(buf);
    return RT_EOK;

fail:
    if (buf != RT_NULL)
    {
        rt_free(buf);
    }
    rtsp_client_close(sess);
    return ret;
}

#endif /* defined(NU_PKG_USING_MULTIMEDIA_DEMO) */

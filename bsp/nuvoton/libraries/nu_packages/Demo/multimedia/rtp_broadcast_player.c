/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(NU_PKG_USING_MULTIMEDIA_DEMO)

#include <rtthread.h>
#include <stdlib.h>

#include "librtp.h"
#include "render.h"

#undef LOG_TAG
#define LOG_TAG                 "mm.bcast"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define RTP_PORT_DEFAULT        (5004U)

static rtp_ctx_t *s_bcast_rtp_v  = RT_NULL;
static rtp_ctx_t *s_bcast_rtp_a  = RT_NULL;
static rt_bool_t  s_bcast_active = RT_FALSE;

static void rtp_broadcast_fini(void)
{
    if (s_bcast_rtp_v != RT_NULL)
    {
        rtp_fini(s_bcast_rtp_v);
        s_bcast_rtp_v = RT_NULL;
    }

    if (s_bcast_rtp_a != RT_NULL)
    {
        rtp_fini(s_bcast_rtp_a);
        s_bcast_rtp_a = RT_NULL;
    }
}

static rt_err_t rtp_broadcast_init(uint16_t u16Port)
{
    if (netif_default == RT_NULL)
    {
        LOG_E("No default netif available for RTP broadcast");
        return -RT_ERROR;
    }

    s_bcast_rtp_v = rtp_init(u16Port, RTP_PT_H264);
    if (s_bcast_rtp_v == RT_NULL)
    {
        LOG_E("Failed to bind video UDP port %u", (unsigned int)u16Port);
        rtp_broadcast_fini();
        return -RT_EIO;
    }

    s_bcast_rtp_a = rtp_init((uint16_t)(u16Port + 1U), RTP_PT_PCMA);
    if (s_bcast_rtp_a == RT_NULL)
    {
        LOG_E("Failed to bind audio UDP port %u", (unsigned int)(u16Port + 1U));
        rtp_broadcast_fini();
        return -RT_EIO;
    }

    LOG_I("RTP broadcast listening on port %u (H.264) and port %u (G.711)",
          (unsigned int)u16Port,
          (unsigned int)(u16Port + 1U));
    return RT_EOK;
}

static int rtp_broadcast_stop(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (!s_bcast_active)
    {
        LOG_I("RTP broadcast player is not running");
        return 0;
    }

    rtp_broadcast_fini();
    (void)render_fini();
    s_bcast_active = RT_FALSE;
    render_release_session();

    LOG_I("RTP broadcast player stopped");
    return 0;
}
MSH_CMD_EXPORT_ALIAS(rtp_broadcast_stop, nu_rtp_broadcast_stop, stop RTP broadcast player);

static int rtp_broadcast_start(int argc, char **argv)
{
    uint16_t u16StartPort = RTP_PORT_DEFAULT;
    rt_err_t ret;

    if (!render_try_acquire_session("rtp_broadcast"))
    {
        LOG_W("Multimedia session '%s' is already active; stop it first",
              render_get_session_owner());
        return -1;
    }

    if (argc > 1)
    {
        int port_arg = atoi(argv[1]);
        if ((port_arg <= 0) || (port_arg > 65534))
        {
            LOG_E("Invalid UDP port: %s", argv[1]);
            render_release_session();
            return -1;
        }
        u16StartPort = (uint16_t)port_arg;
    }

    ret = render_init();
    if (ret != RT_EOK)
    {
        LOG_E("render_init failed (%d)", (int)ret);
        render_release_session();
        return -1;
    }

    ret = rtp_broadcast_init(u16StartPort);
    if (ret != RT_EOK)
    {
        (void)render_fini();
        render_release_session();
        LOG_E("nu_rtp_broadcast_start failed (%d)", (int)ret);
        return -1;
    }

    s_bcast_active = RT_TRUE;
    return 0;
}
MSH_CMD_EXPORT_ALIAS(rtp_broadcast_start, nu_rtp_broadcast_start, start RTP broadcast player: nu_rtp_broadcast_start [port]);

#endif /* defined(NU_PKG_USING_MULTIMEDIA_DEMO) */

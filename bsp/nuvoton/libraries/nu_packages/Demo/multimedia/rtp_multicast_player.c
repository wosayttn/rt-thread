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
#define LOG_TAG                 "mm.mcast"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define RTP_PORT_DEFAULT        (5004U)
#define MCAST_ADDR_DEFAULT      "224.1.1.1"

static rtp_ctx_t *s_mcast_rtp_v  = RT_NULL;
static rtp_ctx_t *s_mcast_rtp_a  = RT_NULL;
static rt_bool_t  s_mcast_active = RT_FALSE;

static void rtp_multicast_fini(void)
{
    if (s_mcast_rtp_v != RT_NULL)
    {
        rtp_fini(s_mcast_rtp_v);
        s_mcast_rtp_v = RT_NULL;
    }

    if (s_mcast_rtp_a != RT_NULL)
    {
        rtp_fini(s_mcast_rtp_a);
        s_mcast_rtp_a = RT_NULL;
    }
}

static rt_err_t rtp_multicast_init(const char *mcast_addr, uint16_t u16Port)
{
    ip_addr_t parsed_addr;

    if ((mcast_addr == RT_NULL) ||
        (ipaddr_aton(mcast_addr, &parsed_addr) == 0) ||
        !ip_addr_ismulticast(&parsed_addr))
    {
        LOG_E("Invalid multicast IP address: %s", (mcast_addr != RT_NULL) ? mcast_addr : "<null>");
        return -RT_EINVAL;
    }

    if (netif_default == RT_NULL)
    {
        LOG_E("No default netif available to join multicast");
        return -RT_ERROR;
    }

    s_mcast_rtp_v = rtp_init_multicast(u16Port, RTP_PT_H264, mcast_addr);
    if (s_mcast_rtp_v == RT_NULL)
    {
        LOG_E("Failed to bind multicast video UDP port %u", (unsigned int)u16Port);
        rtp_multicast_fini();
        return -RT_EIO;
    }

    s_mcast_rtp_a = rtp_init_multicast((uint16_t)(u16Port + 1U), RTP_PT_PCMA, mcast_addr);
    if (s_mcast_rtp_a == RT_NULL)
    {
        LOG_E("Failed to bind multicast audio UDP port %u", (unsigned int)(u16Port + 1U));
        rtp_multicast_fini();
        return -RT_EIO;
    }

    LOG_I("Joined multicast %s:%u", mcast_addr, (unsigned int)u16Port);
    LOG_I("RTP multicast listening on port %u (H.264) and port %u (G.711)",
          (unsigned int)u16Port,
          (unsigned int)(u16Port + 1U));
    return RT_EOK;
}

static int rtp_multicast_stop(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (!s_mcast_active)
    {
        LOG_I("RTP multicast player is not running");
        return 0;
    }

    rtp_multicast_fini();
    (void)render_fini();
    s_mcast_active = RT_FALSE;
    render_release_session();

    LOG_I("RTP multicast player stopped");
    return 0;
}
MSH_CMD_EXPORT_ALIAS(rtp_multicast_stop, nu_rtp_multicast_stop, stop RTP multicast player);

static int rtp_multicast_start(int argc, char **argv)
{
    const char *mcast_addr = MCAST_ADDR_DEFAULT;
    uint16_t u16StartPort  = RTP_PORT_DEFAULT;
    rt_err_t ret;

    if (!render_try_acquire_session("rtp_multicast"))
    {
        LOG_W("Multimedia session '%s' is already active; stop it first",
              render_get_session_owner());
        return -1;
    }

    if (argc > 1)
    {
        mcast_addr = argv[1];
    }

    if (argc > 2)
    {
        int port_arg = atoi(argv[2]);
        if ((port_arg <= 0) || (port_arg > 65534))
        {
            LOG_E("Invalid UDP port: %s", argv[2]);
            render_release_session();
            return -1;
        }
        u16StartPort = (uint16_t)port_arg;
    }

    LOG_I("Starting multicast %s:%u", mcast_addr, (unsigned int)u16StartPort);

    ret = render_init();
    if (ret != RT_EOK)
    {
        LOG_E("render_init failed (%d)", (int)ret);
        render_release_session();
        return -1;
    }

    ret = rtp_multicast_init(mcast_addr, u16StartPort);
    if (ret != RT_EOK)
    {
        (void)render_fini();
        render_release_session();
        LOG_E("nu_rtp_multicast_start failed (%d)", (int)ret);
        return -1;
    }

    s_mcast_active = RT_TRUE;
    return 0;
}
MSH_CMD_EXPORT_ALIAS(rtp_multicast_start, nu_rtp_multicast_start, start RTP multicast player: nu_rtp_multicast_start [mcast_ip] [port]);

#endif /* defined(NU_PKG_USING_MULTIMEDIA_DEMO) */

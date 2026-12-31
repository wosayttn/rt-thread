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
#define LOG_TAG                 "mm.rtsp_plr"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define RTSP_SRV_IPADDR_DEFAULT "192.168.0.149"
#define RTP_PORT_DEFAULT        (5004U)

static rtsp_session_t s_rtsp_sess   = { .ctrl_fd = -1 };
static rt_bool_t      s_rtsp_active = RT_FALSE;

static int rtsp_player_stop(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (!s_rtsp_active)
    {
        LOG_I("RTSP player is not running");
        return 0;
    }

    rtsp_client_close(&s_rtsp_sess);
    (void)render_fini();
    s_rtsp_active = RT_FALSE;
    render_release_session();

    LOG_I("RTSP player stopped");
    return 0;
}
MSH_CMD_EXPORT_ALIAS(rtsp_player_stop, nu_rtsp_player_stop, stop RTSP client player);

static int rtsp_player_start(int argc, char **argv)
{
    const char *unicast_addr = RTSP_SRV_IPADDR_DEFAULT;
    uint16_t u16StartPort    = RTP_PORT_DEFAULT;
    rt_err_t ret;

    if (!render_try_acquire_session("rtsp_player"))
    {
        LOG_W("Multimedia session '%s' is already active; stop it first",
              render_get_session_owner());
        return -1;
    }

    if (argc > 1)
    {
        unicast_addr = argv[1];
    }

    if (argc > 2)
    {
        int port_arg = atoi(argv[2]);
        if ((port_arg <= 0) || (port_arg > 65531))
        {
            LOG_E("Invalid RTP client base port: %s", argv[2]);
            render_release_session();
            return -1;
        }
        u16StartPort = (uint16_t)port_arg;
    }

    LOG_I("Connecting to RTSP server %s (client RTP base port %u)",
          unicast_addr,
          (unsigned int)u16StartPort);

    ret = render_init();
    if (ret != RT_EOK)
    {
        LOG_E("render_init failed (%d)", (int)ret);
        render_release_session();
        return -1;
    }

    ret = rtsp_client_open(&s_rtsp_sess, unicast_addr, u16StartPort);
    if (ret != RT_EOK)
    {
        (void)render_fini();
        render_release_session();
        LOG_E("nu_rtsp_player_start failed (%d)", (int)ret);
        return -1;
    }

    s_rtsp_active = RT_TRUE;
    return 0;
}
MSH_CMD_EXPORT_ALIAS(rtsp_player_start, nu_rtsp_player_start, start RTSP client player: nu_rtsp_player_start [server_ip] [rtp_port]);

#endif /* defined(NU_PKG_USING_MULTIMEDIA_DEMO) */

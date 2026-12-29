# RT-Thread MSH RTP/RTSP Player Commands (`NU_PKG_USING_MULTIMEDIA_DEMO`)

This document describes the FinSH/MSH commands available for controlling the hardware-accelerated H.264 (`VDE_Open` / `libvde.a`) + G.711 (`sound0`) RTP and RTSP network streaming players on MA35 AArch64 RT-Thread.

## Command Overview

| Command | Description | Network Mode |
| --- | --- | --- |
| `nu_rtp_multicast_start` | Starts an RTP player and joins an IGMP multicast group. | Multicast (Group) |
| `nu_rtp_multicast_stop` | Leaves multicast group, stops RTP workers, and releases UDP sockets, VDE, LCD, and audio. | Multicast (Group) |
| `nu_rtp_broadcast_start` | Starts an RTP player listening for subnet UDP broadcast packets. | Broadcast (Subnet) |
| `nu_rtp_broadcast_stop` | Stops RTP workers and releases UDP sockets, VDE, LCD, and audio. | Broadcast (Subnet) |
| `nu_rtsp_player_start` | Connects to a remote RTSP server (`OPTIONS`/`DESCRIBE`/`SETUP`/`PLAY`). | Unicast (Point-to-Point) |
| `nu_rtsp_player_stop` | Sends RTSP `TEARDOWN` and closes TCP/UDP sockets, VDE, LCD, and audio. | Unicast (Point-to-Point) |

## Usage Details

1. **`nu_rtp_multicast_start` / `nu_rtp_multicast_stop`**

   - Syntax: `nu_rtp_multicast_start [mcast_addr] [port]`
   - Defaults: `mcast_addr = 224.1.1.1`, `port = 5004` (H.264 on `port`, G.711 on `port + 1`).
   - Example:
     ```text
     msh /> nu_rtp_multicast_start 224.1.1.1 5004
     [I/mm.mcast] Starting multicast 224.1.1.1:5004
     [I/mm.render] LCD Width: 1024
     [I/mm.render] LCD Height: 600
     [I/mm.render] LCD bpp: 16
     [I/mm.render] LCD pixel format: 13
     [I/mm.render] LCD frame buffer@0x181244780 (PP dst_pa=0x82400000, size=14745600)
     [I/mm.mcast] Joined multicast 224.1.1.1:5004
     [I/mm.rtp] Initialized on port 5004 for payload type 96
     [I/mm.rtp] Initialized on port 5005 for payload type 8
     [I/mm.mcast] RTP multicast listening on port 5004 (H.264) and port 5005 (G.711)
     msh /> nu_rtp_multicast_stop
     [I/mm.mcast] RTP multicast player stopped
     ```

2. **`nu_rtp_broadcast_start` / `nu_rtp_broadcast_stop`**

   - Syntax: `nu_rtp_broadcast_start [port]`
   - Defaults: `port = 5004` (H.264 on `port`, G.711 on `port + 1`).
   - Example:
     ```text
     msh /> nu_rtp_broadcast_start 5004
     [I/mm.render] LCD Width: 1024
     [I/mm.render] LCD Height: 600
     [I/mm.render] LCD bpp: 16
     [I/mm.render] LCD pixel format: 13
     [I/mm.render] LCD frame buffer@0x181244780 (PP dst_pa=0x82400000, size=14745600)
     [I/mm.rtp] Initialized on port 5004 for payload type 96
     [I/mm.rtp] Initialized on port 5005 for payload type 8
     [I/mm.bcast] RTP broadcast listening on port 5004 (H.264) and port 5005 (G.711)
     msh /> nu_rtp_broadcast_stop
     [I/mm.bcast] RTP broadcast player stopped
     ```

3. **`nu_rtsp_player_start` / `nu_rtsp_player_stop`**

   - Syntax: `nu_rtsp_player_start [server_ip] [rtp_port]`
   - Defaults: `server_ip = 192.168.0.149`, `rtp_port = 5004` (video `rtp_port`, audio `rtp_port + 2`).
   - Example:
     ```text
     msh /> nu_rtsp_player_start 192.168.0.149 5004
     [I/mm.rtsp_plr] Connecting to RTSP server 192.168.0.149 (client RTP base port 5004)
     [I/mm.render] LCD Width: 1024
     [I/mm.render] LCD Height: 600
     [I/mm.render] LCD bpp: 16
     [I/mm.render] LCD pixel format: 13
     [I/mm.render] LCD frame buffer@0x181244780 (PP dst_pa=0x82400000, size=14745600)
     [I/mm.rtsp] Video track: rtsp://192.168.0.149/trackID=0
     [I/mm.rtsp] Audio track: rtsp://192.168.0.149/trackID=1
     [I/mm.rtp] Initialized on port 5004 for payload type 96
     [I/mm.rtp] Initialized on port 5006 for payload type 8
     [I/mm.rtsp] RTSP client started (Session: 276265206036876)
     msh /> nu_rtsp_player_stop
     [I/mm.rtsp_plr] RTSP player stopped
     ```

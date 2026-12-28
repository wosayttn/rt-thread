/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef _DISP_CONV_H_
#define _DISP_CONV_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* Status and error codes */
#define DISP_CONV_OK                    (0)
#define DISP_CONV_ERR_INVALID_PARAM     (-1)
#define DISP_CONV_ERR_IO                (-2)
#define DISP_CONV_ERR_TIMEOUT           (-3)
#define DISP_CONV_ERR_UNSUPPORTED       (-4)
#define DISP_CONV_ERR_NOT_DETECTED      (-5)
#define DISP_CONV_ERR_STATE             (-6)

/* Default 7-bit I2C slave addresses */
#define DISP_CONV_LT8618_ADDR_MAIN      (0x72U >> 1)
#define DISP_CONV_LT8618_ADDR_AUDIO     (0x7AU >> 1)
#define DISP_CONV_LT8718_ADDR           (0x66U >> 1)
#define DISP_CONV_LT8918_ADDR           (0x40U >> 1)

/* Log severity levels passed to ops->log_puts() */
typedef enum
{
    DISP_CONV_LOG_ERROR = 0,
    DISP_CONV_LOG_WARN  = 1,
    DISP_CONV_LOG_INFO  = 2,
    DISP_CONV_LOG_DEBUG = 3
} disp_conv_log_level_t;

/* Supported RGB bridge converter chips */
typedef enum
{
    DISP_CONV_CHIP_LT8618 = 0,  /* Lontium LT8618SX/EX: RGB-to-HDMI */
    DISP_CONV_CHIP_LT8718 = 1,  /* Lontium LT8718: RGB-to-eDP */
    DISP_CONV_CHIP_LT8918 = 2,  /* Lontium LT8918L: RGB-to-MIPI-DSI */
    DISP_CONV_CHIP_COUNT
} disp_conv_chip_t;

/* LT8618 RGB input channel order */
typedef enum
{
    DISP_CONV_LT8618_INPUT_BGR = 0x00,
    DISP_CONV_LT8618_INPUT_BRG = 0x01,
    DISP_CONV_LT8618_INPUT_GRB = 0x02,
    DISP_CONV_LT8618_INPUT_GBR = 0x03,
    DISP_CONV_LT8618_INPUT_RGB = 0x04,
    DISP_CONV_LT8618_INPUT_RBG = 0x05
} disp_conv_lt8618_input_t;

/* CEA-861 Video Identification Codes (VIC) for LT8618 AVI InfoFrame */
typedef enum
{
    DISP_CONV_VIC_OTHER             = 0,
    DISP_CONV_VIC_640X480P_60HZ     = 1,
    DISP_CONV_VIC_720X480P_60HZ     = 2,
    DISP_CONV_VIC_1280X720P_60HZ    = 4,
    DISP_CONV_VIC_1920X1080I_60HZ   = 5,
    DISP_CONV_VIC_720X480I_60HZ     = 6,
    DISP_CONV_VIC_1920X1080P_60HZ   = 16,
    DISP_CONV_VIC_720X576P_50HZ     = 17,
    DISP_CONV_VIC_1280X720P_50HZ    = 19,
    DISP_CONV_VIC_1920X1080I_50HZ   = 20,
    DISP_CONV_VIC_720X576I_50HZ     = 21,
    DISP_CONV_VIC_1920X1080P_50HZ   = 31,
    DISP_CONV_VIC_1920X1080P_24HZ   = 32,
    DISP_CONV_VIC_1920X1080P_25HZ   = 33,
    DISP_CONV_VIC_1920X1080P_30HZ   = 34,
    DISP_CONV_VIC_1280X720P_24HZ    = 60,
    DISP_CONV_VIC_1280X720P_25HZ    = 61,
    DISP_CONV_VIC_1280X720P_30HZ    = 62
} disp_conv_hdmi_vic_t;

/* LT8718 eDP lane count */
typedef enum
{
    DISP_CONV_DP_LANE_1 = 1,
    DISP_CONV_DP_LANE_2 = 2,
    DISP_CONV_DP_LANE_4 = 4
} disp_conv_dp_lane_t;

/* LT8718 eDP link rate per lane */
typedef enum
{
    DISP_CONV_DP_RATE_1G62 = 0x06,
    DISP_CONV_DP_RATE_2G7  = 0x0A,
    DISP_CONV_DP_RATE_5G4  = 0x14
} disp_conv_dp_rate_t;

/* LT8718 eDP color depth */
typedef enum
{
    DISP_CONV_DP_RGB_6BIT = 0,
    DISP_CONV_DP_RGB_8BIT = 1
} disp_conv_dp_bpc_t;

/* Display video timing parameters */
typedef struct
{
    uint32_t pixel_clk_hz;
    uint16_t h_active;
    uint16_t h_sync_len;
    uint16_t h_front_porch;
    uint16_t h_back_porch;
    uint16_t v_active;
    uint16_t v_sync_len;
    uint16_t v_front_porch;
    uint16_t v_back_porch;
} disp_conv_timing_t;

/* Platform hardware abstraction callbacks (OS-independent) */
typedef struct
{
    int (*i2c_write)(void *user_ctx, uint16_t addr_7bit, uint8_t reg, uint8_t val);
    int (*i2c_read)(void *user_ctx, uint16_t addr_7bit, uint8_t reg, uint8_t *val);
    void (*hw_reset)(void *user_ctx);
    void (*pin_set_rst)(void *user_ctx, bool asserted);
    void (*delay_ms)(void *user_ctx, uint32_t ms);
    void (*log_puts)(void *user_ctx, int level, const char *tag, const char *msg);
} disp_conv_ops_t;

/* LT8618 per-instance configuration/state */
typedef struct
{
    uint8_t vic;
    uint8_t input_order;
    bool    enable_hdcp;
} disp_conv_lt8618_state_t;

/* LT8718 video & link parameters */
typedef struct
{
    uint16_t            h_total;
    uint16_t            h_start;
    uint16_t            h_width;
    uint16_t            h_active;
    uint16_t            v_total;
    uint16_t            v_start;
    uint16_t            v_width;
    uint16_t            v_active;
    uint8_t             resolution;
    disp_conv_dp_lane_t lane_num;
    disp_conv_dp_rate_t link_rate;
    disp_conv_dp_bpc_t  color_depth;
} disp_conv_lt8718_para_t;

/* LT8718 per-instance state (eliminates global mutable buffers) */
typedef struct
{
    disp_conv_lt8718_para_t para;
    uint8_t                 sink_edid[256];
    uint8_t                 src_cap[15];
    uint8_t                 lane_count;
    uint8_t                 loop_counter;
    uint8_t                 iteration_counter;
    uint8_t                 tps1_count;
    bool                    ddr_mode;
} disp_conv_lt8718_state_t;

/* Per-instance converter context */
typedef struct
{
    disp_conv_chip_t         chip;
    disp_conv_ops_t          ops;
    void                    *user_ctx;
    disp_conv_timing_t       timing;
    bool                     has_timing;
    bool                     initialized;
    uint16_t                 active_addr_7bit;
    disp_conv_lt8618_state_t lt8618;
    disp_conv_lt8718_state_t lt8718;
} disp_conv_ctx_t;

/* Unified converter lifecycle APIs */
int disp_conv_open(disp_conv_ctx_t *ctx,
                   disp_conv_chip_t chip,
                   const disp_conv_ops_t *ops,
                   void *user_ctx);
int disp_conv_set_timing(disp_conv_ctx_t *ctx, const disp_conv_timing_t *timing);
int disp_conv_init(disp_conv_ctx_t *ctx);
int disp_conv_deinit(disp_conv_ctx_t *ctx);

/* LT8618 (RGB-to-HDMI) driver APIs */
int disp_conv_lt8618_init(disp_conv_ctx_t *ctx);
int disp_conv_lt8618_deinit(disp_conv_ctx_t *ctx);
int disp_conv_lt8618_enable_hdcp(disp_conv_ctx_t *ctx);
int disp_conv_lt8618_read_timing(disp_conv_ctx_t *ctx,
                                 uint16_t *h_total,
                                 uint16_t *v_total,
                                 uint16_t *v_active);

/* LT8718 (RGB-to-eDP) driver APIs */
int disp_conv_lt8718_init(disp_conv_ctx_t *ctx);
int disp_conv_lt8718_deinit(disp_conv_ctx_t *ctx);

/* LT8918 (RGB-to-MIPI-DSI) driver APIs */
int disp_conv_lt8918_init(disp_conv_ctx_t *ctx);
int disp_conv_lt8918_deinit(disp_conv_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif /* _DISP_CONV_H_ */

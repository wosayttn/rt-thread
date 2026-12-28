/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef _DISPLIB_HELPER_H_
#define _DISPLIB_HELPER_H_

#include <rtthread.h>
#include <rtdevice.h>
#include "disp_conv.h"

typedef struct
{
    const char               *szI2CBusName;
    rt_base_t                 RstPinIdx;
    rt_bool_t                 bRstActLow;
    struct rt_i2c_bus_device *psI2CBus;
    rt_uint16_t               u16DevAddr;
    void                     *user_data;
} S_DISPLIB_CTX;

rt_err_t displib_init(S_DISPLIB_CTX *psDispCtx);
rt_err_t displib_fini(S_DISPLIB_CTX *psDispCtx);

rt_err_t displib_set_dev_addr(S_DISPLIB_CTX *psDispCtx, rt_uint16_t u16Addr);
rt_err_t displib_i2c_write_reg(S_DISPLIB_CTX *psDispCtx,
                               rt_uint16_t u16Addr7Bit,
                               rt_uint8_t u8Reg,
                               rt_uint8_t u8Val);
rt_err_t displib_i2c_read_reg(S_DISPLIB_CTX *psDispCtx,
                              rt_uint16_t u16Addr7Bit,
                              rt_uint8_t u8Reg,
                              rt_uint8_t *pu8Val);
void displib_hw_reset(S_DISPLIB_CTX *psDispCtx);
const disp_conv_ops_t *displib_get_conv_ops(void);

#endif /* _DISPLIB_HELPER_H_ */

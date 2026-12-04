/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(BSP_USING_LPI2C) && defined(RT_USING_I2C)

#include "NuMicro.h"
#include "drv_i2c.h"
#include <rtdevice.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.lpi2c"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

/* Types / Structures ---------------------------------------------------------*/
enum
{
    LPI2C_START = -1,
#if defined(BSP_USING_LPI2C0)
    LPI2C0_IDX,
#endif
    LPI2C_CNT
};

struct nu_lpi2c_bus
{
    struct rt_i2c_bus_device parent;
    LPI2C_T *base;
    char *name;
    struct rt_i2c_msg *msg;
};
typedef struct nu_lpi2c_bus *nu_lpi2c_bus_t;

/* Static Function Prototypes ------------------------------------------------*/
static rt_ssize_t nu_lpi2c_mst_xfer(struct rt_i2c_bus_device *bus,
                                    struct rt_i2c_msg msgs[],
                                    rt_uint32_t num);
static rt_err_t nu_lpi2c_bus_control(struct rt_i2c_bus_device *bus,
                                     int i32Cmd,
                                     void *pvArg);

/* Static Variables ----------------------------------------------------------*/
static struct nu_lpi2c_bus nu_lpi2c_arr[] =
{
#if defined(BSP_USING_LPI2C0)
    { .base = LPI2C0, .name = "lpi2c0", },
#endif
};

static const struct rt_i2c_bus_device_ops nu_lpi2c_ops =
{
    .master_xfer     = nu_lpi2c_mst_xfer,
    .slave_xfer      = RT_NULL,
    .i2c_bus_control = nu_lpi2c_bus_control
};

/* Functions Implementation --------------------------------------------------*/
static rt_err_t nu_lpi2c_bus_control(struct rt_i2c_bus_device *bus, int i32Cmd, void *pvArg)
{
    nu_lpi2c_bus_t nu_i2c;
    rt_ubase_t uctrl_arg = (rt_ubase_t)pvArg;

    RT_ASSERT(bus);
    nu_i2c = (nu_lpi2c_bus_t)bus;

    switch (i32Cmd)
    {
    case RT_I2C_DEV_CTRL_CLK:
        LPI2C_SetBusClockFreq(nu_i2c->base, (uint32_t)uctrl_arg);
        break;
    default:
        return -RT_EIO;
    }

    return RT_EOK;
}

static inline rt_err_t nu_lpi2c_wait_ready_with_timeout(nu_lpi2c_bus_t bus)
{
    rt_tick_t start = rt_tick_get();

    while (!(bus->base->CTL0 & LPI2C_CTL0_SI_Msk))
    {
        if ((rt_tick_get() - start) > bus->parent.timeout)
        {
            LOG_E("lpi2c: timeout!");
            return -RT_ETIMEOUT;
        }
    }

    return RT_EOK;
}

static inline rt_err_t nu_lpi2c_send_data(nu_lpi2c_bus_t nu_i2c, rt_uint8_t data)
{
    LPI2C_SET_DATA(nu_i2c->base, data);
    LPI2C_SET_CONTROL_REG(nu_i2c->base, LPI2C_CTL_SI);
    return nu_lpi2c_wait_ready_with_timeout(nu_i2c);
}

static rt_err_t nu_lpi2c_send_address(nu_lpi2c_bus_t nu_i2c, struct rt_i2c_msg *msg)
{
    rt_uint16_t flags = msg->flags;
    rt_uint16_t ignore_nack = msg->flags & RT_I2C_IGNORE_NACK;
    rt_uint8_t addr1;
    rt_err_t ret;

    if (flags & RT_I2C_ADDR_10BIT)
    {
        return -RT_EINVAL;
    }

    /* 7-bit addr */
    addr1 = (rt_uint8_t)(msg->addr << 1);
    if (flags & RT_I2C_RD)
    {
        addr1 |= 1;
    }

    /* Send device address */
    ret = nu_lpi2c_send_data(nu_i2c, addr1);
    if (ret != RT_EOK)
    {
        return -RT_EIO;
    }

    if ((LPI2C_GET_STATUS(nu_i2c->base) !=
         ((flags & RT_I2C_RD) ? NU_I2C_MASTER_STATUS_RECEIVE_ADDRESS_ACK : NU_I2C_MASTER_STATUS_TRANSMIT_ADDRESS_ACK)) &&
        !ignore_nack)
    {
        LOG_E("sending address failed");
        return -RT_EIO;
    }

    return RT_EOK;
}

static rt_ssize_t nu_lpi2c_mst_xfer(struct rt_i2c_bus_device *bus,
                                    struct rt_i2c_msg msgs[],
                                    rt_uint32_t num)
{
    struct rt_i2c_msg *msg;
    nu_lpi2c_bus_t nu_i2c;
    rt_size_t i;
    rt_uint32_t cnt_data;
    rt_uint16_t ignore_nack;
    rt_err_t ret;

    RT_ASSERT(bus != RT_NULL);
    nu_i2c = (nu_lpi2c_bus_t)bus;
    nu_i2c->msg = msgs;

    nu_i2c->base->CTL0 |= LPI2C_CTL0_STA_Msk | LPI2C_CTL0_SI_Msk;
    ret = nu_lpi2c_wait_ready_with_timeout(nu_i2c);
    if (ret != RT_EOK)
    {
        rt_set_errno(-RT_ETIMEOUT);
        return 0;
    }
    if (LPI2C_GET_STATUS(nu_i2c->base) != NU_I2C_MASTER_STATUS_START)
    {
        LOG_E("Send START Failed");
        return 0;
    }

    for (i = 0; i < num; i++)
    {
        msg = &msgs[i];
        ignore_nack = msg->flags & RT_I2C_IGNORE_NACK;

        if (!(msg->flags & RT_I2C_NO_START))
        {
            if (i)
            {
                LPI2C_SET_CONTROL_REG(nu_i2c->base, LPI2C_CTL_STA_SI);
                ret = nu_lpi2c_wait_ready_with_timeout(nu_i2c);
                if (ret != RT_EOK)
                {
                    break;
                }

                if (LPI2C_GET_STATUS(nu_i2c->base) != NU_I2C_MASTER_STATUS_REPEAT_START)
                {
                    i = 0;
                    break;
                }
            }

            if ((nu_lpi2c_send_address(nu_i2c, msg) != RT_EOK) && !ignore_nack)
            {
                i = 0;
                LOG_E("Send Address Fail");
                break;
            }
        }

        if (nu_i2c->msg[i].flags & RT_I2C_RD)
        {
            rt_uint32_t do_rd_nack = (i == (num - 1));
            for (cnt_data = 0; cnt_data < nu_i2c->msg[i].len; cnt_data++)
            {
                do_rd_nack += (cnt_data == (nu_i2c->msg[i].len - 1));
                if (do_rd_nack == 2)
                {
                    LPI2C_SET_CONTROL_REG(nu_i2c->base, LPI2C_CTL_SI);
                }
                else
                {
                    LPI2C_SET_CONTROL_REG(nu_i2c->base, LPI2C_CTL_SI_AA);
                }

                ret = nu_lpi2c_wait_ready_with_timeout(nu_i2c);
                if (ret != RT_EOK)
                {
                    break;
                }

                if (nu_i2c->base->CTL0 & LPI2C_CTL_AA)
                {
                    if (LPI2C_GET_STATUS(nu_i2c->base) != NU_I2C_MASTER_STATUS_RECEIVE_DATA_ACK)
                    {
                        i = 0;
                        break;
                    }
                }
                else
                {
                    if (LPI2C_GET_STATUS(nu_i2c->base) != NU_I2C_MASTER_STATUS_RECEIVE_DATA_NACK)
                    {
                        i = 0;
                        break;
                    }
                }

                nu_i2c->msg[i].buf[cnt_data] = (rt_uint8_t)nu_i2c->base->DAT;
            }
        }
        else
        {
            for (cnt_data = 0; cnt_data < nu_i2c->msg[i].len; cnt_data++)
            {
                ret = nu_lpi2c_send_data(nu_i2c, (uint8_t)(nu_i2c->msg[i].buf[cnt_data]));
                if (ret != RT_EOK)
                {
                    break;
                }

                if ((LPI2C_GET_STATUS(nu_i2c->base) != NU_I2C_MASTER_STATUS_TRANSMIT_DATA_ACK) && !ignore_nack)
                {
                    i = 0;
                    break;
                }
            }
        }
    }

    LPI2C_STOP(nu_i2c->base);

    if (LPI2C_GET_STATUS(nu_i2c->base) != NU_I2C_MASTER_STATUS_BUS_RELEASED)
    {
        i = 0;
    }

    nu_i2c->msg = RT_NULL;
    nu_i2c->base->CTL1 = 0;
    return (rt_ssize_t)i;
}

static int rt_hw_lpi2c_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;

    for (i = (LPI2C_START + 1); i < LPI2C_CNT; i++)
    {
        LPI2C_Close(nu_lpi2c_arr[i].base);
        LPI2C_Open(nu_lpi2c_arr[i].base, 100000);

        nu_lpi2c_arr[i].parent.ops = &nu_lpi2c_ops;

        ret = rt_i2c_bus_device_register(&nu_lpi2c_arr[i].parent, nu_lpi2c_arr[i].name);
        RT_ASSERT(ret == RT_EOK);
    }

    return 0;
}
INIT_DEVICE_EXPORT(rt_hw_lpi2c_init);

#endif /* BSP_USING_LPI2C && RT_USING_I2C */

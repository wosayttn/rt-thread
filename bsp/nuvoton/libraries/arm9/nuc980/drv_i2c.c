/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"
#include <drv_i2c.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.i2c"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#if defined(BSP_USING_I2C0) || defined(BSP_USING_I2C1) || \
    defined(BSP_USING_I2C2) || defined(BSP_USING_I2C3)
#define NU_I2C_HAS_INSTANCE 1
#endif

enum
{
    I2C_START = -1,
#if defined(BSP_USING_I2C0)
    I2C0_IDX,
#endif
#if defined(BSP_USING_I2C1)
    I2C1_IDX,
#endif
#if defined(BSP_USING_I2C2)
    I2C2_IDX,
#endif
#if defined(BSP_USING_I2C3)
    I2C3_IDX,
#endif
    I2C_CNT
};

/* Private typedef --------------------------------------------------------------*/
typedef struct _nu_i2c_bus
{
    struct rt_i2c_bus_device parent;
    I2C_T *I2C;
    struct rt_i2c_msg *msg;
    char *device_name;
    E_SYS_IPRST rstidx;
    E_SYS_IPCLK clkidx;
} nu_i2c_bus_t;

/* Private variables ------------------------------------------------------------*/

#if defined(NU_I2C_HAS_INSTANCE)
static nu_i2c_bus_t nu_i2c_arr[] = {
#if defined(BSP_USING_I2C0)
    {
        .I2C = I2C0,
        .device_name = "i2c0",
        .rstidx = I2C0RST,
        .clkidx = I2C0CKEN,
    },
#endif
#if defined(BSP_USING_I2C1)
    {
        .I2C = I2C1,
        .device_name = "i2c1",
        .rstidx = I2C1RST,
        .clkidx = I2C1CKEN,
    },
#endif
#if defined(BSP_USING_I2C2)
    {
        .I2C = I2C2,
        .device_name = "i2c2",
        .rstidx = I2C2RST,
        .clkidx = I2C2CKEN,
    },
#endif
#if defined(BSP_USING_I2C3)
    {
        .I2C = I2C3,
        .device_name = "i2c3",
        .rstidx = I2C3RST,
        .clkidx = I2C3CKEN,
    },
#endif
};
#endif /* NU_I2C_HAS_INSTANCE */

/* Private functions ------------------------------------------------------------*/
static rt_ssize_t nu_i2c_mst_xfer(struct rt_i2c_bus_device *bus,
                                  struct rt_i2c_msg msgs[],
                                  rt_uint32_t num);
static rt_err_t nu_i2c_bus_control(struct rt_i2c_bus_device *bus,
                                   int cmd,
                                   void *args);

static const struct rt_i2c_bus_device_ops nu_i2c_ops = {
    .master_xfer = nu_i2c_mst_xfer,
    .slave_xfer = RT_NULL,
    .i2c_bus_control = nu_i2c_bus_control
};

static rt_err_t nu_i2c_bus_control(struct rt_i2c_bus_device *bus, int cmd, void *args)
{
    nu_i2c_bus_t *nu_i2c;

    RT_ASSERT(bus != RT_NULL);
    nu_i2c = (nu_i2c_bus_t *)bus;

    switch (cmd)
    {
    case RT_I2C_DEV_CTRL_CLK:
        if (args == RT_NULL)
        {
            return -RT_EINVAL;
        }
        I2C_SetBusClockFreq(nu_i2c->I2C, *(rt_uint32_t *)args);
        break;
    default:
        return -RT_EIO;
    }

    return RT_EOK;
}

static inline rt_err_t nu_i2c_wait_ready_with_timeout(nu_i2c_bus_t *bus)
{
    rt_tick_t start = rt_tick_get();
    while (!(bus->I2C->CTL0 & I2C_CTL0_SI_Msk))
    {
        if ((rt_tick_get() - start) > bus->parent.timeout)
        {
            LOG_E("\ni2c: timeout!\n");
            return -RT_ETIMEOUT;
        }
    }

    return RT_EOK;
}

static inline rt_err_t nu_i2c_send_data(nu_i2c_bus_t *nu_i2c, rt_uint8_t data)
{
    I2C_SET_DATA(nu_i2c->I2C, data);
    I2C_SET_CONTROL_REG(nu_i2c->I2C, I2C_CTL_SI);
    return nu_i2c_wait_ready_with_timeout(nu_i2c);
}

static rt_err_t nu_i2c_send_address(nu_i2c_bus_t *nu_i2c,
                                    struct rt_i2c_msg *msg)
{
    rt_uint16_t flags = msg->flags;
    rt_uint16_t ignore_nack = msg->flags & RT_I2C_IGNORE_NACK;
    rt_uint8_t addr1, addr2;
    rt_err_t ret;

    if (flags & RT_I2C_ADDR_10BIT)
    {
        nu_i2c->I2C->CTL1 |= I2C_CTL1_ADDR10EN_Msk;
        addr1 = 0xf0 | ((msg->addr >> 7) & 0x06);
        addr2 = msg->addr & 0xff;

        LOG_D("address1: %d, address2: %d\n", addr1, addr2);

        ret = nu_i2c_send_data(nu_i2c, addr1);
        if (ret != RT_EOK) /* for timeout condition */
        {
            return -RT_EIO;
        }

        if ((I2C_GET_STATUS(nu_i2c->I2C) != NU_I2C_MASTER_STATUS_TRANSMIT_ADDRESS_ACK) && !ignore_nack)
        {
            LOG_E("NACK: sending first address failed\n");

            return -RT_EIO;
        }

        ret = nu_i2c_send_data(nu_i2c, addr2);
        if (ret != RT_EOK) /* for timeout condition */
        {
            return -RT_EIO;
        }

        if ((I2C_GET_STATUS(nu_i2c->I2C) != NU_I2C_MASTER_STATUS_TRANSMIT_ADDRESS_ACK) && !ignore_nack)
        {
            LOG_E("NACK: sending second address failed\n");

            return -RT_EIO;
        }

        if (flags & RT_I2C_RD)
        {
            LOG_D("send repeated START signal\n");

            I2C_SET_CONTROL_REG(nu_i2c->I2C, I2C_CTL_STA_SI);
            ret = nu_i2c_wait_ready_with_timeout(nu_i2c);
            if (ret != RT_EOK) /* for timeout condition */
            {
                return -RT_EIO;
            }

            if ((I2C_GET_STATUS(nu_i2c->I2C) != NU_I2C_MASTER_STATUS_REPEAT_START) && !ignore_nack)
            {
                LOG_E("sending repeated START failed\n");

                return -RT_EIO;
            }

            addr1 |= 0x01;

            ret = nu_i2c_send_data(nu_i2c, addr1);
            if (ret != RT_EOK) /* for timeout condition */
            {
                return -RT_EIO;
            }

            if ((I2C_GET_STATUS(nu_i2c->I2C) != NU_I2C_MASTER_STATUS_RECEIVE_ADDRESS_ACK) && !ignore_nack)
            {
                LOG_E("NACK: sending read address failed\n");

                return -RT_EIO;
            }
        }
    }
    else
    {
        /* 7-bit addr */
        addr1 = msg->addr << 1;
        if (flags & RT_I2C_RD)
        {
            addr1 |= 1;
        }

        /* Send device address */
        ret = nu_i2c_send_data(nu_i2c, addr1); /* Send Address */
        if (ret != RT_EOK)                     /* for timeout condition */
        {
            return -RT_EIO;
        }

        if ((I2C_GET_STATUS(nu_i2c->I2C) != ((flags & RT_I2C_RD) ? NU_I2C_MASTER_STATUS_RECEIVE_ADDRESS_ACK : NU_I2C_MASTER_STATUS_TRANSMIT_ADDRESS_ACK)) && !ignore_nack)
        {
            LOG_E("sending address failed\n");
            return -RT_EIO;
        }
    }

    return RT_EOK;
}

static void nu_i2c_stop_with_timeout(nu_i2c_bus_t *nu_i2c)
{
    rt_tick_t start = rt_tick_get();

    I2C_SET_CONTROL_REG(nu_i2c->I2C, I2C_CTL_STO_SI);
    while (nu_i2c->I2C->CTL0 & I2C_CTL0_STO_Msk)
    {
        if ((rt_tick_get() - start) > nu_i2c->parent.timeout)
        {
            LOG_E("i2c: STOP timeout");
            break;
        }
    }
}

static rt_ssize_t nu_i2c_mst_xfer(struct rt_i2c_bus_device *bus,
                                  struct rt_i2c_msg msgs[],
                                  rt_uint32_t num)
{
    struct rt_i2c_msg *msg;
    nu_i2c_bus_t *nu_i2c;
    rt_size_t i = 0;
    rt_uint32_t cnt_data;
    rt_uint16_t ignore_nack;
    rt_err_t ret = RT_EOK;

    RT_ASSERT(bus != RT_NULL);
    if ((msgs == RT_NULL) || (num == 0U))
    {
        return 0;
    }

    nu_i2c = (nu_i2c_bus_t *)bus;
    nu_i2c->msg = msgs;

    nu_i2c->I2C->CTL0 |= I2C_CTL0_STA_Msk | I2C_CTL0_SI_Msk;
    ret = nu_i2c_wait_ready_with_timeout(nu_i2c);
    if (ret != RT_EOK)
    {
        rt_set_errno(-RT_ETIMEOUT);
        goto exit_i2c_xfer;
    }
    if (I2C_GET_STATUS(nu_i2c->I2C) != NU_I2C_MASTER_STATUS_START)
    {
        LOG_E("Send START Failed");
        ret = -RT_EIO;
        goto exit_i2c_xfer;
    }

    for (i = 0; i < num; i++)
    {
        msg = &msgs[i];
        ignore_nack = msg->flags & RT_I2C_IGNORE_NACK;

        if (!(msg->flags & RT_I2C_NO_START))
        {
            if (i > 0)
            {
                I2C_SET_CONTROL_REG(nu_i2c->I2C, I2C_CTL_STA_SI);
                ret = nu_i2c_wait_ready_with_timeout(nu_i2c);
                if (ret != RT_EOK)
                {
                    goto exit_i2c_xfer;
                }

                if (I2C_GET_STATUS(nu_i2c->I2C) != NU_I2C_MASTER_STATUS_REPEAT_START)
                {
                    LOG_E("Send repeat START Fail");
                    ret = -RT_EIO;
                    goto exit_i2c_xfer;
                }
            }

            if ((RT_EOK != nu_i2c_send_address(nu_i2c, msg)) && !ignore_nack)
            {
                LOG_E("Send Address Fail");
                ret = -RT_EIO;
                goto exit_i2c_xfer;
            }
        }

        if (msg->flags & RT_I2C_RD) /* Receive Bytes */
        {
            rt_bool_t next_is_no_start = ((i + 1U) < num) && ((msgs[i + 1U].flags & RT_I2C_NO_START) != 0);

            for (cnt_data = 0; cnt_data < msg->len; cnt_data++)
            {
                rt_bool_t send_nack = (cnt_data == (msg->len - 1U)) && !next_is_no_start;

                if (send_nack)
                {
                    I2C_SET_CONTROL_REG(nu_i2c->I2C, I2C_CTL_SI);
                }
                else
                {
                    I2C_SET_CONTROL_REG(nu_i2c->I2C, I2C_CTL_SI_AA);
                }

                ret = nu_i2c_wait_ready_with_timeout(nu_i2c);
                if (ret != RT_EOK)
                {
                    goto exit_i2c_xfer;
                }

                if (!send_nack)
                {
                    if (I2C_GET_STATUS(nu_i2c->I2C) != NU_I2C_MASTER_STATUS_RECEIVE_DATA_ACK)
                    {
                        ret = -RT_EIO;
                        goto exit_i2c_xfer;
                    }
                }
                else
                {
                    if (I2C_GET_STATUS(nu_i2c->I2C) != NU_I2C_MASTER_STATUS_RECEIVE_DATA_NACK)
                    {
                        ret = -RT_EIO;
                        goto exit_i2c_xfer;
                    }
                }

                msg->buf[cnt_data] = nu_i2c->I2C->DAT;
            }
        }
        else /* Send Bytes */
        {
            for (cnt_data = 0; cnt_data < msg->len; cnt_data++)
            {
                ret = nu_i2c_send_data(nu_i2c, (uint8_t)(msg->buf[cnt_data]));
                if (ret != RT_EOK)
                {
                    goto exit_i2c_xfer;
                }

                if ((I2C_GET_STATUS(nu_i2c->I2C) != NU_I2C_MASTER_STATUS_TRANSMIT_DATA_ACK) && !ignore_nack) /* Send data and get Ack */
                {
                    ret = -RT_EIO;
                    goto exit_i2c_xfer;
                }
            }
        }
    }

exit_i2c_xfer:
    nu_i2c_stop_with_timeout(nu_i2c);

    if ((ret != RT_EOK) || (I2C_GET_STATUS(nu_i2c->I2C) != NU_I2C_MASTER_STATUS_BUS_RELEASED))
    {
        i = 0;
    }

    nu_i2c->msg = RT_NULL;
    nu_i2c->I2C->CTL1 = 0; /* Clear all sub modes like 10-bit mode */
    return (rt_ssize_t)i;
}

/* Public functions -------------------------------------------------------------*/
static int rt_hw_i2c_init(void)
{
    rt_err_t ret = RT_EOK;
#if defined(NU_I2C_HAS_INSTANCE)
    int i;

    for (i = (I2C_START + 1); i < I2C_CNT; i++)
    {
        nu_sys_ipclk_enable(nu_i2c_arr[i].clkidx);
        nu_sys_ip_reset(nu_i2c_arr[i].rstidx);

        /* Reset and initial IP engine. */
        I2C_Close(nu_i2c_arr[i].I2C);
        I2C_Open(nu_i2c_arr[i].I2C, 100000);
        nu_i2c_arr[i].parent.ops = &nu_i2c_ops;

        ret = rt_i2c_bus_device_register(&nu_i2c_arr[i].parent, nu_i2c_arr[i].device_name);
        RT_ASSERT(RT_EOK == ret);
    }
#endif /* NU_I2C_HAS_INSTANCE */

    return (int)ret;
}

INIT_DEVICE_EXPORT(rt_hw_i2c_init);

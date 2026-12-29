/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "drv_sys.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.i2c"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* N9H30 I2C_CSR register bit definitions */
#define NU_I2C_CSR_EN    (1UL << 0)  /* I2C core enable */
#define NU_I2C_CSR_IE    (1UL << 1)  /* Interrupt enable */
#define NU_I2C_CSR_IF    (1UL << 2)  /* Interrupt flag (W1C) */
#define NU_I2C_CSR_TIP   (1UL << 8)  /* Transfer in progress */
#define NU_I2C_CSR_AL    (1UL << 9)  /* Arbitration lost */
#define NU_I2C_CSR_BUSY  (1UL << 10) /* Bus busy (between START and STOP) */
#define NU_I2C_CSR_RXACK (1UL << 11) /* Received ACK bit (0: ACK, 1: NACK) */

/* N9H30 I2C_SWR register bit definitions (active when I2C_EN == 0) */
#define NU_I2C_SWR_SCW  (1UL << 0) /* Software SCL output level */
#define NU_I2C_SWR_SDW  (1UL << 1) /* Software SDA output level */
#define NU_I2C_SWR_SCR  (1UL << 3) /* SCL pin readback level */
#define NU_I2C_SWR_SDR  (1UL << 4) /* SDA pin readback level */
#define NU_I2C_SWR_IDLE (NU_I2C_SWR_SCR | NU_I2C_SWR_SDR)

#define NU_I2C_DEFAULT_SPEED_HZ   100000UL
#define NU_I2C_DEFAULT_TIMEOUT_MS 100U
#define NU_I2C_STOP_WAIT_LOOPS    20000U

#define DEFINE_NU_I2C(_idx)                   \
    {                                         \
        .name = "i2c" #_idx,                  \
        .base = I2C##_idx##_BA,               \
        .irqn = IRQ_I2C##_idx,                \
        .rstidx = I2C##_idx##RST,             \
        .clkidx = I2C##_idx##CKEN,            \
        .speed_hz = NU_I2C_DEFAULT_SPEED_HZ,  \
    }

/* Types / Structures ---------------------------------------------------------*/
enum
{
    I2C_START = -1,
#if defined(BSP_USING_I2C0)
    I2C0_IDX,
#endif
#if defined(BSP_USING_I2C1)
    I2C1_IDX,
#endif
    I2C_CNT
};

typedef enum
{
    NU_I2C_PHASE_IDLE = 0,
    NU_I2C_PHASE_ADDR_1ST,
    NU_I2C_PHASE_ADDR_10BIT_2ND,
    NU_I2C_PHASE_ADDR_10BIT_RD,
    NU_I2C_PHASE_TX_DATA,
    NU_I2C_PHASE_RX_DATA,
} nu_i2c_phase_t;

struct nu_i2c_bus
{
    struct rt_i2c_bus_device parent;
    const char *name;
    rt_uint32_t base;
    IRQn_Type irqn;
    E_SYS_IPRST rstidx;
    E_SYS_IPCLK clkidx;
    rt_uint32_t speed_hz;

    struct rt_completion done;
    struct rt_i2c_msg *msg;
    volatile rt_size_t byte_idx;
    volatile nu_i2c_phase_t phase;
    volatile rt_err_t xfer_err;
    rt_bool_t send_stop;
    rt_bool_t cont_rx_next;
    volatile rt_bool_t need_hw_stop;
};
typedef struct nu_i2c_bus *nu_i2c_bus_t;

/* Static Function Prototypes ------------------------------------------------*/
static rt_err_t nu_i2c_set_speed(nu_i2c_bus_t bus, rt_uint32_t speed_hz);
static void nu_i2c_sw_delay(void);
static void nu_i2c_send_stop_sync(nu_i2c_bus_t bus);
static void nu_i2c_bus_recover(nu_i2c_bus_t bus);
static void nu_i2c_start_tx_byte(nu_i2c_bus_t bus);
static void nu_i2c_start_rx_byte(nu_i2c_bus_t bus);
static void nu_i2c_isr(int vector, void *param);
static rt_err_t nu_i2c_xfer_one(nu_i2c_bus_t bus,
                                struct rt_i2c_msg *msg,
                                rt_bool_t send_stop,
                                rt_bool_t cont_rx_next);
static rt_ssize_t nu_i2c_mst_xfer(struct rt_i2c_bus_device *bus_dev,
                                  struct rt_i2c_msg msgs[],
                                  rt_uint32_t num);
static rt_err_t nu_i2c_bus_control(struct rt_i2c_bus_device *bus_dev,
                                   int cmd,
                                   void *args);

/* Static Variables ----------------------------------------------------------*/
static struct nu_i2c_bus nu_i2c_arr[] = {
#if defined(BSP_USING_I2C0)
    DEFINE_NU_I2C(0),
#endif
#if defined(BSP_USING_I2C1)
    DEFINE_NU_I2C(1),
#endif
};

static const struct rt_i2c_bus_device_ops nu_i2c_ops = {
    .master_xfer = nu_i2c_mst_xfer,
    .slave_xfer = RT_NULL,
    .i2c_bus_control = nu_i2c_bus_control,
};

/* Functions Implementation --------------------------------------------------*/
static rt_err_t nu_i2c_set_speed(nu_i2c_bus_t bus, rt_uint32_t speed_hz)
{
    rt_uint32_t pclk_hz;
    rt_uint32_t div;

    if (speed_hz == 0U)
    {
        return -RT_EINVAL;
    }

    /* Accept legacy kHz values (e.g. 100 / 400) as well as standard Hz */
    if (speed_hz <= 2000U)
    {
        speed_hz *= 1000U;
    }

    pclk_hz = (rt_uint32_t)sysGetClock(SYS_PCLK) * 1000000UL;
    if (pclk_hz == 0U)
    {
        return -RT_ERROR;
    }

    /* SCL = PCLK / (5 * (DIVIDER + 1)); round up divider so SCL <= speed_hz */
    div = (pclk_hz + (speed_hz * 5U) - 1U) / (speed_hz * 5U);
    if (div > 0U)
    {
        div -= 1U;
    }
    if (div > 0xFFFFU)
    {
        div = 0xFFFFU;
    }

    outpw(bus->base + I2C_DIVIDER, div);
    bus->speed_hz = speed_hz;

    return RT_EOK;
}

static void nu_i2c_sw_delay(void)
{
    volatile rt_uint32_t loops = 400U;

    while (loops-- > 0U)
    {
        __asm volatile("nop");
    }
}

static void nu_i2c_send_stop_sync(nu_i2c_bus_t bus)
{
    rt_uint32_t wait = NU_I2C_STOP_WAIT_LOOPS;

    /* Mask IE while keeping core enabled so hardware finishes shifting STOP */
    outpw(bus->base + I2C_CSR, NU_I2C_CSR_EN | NU_I2C_CSR_IF);
    outpw(bus->base + I2C_CMDR, I2C_CMD_STOP);

    while ((inpw(bus->base + I2C_CSR) & (NU_I2C_CSR_BUSY | NU_I2C_CSR_TIP)) != 0U)
    {
        if (--wait == 0U)
        {
            break;
        }
    }

    outpw(bus->base + I2C_CSR, NU_I2C_CSR_IF);
}

static void nu_i2c_bus_recover(nu_i2c_bus_t bus)
{
    rt_uint32_t pulse;

    /* Disable I2C core to switch pins to I2C_SWR software open-drain control */
    outpw(bus->base + I2C_CSR, NU_I2C_CSR_IF);
    outpw(bus->base + I2C_SWR, NU_I2C_SWR_SCW | NU_I2C_SWR_SDW);
    nu_i2c_sw_delay();

    /* Clock up to 9 SCL pulses until slave releases SDA high */
    for (pulse = 0U; pulse < 9U; pulse++)
    {
        if ((inpw(bus->base + I2C_SWR) & NU_I2C_SWR_SDR) != 0U)
        {
            break;
        }
        outpw(bus->base + I2C_SWR, NU_I2C_SWR_SDW);
        nu_i2c_sw_delay();
        outpw(bus->base + I2C_SWR, NU_I2C_SWR_SCW | NU_I2C_SWR_SDW);
        nu_i2c_sw_delay();
    }

    /* Generate a software STOP condition: SDA low->high while SCL is high */
    outpw(bus->base + I2C_SWR, 0U);
    nu_i2c_sw_delay();
    outpw(bus->base + I2C_SWR, NU_I2C_SWR_SCW);
    nu_i2c_sw_delay();
    outpw(bus->base + I2C_SWR, NU_I2C_SWR_SCW | NU_I2C_SWR_SDW);
    nu_i2c_sw_delay();

    /* Reset controller state and restore prescaler */
    nu_sys_ip_reset(bus->rstidx);
    nu_i2c_set_speed(bus, bus->speed_hz);
}

static void nu_i2c_start_tx_byte(nu_i2c_bus_t bus)
{
    struct rt_i2c_msg *msg = bus->msg;
    rt_bool_t is_last = ((bus->byte_idx + 1U) >= msg->len) ? RT_TRUE : RT_FALSE;
    rt_uint32_t cmd = I2C_CMD_WRITE;

    if (is_last && bus->send_stop)
    {
        cmd |= I2C_CMD_STOP;
    }

    bus->phase = NU_I2C_PHASE_TX_DATA;
    outpw(bus->base + I2C_TxR, msg->buf[bus->byte_idx]);
    outpw(bus->base + I2C_CMDR, cmd);
}

static void nu_i2c_start_rx_byte(nu_i2c_bus_t bus)
{
    struct rt_i2c_msg *msg = bus->msg;
    rt_bool_t is_last = (((bus->byte_idx + 1U) >= msg->len) && !bus->cont_rx_next) ? RT_TRUE : RT_FALSE;
    rt_uint32_t cmd = I2C_CMD_READ;

    if (is_last || ((msg->flags & RT_I2C_NO_READ_ACK) != 0U))
    {
        cmd |= I2C_CMD_NACK;
    }

    if (is_last && bus->send_stop)
    {
        cmd |= I2C_CMD_STOP;
    }

    bus->phase = NU_I2C_PHASE_RX_DATA;
    outpw(bus->base + I2C_CMDR, cmd);
}

static void nu_i2c_isr(int vector, void *param)
{
    nu_i2c_bus_t bus = (nu_i2c_bus_t)param;
    struct rt_i2c_msg *msg;
    rt_uint32_t csr;
    rt_bool_t ignore_nack;

    (void)vector;

    csr = inpw(bus->base + I2C_CSR);
    outpw(bus->base + I2C_CSR, csr | NU_I2C_CSR_IF);

    msg = bus->msg;
    if ((bus->phase == NU_I2C_PHASE_IDLE) || (msg == RT_NULL) || ((csr & NU_I2C_CSR_TIP) != 0U))
    {
        return;
    }

    if ((csr & NU_I2C_CSR_AL) != 0U)
    {
        bus->xfer_err = -RT_EIO;
        bus->phase = NU_I2C_PHASE_IDLE;
        rt_completion_done(&bus->done);
        return;
    }

    ignore_nack = ((msg->flags & RT_I2C_IGNORE_NACK) != 0U) ? RT_TRUE : RT_FALSE;

    switch (bus->phase)
    {
    case NU_I2C_PHASE_ADDR_1ST:
        if (((csr & NU_I2C_CSR_RXACK) != 0U) && !ignore_nack)
        {
            bus->xfer_err = -RT_EIO;
            bus->need_hw_stop = RT_TRUE;
            bus->phase = NU_I2C_PHASE_IDLE;
            rt_completion_done(&bus->done);
            break;
        }

        if ((msg->flags & RT_I2C_ADDR_10BIT) != 0U)
        {
            rt_uint32_t cmd = I2C_CMD_WRITE;

            if ((msg->len == 0U) && ((msg->flags & RT_I2C_RD) == 0U) && bus->send_stop)
            {
                cmd |= I2C_CMD_STOP;
            }
            bus->phase = NU_I2C_PHASE_ADDR_10BIT_2ND;
            outpw(bus->base + I2C_TxR, msg->addr & 0xFFU);
            outpw(bus->base + I2C_CMDR, cmd);
            break;
        }

        if (msg->len == 0U)
        {
            bus->need_hw_stop = bus->send_stop;
            bus->phase = NU_I2C_PHASE_IDLE;
            rt_completion_done(&bus->done);
        }
        else if ((msg->flags & RT_I2C_RD) != 0U)
        {
            nu_i2c_start_rx_byte(bus);
        }
        else
        {
            nu_i2c_start_tx_byte(bus);
        }
        break;

    case NU_I2C_PHASE_ADDR_10BIT_2ND:
        if (((csr & NU_I2C_CSR_RXACK) != 0U) && !ignore_nack)
        {
            bus->xfer_err = -RT_EIO;
            bus->need_hw_stop = RT_TRUE;
            bus->phase = NU_I2C_PHASE_IDLE;
            rt_completion_done(&bus->done);
            break;
        }

        if ((msg->flags & RT_I2C_RD) != 0U)
        {
            bus->phase = NU_I2C_PHASE_ADDR_10BIT_RD;
            outpw(bus->base + I2C_TxR, 0xF1U | (((msg->addr >> 8) & 0x03U) << 1));
            outpw(bus->base + I2C_CMDR, I2C_CMD_START | I2C_CMD_WRITE);
        }
        else if (msg->len == 0U)
        {
            bus->phase = NU_I2C_PHASE_IDLE;
            rt_completion_done(&bus->done);
        }
        else
        {
            nu_i2c_start_tx_byte(bus);
        }
        break;

    case NU_I2C_PHASE_ADDR_10BIT_RD:
        if (((csr & NU_I2C_CSR_RXACK) != 0U) && !ignore_nack)
        {
            bus->xfer_err = -RT_EIO;
            bus->need_hw_stop = RT_TRUE;
            bus->phase = NU_I2C_PHASE_IDLE;
            rt_completion_done(&bus->done);
            break;
        }

        if (msg->len == 0U)
        {
            bus->need_hw_stop = bus->send_stop;
            bus->phase = NU_I2C_PHASE_IDLE;
            rt_completion_done(&bus->done);
        }
        else
        {
            nu_i2c_start_rx_byte(bus);
        }
        break;

    case NU_I2C_PHASE_TX_DATA:
        if (((csr & NU_I2C_CSR_RXACK) != 0U) && !ignore_nack)
        {
            rt_bool_t was_last_stop = (((bus->byte_idx + 1U) >= msg->len) && bus->send_stop) ? RT_TRUE : RT_FALSE;

            bus->xfer_err = -RT_EIO;
            bus->need_hw_stop = was_last_stop ? RT_FALSE : RT_TRUE;
            bus->phase = NU_I2C_PHASE_IDLE;
            rt_completion_done(&bus->done);
            break;
        }

        bus->byte_idx++;
        if (bus->byte_idx < msg->len)
        {
            nu_i2c_start_tx_byte(bus);
        }
        else
        {
            bus->phase = NU_I2C_PHASE_IDLE;
            rt_completion_done(&bus->done);
        }
        break;

    case NU_I2C_PHASE_RX_DATA:
        msg->buf[bus->byte_idx] = (rt_uint8_t)(inpw(bus->base + I2C_RxR) & 0xFFU);
        bus->byte_idx++;
        if (bus->byte_idx < msg->len)
        {
            nu_i2c_start_rx_byte(bus);
        }
        else
        {
            bus->phase = NU_I2C_PHASE_IDLE;
            rt_completion_done(&bus->done);
        }
        break;

    default:
        bus->phase = NU_I2C_PHASE_IDLE;
        rt_completion_done(&bus->done);
        break;
    }
}

static rt_err_t nu_i2c_xfer_one(nu_i2c_bus_t bus,
                                struct rt_i2c_msg *msg,
                                rt_bool_t send_stop,
                                rt_bool_t cont_rx_next)
{
    rt_tick_t timeout_ticks;
    rt_tick_t min_ticks;
    rt_err_t wait_ret;

    if ((msg->len > 0U) && (msg->buf == RT_NULL))
    {
        return -RT_EINVAL;
    }

    bus->msg = msg;
    bus->byte_idx = 0U;
    bus->xfer_err = RT_EOK;
    bus->send_stop = send_stop;
    bus->cont_rx_next = cont_rx_next;
    bus->need_hw_stop = RT_FALSE;

    rt_completion_init(&bus->done);
    outpw(bus->base + I2C_CSR, NU_I2C_CSR_EN | NU_I2C_CSR_IE | NU_I2C_CSR_IF);

    if ((msg->flags & RT_I2C_NO_START) != 0U)
    {
        if (msg->len == 0U)
        {
            if (send_stop)
            {
                nu_i2c_send_stop_sync(bus);
            }
            bus->msg = RT_NULL;
            return RT_EOK;
        }

        if ((msg->flags & RT_I2C_RD) != 0U)
        {
            nu_i2c_start_rx_byte(bus);
        }
        else
        {
            nu_i2c_start_tx_byte(bus);
        }
    }
    else
    {
        rt_uint32_t addr_byte;

        if ((msg->flags & RT_I2C_ADDR_10BIT) != 0U)
        {
            addr_byte = 0xF0U | (((msg->addr >> 8) & 0x03U) << 1);
        }
        else
        {
            addr_byte = ((msg->addr & 0x7FU) << 1) | (((msg->flags & RT_I2C_RD) != 0U) ? I2C_READ : I2C_WRITE);
        }

        bus->phase = NU_I2C_PHASE_ADDR_1ST;
        outpw(bus->base + I2C_TxR, addr_byte);
        outpw(bus->base + I2C_CMDR, I2C_CMD_START | I2C_CMD_WRITE);
    }

    timeout_ticks = bus->parent.timeout;
    min_ticks = rt_tick_from_millisecond(NU_I2C_DEFAULT_TIMEOUT_MS + (rt_uint32_t)msg->len);
    if (timeout_ticks < min_ticks)
    {
        timeout_ticks = min_ticks;
    }

    wait_ret = rt_completion_wait(&bus->done, timeout_ticks);
    bus->phase = NU_I2C_PHASE_IDLE;
    bus->msg = RT_NULL;

    if (wait_ret != RT_EOK)
    {
        LOG_E("%s xfer timeout (addr=0x%02x, flags=0x%02x, idx=%u/%u)",
              bus->name, msg->addr, msg->flags, (unsigned int)bus->byte_idx, (unsigned int)msg->len);
        nu_i2c_bus_recover(bus);
        return -RT_ETIMEOUT;
    }

    if (bus->need_hw_stop)
    {
        nu_i2c_send_stop_sync(bus);
    }

    return bus->xfer_err;
}

static rt_ssize_t nu_i2c_mst_xfer(struct rt_i2c_bus_device *bus_dev,
                                  struct rt_i2c_msg msgs[],
                                  rt_uint32_t num)
{
    nu_i2c_bus_t bus;
    rt_uint32_t i;
    rt_err_t ret = RT_EOK;
    rt_bool_t final_no_stop = RT_FALSE;

    if ((bus_dev == RT_NULL) || (msgs == RT_NULL) || (num == 0U))
    {
        return -RT_EINVAL;
    }

    bus = (nu_i2c_bus_t)bus_dev;

    /* Ensure bus is idle before starting a fresh transaction */
    if ((msgs[0].flags & RT_I2C_NO_START) == 0U)
    {
        rt_uint32_t csr = inpw(bus->base + I2C_CSR);

        if (((csr & NU_I2C_CSR_BUSY) != 0U) ||
            (((csr & NU_I2C_CSR_EN) == 0U) && ((inpw(bus->base + I2C_SWR) & NU_I2C_SWR_IDLE) != NU_I2C_SWR_IDLE)))
        {
            LOG_W("%s bus stuck (CSR=0x%08x, SWR=0x%08x); recovering...",
                  bus->name, (unsigned int)csr, (unsigned int)inpw(bus->base + I2C_SWR));
            nu_i2c_bus_recover(bus);
        }
    }

    for (i = 0U; i < num; i++)
    {
        rt_bool_t is_last_msg = ((i + 1U) == num) ? RT_TRUE : RT_FALSE;
        rt_bool_t send_stop = (is_last_msg && ((msgs[i].flags & RT_I2C_NO_STOP) == 0U)) ? RT_TRUE : RT_FALSE;
        rt_bool_t cont_rx_next = RT_FALSE;

        if (!is_last_msg &&
            ((msgs[i].flags & RT_I2C_RD) != 0U) &&
            ((msgs[i + 1U].flags & RT_I2C_NO_START) != 0U) &&
            ((msgs[i + 1U].flags & RT_I2C_RD) != 0U) &&
            (msgs[i + 1U].len > 0U))
        {
            cont_rx_next = RT_TRUE;
        }

        if (is_last_msg && !send_stop)
        {
            final_no_stop = RT_TRUE;
        }

        ret = nu_i2c_xfer_one(bus, &msgs[i], send_stop, cont_rx_next);
        if (ret != RT_EOK)
        {
            break;
        }
    }

    if (ret != RT_EOK)
    {
        if ((inpw(bus->base + I2C_CSR) & NU_I2C_CSR_BUSY) != 0U)
        {
            nu_i2c_send_stop_sync(bus);
        }
        outpw(bus->base + I2C_CSR, NU_I2C_CSR_IF);
    }
    else if (final_no_stop)
    {
        /* Keep core enabled to hold bus ownership for a subsequent RT_I2C_NO_START transfer */
        outpw(bus->base + I2C_CSR, NU_I2C_CSR_EN | NU_I2C_CSR_IF);
    }
    else
    {
        rt_uint32_t wait = NU_I2C_STOP_WAIT_LOOPS;

        while ((inpw(bus->base + I2C_CSR) & (NU_I2C_CSR_BUSY | NU_I2C_CSR_TIP)) != 0U)
        {
            if (--wait == 0U)
            {
                break;
            }
        }
        outpw(bus->base + I2C_CSR, NU_I2C_CSR_IF);
    }

    return (rt_ssize_t)i;
}

static rt_err_t nu_i2c_bus_control(struct rt_i2c_bus_device *bus_dev,
                                   int cmd,
                                   void *args)
{
    nu_i2c_bus_t bus;

    if (bus_dev == RT_NULL)
    {
        return -RT_EINVAL;
    }

    bus = (nu_i2c_bus_t)bus_dev;

    switch (cmd)
    {
    case RT_I2C_DEV_CTRL_CLK:
        if (args == RT_NULL)
        {
            return -RT_EINVAL;
        }
        return nu_i2c_set_speed(bus, *(rt_uint32_t *)args);

    case RT_I2C_DEV_CTRL_TIMEOUT:
        if (args == RT_NULL)
        {
            return -RT_EINVAL;
        }
        bus->parent.timeout = *(rt_uint32_t *)args;
        return RT_EOK;

    case RT_I2C_DEV_CTRL_UNLOCK:
        nu_i2c_bus_recover(bus);
        return RT_EOK;

    default:
        return -RT_EIO;
    }
}

static int rt_hw_i2c_init(void)
{
    int i;
    rt_err_t ret;

    for (i = (I2C_START + 1); i < I2C_CNT; i++)
    {
        nu_i2c_bus_t bus = &nu_i2c_arr[i];

        bus->parent.ops = &nu_i2c_ops;
        bus->parent.timeout = rt_tick_from_millisecond(NU_I2C_DEFAULT_TIMEOUT_MS);
        bus->phase = NU_I2C_PHASE_IDLE;
        bus->msg = RT_NULL;

        nu_sys_ipclk_enable(bus->clkidx);
        nu_sys_ip_reset(bus->rstidx);

        ret = nu_i2c_set_speed(bus, NU_I2C_DEFAULT_SPEED_HZ);
        if (ret != RT_EOK)
        {
            return ret;
        }

        outpw(bus->base + I2C_CSR, NU_I2C_CSR_IF);

        rt_hw_interrupt_install(bus->irqn, nu_i2c_isr, bus, bus->name);
        rt_hw_interrupt_umask(bus->irqn);

        ret = rt_i2c_bus_device_register(&bus->parent, bus->name);
        RT_ASSERT(ret == RT_EOK);
    }

    return RT_EOK;
}
INIT_DEVICE_EXPORT(rt_hw_i2c_init);

/* Other Implementations (MSH commands) --------------------------------------*/
#if defined(FINSH_USING_MSH)
static int i2c_scan(int argc, char **argv)
{
    const char *bus_name = (argc > 1) ? argv[1] : "i2c0";
    struct rt_i2c_bus_device *bus;
    rt_uint16_t addr;

    bus = (struct rt_i2c_bus_device *)rt_device_find(bus_name);
    if (bus == RT_NULL)
    {
        rt_kprintf("I2C bus '%s' not found.\n", bus_name);
        return -RT_EINVAL;
    }

    rt_kprintf("     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f\n");
    for (addr = 0U; addr < 0x80U; addr += 0x10U)
    {
        rt_uint16_t col;

        rt_kprintf("%02x: ", addr);
        for (col = 0U; col < 0x10U; col++)
        {
            rt_uint16_t target = addr + col;

            if ((target < 0x08U) || (target > 0x77U))
            {
                rt_kprintf("   ");
            }
            else
            {
                struct rt_i2c_msg msg;

                msg.addr = target;
                msg.flags = RT_I2C_WR;
                msg.len = 0U;
                msg.buf = RT_NULL;

                if (rt_i2c_transfer(bus, &msg, 1U) == 1)
                {
                    rt_kprintf("%02x ", target);
                }
                else
                {
                    rt_kprintf("-- ");
                }
            }
        }
        rt_kprintf("\n");
    }

    return 0;
}
MSH_CMD_EXPORT_ALIAS(i2c_scan, nu_i2c_scan, scan 7-bit I2C bus slaves);
#endif /* defined(FINSH_USING_MSH) */

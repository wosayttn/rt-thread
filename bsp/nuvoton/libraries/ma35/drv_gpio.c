/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if (defined(BSP_USING_GPIO) && defined(RT_USING_PIN))

#include "NuMicro.h"
#include "drv_common.h"
#include "drv_gpio.h"
#include "nu_bitutil.h"
#include <rtdevice.h>
#include <rthw.h>
#include <stdlib.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG             "drv.gpio"
#define DBG_TAG             LOG_TAG
#include "drv_log.h"

#define PORT_OFFSET         0x40U
#define IRQ_MAX_NUM         16            /* Max support 32 */

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/
static void nu_gpio_mode(struct rt_device *device, rt_base_t pin, rt_uint8_t mode);
static void nu_gpio_write(struct rt_device *device, rt_base_t pin, rt_uint8_t value);
static rt_ssize_t nu_gpio_read(struct rt_device *device, rt_base_t pin);
static rt_err_t nu_gpio_attach_irq(struct rt_device *device, rt_base_t pin, rt_uint8_t mode, void (*hdr)(void *args), void *args);
static rt_err_t nu_gpio_detach_irq(struct rt_device *device, rt_base_t pin);
static rt_err_t nu_gpio_irq_enable(struct rt_device *device, rt_base_t pin, rt_uint8_t enabled);
static rt_base_t nu_gpio_pin_get(const char *name);

/* Static Variables ----------------------------------------------------------*/
static struct rt_pin_irq_hdr pin_irq_hdr_tab[IRQ_MAX_NUM];
static const struct rt_pin_ops nu_gpio_ops =
{
    .pin_mode       = nu_gpio_mode,
    .pin_write      = nu_gpio_write,
    .pin_read       = nu_gpio_read,
    .pin_attach_irq = nu_gpio_attach_irq,
    .pin_detach_irq = nu_gpio_detach_irq,
    .pin_irq_enable = nu_gpio_irq_enable,
    .pin_get        = nu_gpio_pin_get,
    .pin_debounce   = RT_NULL,
};

static IRQn_Type au32GPIRQ[NU_PORT_CNT] =
{
    GPA_IRQn, GPB_IRQn, GPC_IRQn, GPD_IRQn, GPE_IRQn, GPF_IRQn, GPG_IRQn,
    GPH_IRQn, GPI_IRQn, GPJ_IRQn, GPK_IRQn, GPL_IRQn, GPM_IRQn, GPN_IRQn
};

static struct rt_spinlock s_gpio_lock;
static rt_uint32_t g_u32PinIrqMask = 0x0;

/* Functions Implementation --------------------------------------------------*/
static rt_err_t nu_port_check(rt_base_t pin)
{
    if ((pin < 0) || (NU_GET_PORT(pin) >= NU_PORT_CNT))
        return -RT_ERROR;

    return RT_EOK;
}

static rt_int32_t nu_find_irqindex(rt_base_t pin_index)
{
    rt_int32_t irqindex;
    rt_uint32_t u32PinIrqStatus = g_u32PinIrqMask;

    while ((irqindex = nu_ctz(u32PinIrqStatus)) < IRQ_MAX_NUM)
    {
        if (pin_irq_hdr_tab[irqindex].pin == pin_index)
            return irqindex;

        u32PinIrqStatus &= ~(1U << irqindex);
    }

    return -RT_ERROR;
}

static void pin_irq_hdr(rt_uint32_t irq_status, rt_uint32_t port_index)
{
    rt_int32_t irqindex, i;
    rt_base_t pinindex = (rt_base_t)(port_index * GPIO_PIN_MAX);

    while (((i = nu_ctz(irq_status)) >= 0) && ((rt_uint32_t)i < GPIO_PIN_MAX))
    {
        rt_uint32_t pin_mask = (1U << i);
        void (*hdr)(void *args) = RT_NULL;
        void *args = RT_NULL;
        rt_base_t level;

        level = rt_spin_lock_irqsave(&s_gpio_lock);
        irqindex = nu_find_irqindex(pinindex + i);
        if (irqindex >= 0)
        {
            hdr  = pin_irq_hdr_tab[irqindex].hdr;
            args = pin_irq_hdr_tab[irqindex].args;
        }
        rt_spin_unlock_irqrestore(&s_gpio_lock, level);

        if (hdr != RT_NULL)
        {
            hdr(args);
        }
        irq_status &= ~pin_mask;
    }
}

static rt_base_t nu_gpio_pin_get(const char *name)
{
    long number;

    if ((name == RT_NULL) || (name[0] != 'P' && name[0] != 'p') || (name[1] == '\0'))
        return -RT_EINVAL;

    if ((name[2] == '\0') || ((name[2] == '.') && (name[3] == '\0')))
        return -RT_EINVAL;

    if (name[2] == '.')
        number = atol(&name[3]);
    else
        number = atol(&name[2]);

    if ((number < 0) || (number > 15))
        return -RT_EINVAL;

    if (name[1] >= 'A' && name[1] <= 'N')
        return ((name[1] - 'A') * 0x10) + number;

    if (name[1] >= 'a' && name[1] <= 'n')
        return ((name[1] - 'a') * 0x10) + number;

    return -RT_EINVAL;
}

static void nu_gpio_mode(struct rt_device *device, rt_base_t pin, rt_uint8_t mode)
{
    GPIO_T *PORT;
    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
        return;

    PORT = (GPIO_T *)((rt_ubase_t)GPIOA_BASE + ((rt_ubase_t)NU_GET_PORT(pin) * PORT_OFFSET));

    if (mode == PIN_MODE_INPUT_PULLUP)
    {
        GPIO_SetMode(PORT, NU_GET_PIN_MASK(NU_GET_PINS(pin)), GPIO_MODE_INPUT);
        GPIO_SetPullCtl(PORT, NU_GET_PIN_MASK(NU_GET_PINS(pin)), GPIO_PUSEL_PULL_UP);
    }
    else if (mode == PIN_MODE_INPUT_PULLDOWN)
    {
        GPIO_SetMode(PORT, NU_GET_PIN_MASK(NU_GET_PINS(pin)), GPIO_MODE_INPUT);
        GPIO_SetPullCtl(PORT, NU_GET_PIN_MASK(NU_GET_PINS(pin)), GPIO_PUSEL_PULL_DOWN);
    }
    else if (mode == PIN_MODE_OUTPUT)
    {
        GPIO_SetMode(PORT, NU_GET_PIN_MASK(NU_GET_PINS(pin)), GPIO_MODE_OUTPUT);
    }
    else if (mode == PIN_MODE_INPUT)
    {
        GPIO_SetMode(PORT, NU_GET_PIN_MASK(NU_GET_PINS(pin)), GPIO_MODE_INPUT);
        GPIO_SetPullCtl(PORT, NU_GET_PIN_MASK(NU_GET_PINS(pin)), GPIO_PUSEL_DISABLE);
    }
    else if (mode == PIN_MODE_OUTPUT_OD)
    {
        GPIO_SetMode(PORT, NU_GET_PIN_MASK(NU_GET_PINS(pin)), GPIO_MODE_OPEN_DRAIN);
        GPIO_SetPullCtl(PORT, NU_GET_PIN_MASK(NU_GET_PINS(pin)), GPIO_PUSEL_DISABLE);
    }
}

static void nu_gpio_write(struct rt_device *device, rt_base_t pin, rt_uint8_t value)
{
    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
        return;

    GPIO_PIN_DATA(NU_GET_PORT(pin), NU_GET_PINS(pin)) = value;
}

static rt_ssize_t nu_gpio_read(struct rt_device *device, rt_base_t pin)
{
    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
        return -RT_EINVAL;

    return (rt_ssize_t)GPIO_PIN_DATA(NU_GET_PORT(pin), NU_GET_PINS(pin));
}

static rt_err_t nu_gpio_attach_irq(struct rt_device *device, rt_base_t pin, rt_uint8_t mode, void (*hdr)(void *args), void *args)
{
    rt_base_t level;
    rt_int32_t irqindex;
    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
        return -RT_ERROR;

    level = rt_spin_lock_irqsave(&s_gpio_lock);

    if ((irqindex = nu_find_irqindex(pin)) >= 0)
        goto exit_nu_gpio_attach_irq;

    if ((irqindex = nu_cto(g_u32PinIrqMask)) < IRQ_MAX_NUM)
        goto exit_nu_gpio_attach_irq;

    rt_spin_unlock_irqrestore(&s_gpio_lock, level);

    return -RT_EBUSY;

exit_nu_gpio_attach_irq:

    pin_irq_hdr_tab[irqindex].pin = pin;
    pin_irq_hdr_tab[irqindex].hdr = hdr;
    pin_irq_hdr_tab[irqindex].mode = mode;
    pin_irq_hdr_tab[irqindex].args = args;

    g_u32PinIrqMask |= (1U << irqindex);
    rt_spin_unlock_irqrestore(&s_gpio_lock, level);

    return RT_EOK;
}

static rt_err_t nu_gpio_detach_irq(struct rt_device *device, rt_base_t pin)
{
    rt_base_t level;
    rt_int32_t irqindex;
    rt_uint32_t u32PinIrqStatus;
    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
        return -RT_ERROR;

    level = rt_spin_lock_irqsave(&s_gpio_lock);

    u32PinIrqStatus = g_u32PinIrqMask;

    while ((irqindex = nu_ctz(u32PinIrqStatus)) < IRQ_MAX_NUM)
    {
        if (pin_irq_hdr_tab[irqindex].pin == pin)
        {
            pin_irq_hdr_tab[irqindex].pin = PIN_IRQ_PIN_NONE;
            pin_irq_hdr_tab[irqindex].hdr = RT_NULL;
            pin_irq_hdr_tab[irqindex].mode = PIN_IRQ_MODE_RISING;
            pin_irq_hdr_tab[irqindex].args = RT_NULL;
            g_u32PinIrqMask &= ~(1U << irqindex);
            break;
        }
        u32PinIrqStatus &= ~(1U << irqindex);
    }

    rt_spin_unlock_irqrestore(&s_gpio_lock, level);
    return RT_EOK;
}

static void nu_gpio_isr(int vector, void *param)
{
    rt_uint32_t int_status;
    GPIO_T *PORT = (GPIO_T *)param;
    rt_uint32_t port_idx = (rt_uint32_t)(((rt_ubase_t)PORT - (rt_ubase_t)GPIOA_BASE) / PORT_OFFSET);
    RT_UNUSED(vector);

    int_status = PORT->INTSRC;
    PORT->INTSRC = int_status;
    pin_irq_hdr(int_status, port_idx);
}

static rt_err_t nu_gpio_irq_enable(struct rt_device *device, rt_base_t pin, rt_uint8_t enabled)
{
    GPIO_T *PORT;
    rt_base_t level;
    uint32_t u32IntAttribs;
    rt_int32_t irqindex;
    rt_err_t ret = RT_EOK;
    IRQn_Type irqn;
    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
        return -RT_ERROR;

    level = rt_spin_lock_irqsave(&s_gpio_lock);

    irqindex = nu_find_irqindex(pin);
    if (irqindex < 0)
    {
        ret = -RT_ERROR;
        goto exit_nu_gpio_irq_enable;
    }

    PORT = (GPIO_T *)((rt_ubase_t)GPIOA_BASE + ((rt_ubase_t)NU_GET_PORT(pin) * PORT_OFFSET));
    irqn = au32GPIRQ[NU_GET_PORT(pin)];

    if (enabled == PIN_IRQ_ENABLE)
    {
        if (pin_irq_hdr_tab[irqindex].mode == PIN_IRQ_MODE_RISING)
            u32IntAttribs = GPIO_INT_RISING;
        else if (pin_irq_hdr_tab[irqindex].mode == PIN_IRQ_MODE_FALLING)
            u32IntAttribs = GPIO_INT_FALLING;
        else if (pin_irq_hdr_tab[irqindex].mode == PIN_IRQ_MODE_RISING_FALLING)
            u32IntAttribs = GPIO_INT_BOTH_EDGE;
        else if (pin_irq_hdr_tab[irqindex].mode == PIN_IRQ_MODE_HIGH_LEVEL)
            u32IntAttribs = GPIO_INT_HIGH;
        else if (pin_irq_hdr_tab[irqindex].mode == PIN_IRQ_MODE_LOW_LEVEL)
            u32IntAttribs = GPIO_INT_LOW;
        else
        {
            ret = -RT_EINVAL;
            goto exit_nu_gpio_irq_enable;
        }

        GPIO_EnableInt(PORT, NU_GET_PINS(pin), u32IntAttribs);
        rt_hw_interrupt_umask(irqn);
    }
    else
    {
        GPIO_DisableInt(PORT, NU_GET_PINS(pin));
        if (PORT->INTEN == 0U)
        {
            rt_hw_interrupt_mask(irqn);
        }
    }

exit_nu_gpio_irq_enable:

    rt_spin_unlock_irqrestore(&s_gpio_lock, level);
    return ret;
}

int rt_hw_gpio_init(void)
{
    char szTmp[16];
    int i;
    rt_int32_t irqindex;

    rt_spin_lock_init(&s_gpio_lock);

    for (irqindex = 0; irqindex < IRQ_MAX_NUM; irqindex++)
    {
        pin_irq_hdr_tab[irqindex].pin = PIN_IRQ_PIN_NONE;
        pin_irq_hdr_tab[irqindex].hdr = RT_NULL;
        pin_irq_hdr_tab[irqindex].mode = PIN_IRQ_MODE_RISING;
        pin_irq_hdr_tab[irqindex].args = RT_NULL;
    }

    for (i = 0; i < NU_PORT_CNT; i++)
    {
        IRQn_Type irqn = au32GPIRQ[i];
        rt_snprintf(szTmp, sizeof(szTmp), "gpio-%d", i);
        rt_hw_interrupt_install(irqn, nu_gpio_isr, (void *)((rt_ubase_t)GPIOA_BASE + ((rt_ubase_t)i * PORT_OFFSET)), szTmp);
    }

    return rt_device_pin_register("gpio", &nu_gpio_ops, RT_NULL);
}
INIT_BOARD_EXPORT(rt_hw_gpio_init);

#endif /* (defined(BSP_USING_GPIO) && defined(RT_USING_PIN)) */

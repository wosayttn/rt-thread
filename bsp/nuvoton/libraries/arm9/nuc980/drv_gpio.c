/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include "drv_sys.h"
#include "drv_gpio.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.gpio"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* Private define ---------------------------------------------------------------*/

#define PORT_OFFSET 0x40
#define IRQ_MAX_NUM 16 //Max support 32

/* Private functions ------------------------------------------------------------*/

static void nu_gpio_mode(struct rt_device *device, rt_base_t pin, rt_uint8_t mode);
static void nu_gpio_write(struct rt_device *device, rt_base_t pin, rt_uint8_t value);
static rt_ssize_t nu_gpio_read(struct rt_device *device, rt_base_t pin);
static rt_err_t nu_gpio_attach_irq(struct rt_device *device, rt_int32_t pin, rt_uint8_t mode, void (*hdr)(void *args), void *args);
static rt_err_t nu_gpio_detach_irq(struct rt_device *device, rt_int32_t pin);
static rt_err_t nu_gpio_irq_enable(struct rt_device *device, rt_base_t pin, rt_uint8_t enabled);
static rt_base_t nu_gpio_pin_get(const char *name);

/* Private variables ------------------------------------------------------------*/
static struct rt_pin_irq_hdr pin_irq_hdr_tab[IRQ_MAX_NUM];
static const struct rt_pin_ops nu_gpio_ops = {
    nu_gpio_mode,
    nu_gpio_write,
    nu_gpio_read,
    nu_gpio_attach_irq,
    nu_gpio_detach_irq,
    nu_gpio_irq_enable,
    nu_gpio_pin_get,
};

static const IRQn_Type au32GPIRQ[NU_PORT_CNT] = { IRQ_GPA, IRQ_GPB, IRQ_GPC, IRQ_GPD, IRQ_GPE, IRQ_GPF, IRQ_GPG };

static rt_uint32_t g_u32PinIrqMask = 0x0;

/* Functions define ------------------------------------------------------------*/

static rt_err_t nu_port_check(rt_int32_t pin)
{
    if (pin < 0 || pin >= (NU_PORT_CNT * GPIO_PIN_MAX))
    {
        return -RT_ERROR;
    }

    return RT_EOK;
}

static rt_int32_t nu_find_irqindex(rt_uint32_t pin_index)
{
    rt_int32_t irqindex;
    rt_int32_t u32PinIrqStatus = g_u32PinIrqMask;

    /* Find index of pin is attached in pool. */
    while ((irqindex = nu_ctz(u32PinIrqStatus)) < IRQ_MAX_NUM)
    {
        if (pin_irq_hdr_tab[irqindex].pin == pin_index)
        {
            return irqindex;
        }

        u32PinIrqStatus &= ~(1UL << irqindex);
    }

    return -RT_ERROR;
}

static void pin_irq_hdr(rt_uint32_t irq_status, rt_uint32_t port_index)
{
    rt_int32_t irqindex, i;
    rt_int32_t pinindex = port_index * GPIO_PIN_MAX;

    while ((i = nu_ctz(irq_status)) < GPIO_PIN_MAX)
    {
        rt_uint32_t pin_mask = (1UL << i);
        irqindex = nu_find_irqindex(pinindex + i);
        if (irqindex >= 0)
        {
            if (pin_irq_hdr_tab[irqindex].hdr)
            {
                pin_irq_hdr_tab[irqindex].hdr(pin_irq_hdr_tab[irqindex].args);
            }
        }
        /* Clear the served bit. */
        irq_status &= ~pin_mask;
    }
}

static rt_base_t nu_gpio_pin_get(const char *name)
{
    rt_base_t port;
    rt_base_t pin = 0;
    const char *p;

    /* Get pin number by name, such as PA.0, PG15 */
    if (name == RT_NULL || (name[0] != 'P' && name[0] != 'p') || name[1] == '\0')
    {
        return -RT_EINVAL;
    }

    if (name[1] >= 'A' && name[1] <= 'G')
    {
        port = name[1] - 'A';
    }
    else if (name[1] >= 'a' && name[1] <= 'g')
    {
        port = name[1] - 'a';
    }
    else
    {
        return -RT_EINVAL;
    }

    p = (name[2] == '.') ? &name[3] : &name[2];
    if (*p == '\0')
    {
        return -RT_EINVAL;
    }

    while (*p != '\0')
    {
        if (*p < '0' || *p > '9')
        {
            return -RT_EINVAL;
        }
        pin = (pin * 10) + (*p - '0');
        if (pin >= GPIO_PIN_MAX)
        {
            return -RT_EINVAL;
        }
        p++;
    }

    return NU_GET_PININDEX(port, pin);
}

static void nu_gpio_mode(struct rt_device *device, rt_base_t pin, rt_uint8_t mode)
{
    GPIO_T *PORT;

    if (nu_port_check(pin))
    {
        return;
    }

    PORT = (GPIO_T *)(PA_BA + (NU_GET_PORT(pin) * PORT_OFFSET));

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
    if (nu_port_check(pin))
    {
        return;
    }

    GPIO_PIN_DATA(NU_GET_PORT(pin), NU_GET_PINS(pin)) = value;
}

static rt_ssize_t nu_gpio_read(struct rt_device *device, rt_base_t pin)
{
    if (nu_port_check(pin))
    {
        return -RT_EINVAL;
    }

    return GPIO_PIN_DATA(NU_GET_PORT(pin), NU_GET_PINS(pin));
}

static rt_err_t nu_gpio_attach_irq(struct rt_device *device, rt_int32_t pin, rt_uint8_t mode, void (*hdr)(void *args), void *args)
{
    rt_base_t level;
    rt_int32_t irqindex;

    if (nu_port_check(pin))
    {
        return -RT_ERROR;
    }

    level = rt_hw_interrupt_disable();

    /* Find index of pin if already attached in pool. */
    if ((irqindex = nu_find_irqindex(pin)) >= 0)
    {
        goto exit_nu_gpio_attach_irq;
    }

    /* Find available index of pin in pool. */
    if ((irqindex = nu_cto(g_u32PinIrqMask)) < IRQ_MAX_NUM)
    {
        goto exit_nu_gpio_attach_irq;
    }

    rt_hw_interrupt_enable(level);

    return -RT_EBUSY;

exit_nu_gpio_attach_irq:

    pin_irq_hdr_tab[irqindex].pin = pin;
    pin_irq_hdr_tab[irqindex].hdr = hdr;
    pin_irq_hdr_tab[irqindex].mode = mode;
    pin_irq_hdr_tab[irqindex].args = args;

    g_u32PinIrqMask |= (1UL << irqindex);
    rt_hw_interrupt_enable(level);

    return RT_EOK;
}

static rt_err_t nu_gpio_detach_irq(struct rt_device *device, rt_int32_t pin)
{
    rt_base_t level;
    rt_int32_t irqindex;
    rt_int32_t u32PinIrqStatus;
    GPIO_T *PORT;

    if (nu_port_check(pin))
    {
        return -RT_ERROR;
    }

    level = rt_hw_interrupt_disable();

    PORT = (GPIO_T *)(PA_BA + (NU_GET_PORT(pin) * PORT_OFFSET));
    GPIO_DisableInt(PORT, NU_GET_PINS(pin));
    if (PORT->INTEN == 0U)
    {
        rt_hw_interrupt_mask(au32GPIRQ[NU_GET_PORT(pin)]);
    }

    u32PinIrqStatus = g_u32PinIrqMask;

    while ((irqindex = nu_ctz(u32PinIrqStatus)) < IRQ_MAX_NUM)
    {
        if (pin_irq_hdr_tab[irqindex].pin == pin)
        {
            pin_irq_hdr_tab[irqindex].pin = PIN_IRQ_PIN_NONE;
            pin_irq_hdr_tab[irqindex].hdr = RT_NULL;
            pin_irq_hdr_tab[irqindex].mode = PIN_IRQ_MODE_RISING;
            pin_irq_hdr_tab[irqindex].args = RT_NULL;
            g_u32PinIrqMask &= ~(1UL << irqindex);
            break;
        }
        u32PinIrqStatus &= ~(1UL << irqindex);
    }

    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

static void nu_gpio_isr(int vector, void *param)
{
    rt_uint32_t int_status;
    GPIO_T *PORT = (GPIO_T *)param;
    rt_uint32_t port_idx = ((rt_uint32_t)PORT - PA_BA) / PORT_OFFSET;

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

    if (nu_port_check(pin))
    {
        return -RT_ERROR;
    }

    level = rt_hw_interrupt_disable();

    irqindex = nu_find_irqindex(pin);
    if (irqindex < 0)
    {
        ret = -RT_ERROR;
        goto exit_nu_gpio_irq_enable;
    }

    PORT = (GPIO_T *)(PA_BA + (NU_GET_PORT(pin) * PORT_OFFSET));
    irqn = au32GPIRQ[NU_GET_PORT(pin)];

    if (enabled == PIN_IRQ_ENABLE)
    {
        if (pin_irq_hdr_tab[irqindex].mode == PIN_IRQ_MODE_RISING)
        {
            u32IntAttribs = GPIO_INT_RISING;
        }
        else if (pin_irq_hdr_tab[irqindex].mode == PIN_IRQ_MODE_FALLING)
        {
            u32IntAttribs = GPIO_INT_FALLING;
        }
        else if (pin_irq_hdr_tab[irqindex].mode == PIN_IRQ_MODE_RISING_FALLING)
        {
            u32IntAttribs = GPIO_INT_BOTH_EDGE;
        }
        else if (pin_irq_hdr_tab[irqindex].mode == PIN_IRQ_MODE_HIGH_LEVEL)
        {
            u32IntAttribs = GPIO_INT_HIGH;
        }
        else if (pin_irq_hdr_tab[irqindex].mode == PIN_IRQ_MODE_LOW_LEVEL)
        {
            u32IntAttribs = GPIO_INT_LOW;
        }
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
        /* Mask port AIC IRQ only when no pins on this port remain enabled. */
        if (PORT->INTEN == 0U)
        {
            rt_hw_interrupt_mask(irqn);
        }
    }

exit_nu_gpio_irq_enable:

    rt_hw_interrupt_enable(level);
    return ret;
}

static int rt_hw_gpio_init(void)
{
    char szTmp[16];
    int i;
    rt_int32_t irqindex;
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
        snprintf(szTmp, sizeof(szTmp), "gpio-%d", i);
        rt_hw_interrupt_install(irqn, nu_gpio_isr, (void *)(PA_BA + (i * PORT_OFFSET)), szTmp);
        rt_hw_interrupt_set_type(irqn, HIGH_LEVEL_SENSITIVE);
    }

    nu_sys_ipclk_enable(GPIOCKEN);

    return rt_device_pin_register("gpio", &nu_gpio_ops, RT_NULL);
}

INIT_BOARD_EXPORT(rt_hw_gpio_init);

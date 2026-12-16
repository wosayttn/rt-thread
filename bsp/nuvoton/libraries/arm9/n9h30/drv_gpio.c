/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"
#include "drv_gpio.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.gpio"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define PORT_OFFSET         0x40
#define IRQ_MAX_NUM         16
#define GPIO_PIN_MAX        16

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
static const struct rt_pin_ops nu_gpio_ops =
{
    nu_gpio_mode,
    nu_gpio_write,
    nu_gpio_read,
    nu_gpio_attach_irq,
    nu_gpio_detach_irq,
    nu_gpio_irq_enable,
    nu_gpio_pin_get,
};

static rt_uint32_t g_pin_irq_mask = 0x0UL;

static const rt_uint32_t pin_mask_tbl[] =
{
    GPIOA_MASK, GPIOB_MASK, GPIOC_MASK, GPIOD_MASK, GPIOE_MASK,
    GPIOF_MASK, GPIOG_MASK, GPIOH_MASK, GPIOI_MASK, GPIOJ_MASK
};

/* Functions define ------------------------------------------------------------*/
static rt_err_t nu_port_check(rt_base_t pin)
{
    if ((pin < 0) || (pin >= (NU_PORT_CNT * GPIO_PIN_MAX)))
    {
        LOG_E("Over port group. %04x", (unsigned int)pin);
        return -RT_EINVAL;
    }

    if (!(pin_mask_tbl[NU_GET_PORT(pin)] & NU_GET_PIN_MASK(NU_GET_PINS(pin))))
    {
        LOG_E("Over port-pin group. %04x", (unsigned int)pin);
        return -RT_EINVAL;
    }

    return RT_EOK;
}

static rt_int32_t nu_find_irqindex(rt_uint32_t pin_index)
{
    rt_int32_t irqindex;
    rt_uint32_t pin_irq_status = g_pin_irq_mask;

    /* Find index of pin attached in pool. */
    while ((irqindex = nu_ctz(pin_irq_status)) < IRQ_MAX_NUM)
    {
        if (pin_irq_hdr_tab[irqindex].pin == (rt_base_t)pin_index)
        {
            return irqindex;
        }

        pin_irq_status &= ~(1UL << irqindex);
    }

    return -RT_ERROR;
}

static void pin_irq_hdr(rt_uint32_t irq_status, rt_uint32_t port_index)
{
    rt_int32_t irqindex;
    rt_int32_t i;
    rt_uint32_t pinindex = port_index * GPIO_PIN_MAX;

    while ((i = nu_ctz(irq_status)) < GPIO_PIN_MAX)
    {
        rt_uint32_t pin_mask = (1UL << i);
        irqindex = nu_find_irqindex(pinindex + (rt_uint32_t)i);
        if (irqindex >= 0)
        {
            if (pin_irq_hdr_tab[irqindex].hdr != RT_NULL)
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
    rt_base_t number = 0;
    const char *p;
    rt_base_t pin;

    /* Get pin number by name, such as PA.0, PF12 */
    if ((name == RT_NULL) || ((name[0] != 'P') && (name[0] != 'p')))
    {
        return -RT_EINVAL;
    }

    if ((name[1] >= 'A') && (name[1] <= 'J'))
    {
        port = name[1] - 'A';
    }
    else if ((name[1] >= 'a') && (name[1] <= 'j'))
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
        if ((*p < '0') || (*p > '9'))
        {
            return -RT_EINVAL;
        }
        number = (number * 10) + (*p - '0');
        if (number >= GPIO_PIN_MAX)
        {
            return -RT_EINVAL;
        }
        p++;
    }

    pin = (port * GPIO_PIN_MAX) + number;
    if (nu_port_check(pin) != RT_EOK)
    {
        return -RT_EINVAL;
    }

    return pin;
}

static void nu_gpio_mode(struct rt_device *device, rt_base_t pin, rt_uint8_t mode)
{
    GPIO_PORT port;
    rt_base_t level;

    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
    {
        return;
    }

    port = (GPIO_PORT)(GPIOA + (NU_GET_PORT(pin) * PORT_OFFSET));
    level = rt_hw_interrupt_disable();

    switch (mode)
    {
    case PIN_MODE_INPUT_PULLUP:
        GPIO_OpenBit(port, NU_GET_PIN_MASK(NU_GET_PINS(pin)), DIR_INPUT, PULL_UP);
        break;

    case PIN_MODE_INPUT_PULLDOWN:
        GPIO_OpenBit(port, NU_GET_PIN_MASK(NU_GET_PINS(pin)), DIR_INPUT, PULL_DOWN);
        break;

    case PIN_MODE_OUTPUT:
        GPIO_OpenBit(port, NU_GET_PIN_MASK(NU_GET_PINS(pin)), DIR_OUTPUT, NO_PULL_UP);
        break;

    case PIN_MODE_INPUT:
        GPIO_OpenBit(port, NU_GET_PIN_MASK(NU_GET_PINS(pin)), DIR_INPUT, NO_PULL_UP);
        break;

    case PIN_MODE_OUTPUT_OD:
    default:
        rt_hw_interrupt_enable(level);
        LOG_W("Open-drain is not supported.(%lu, %lu, %u)",
              (unsigned long)NU_GET_PORT(pin),
              (unsigned long)NU_GET_PINS(pin),
              (unsigned int)mode);
        return;
    }

    rt_hw_interrupt_enable(level);
}

static void nu_gpio_write(struct rt_device *device, rt_base_t pin, rt_uint8_t value)
{
    GPIO_PORT port;
    rt_base_t level;

    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
    {
        return;
    }

    port = (GPIO_PORT)(GPIOA + (NU_GET_PORT(pin) * PORT_OFFSET));
    level = rt_hw_interrupt_disable();

    if (value)
    {
        GPIO_SetBit(port, NU_GET_PIN_MASK(NU_GET_PINS(pin)));
    }
    else
    {
        GPIO_ClrBit(port, NU_GET_PIN_MASK(NU_GET_PINS(pin)));
    }

    rt_hw_interrupt_enable(level);
}

static rt_ssize_t nu_gpio_read(struct rt_device *device, rt_base_t pin)
{
    GPIO_PORT port;

    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
    {
        return -RT_EINVAL;
    }

    port = (GPIO_PORT)(GPIOA + (NU_GET_PORT(pin) * PORT_OFFSET));

    return GPIO_ReadBit(port, NU_GET_PIN_MASK(NU_GET_PINS(pin)));
}

static rt_err_t nu_gpio_attach_irq(struct rt_device *device, rt_int32_t pin, rt_uint8_t mode, void (*hdr)(void *args), void *args)
{
    rt_base_t level;
    rt_int32_t irqindex;

    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
    {
        return -RT_EINVAL;
    }

    level = rt_hw_interrupt_disable();

    /* Find index of pin already attached in pool. */
    if ((irqindex = nu_find_irqindex((rt_uint32_t)pin)) >= 0)
    {
        goto exit_nu_gpio_attach_irq;
    }

    /* Find available index in pool. */
    if ((irqindex = nu_cto(g_pin_irq_mask)) < IRQ_MAX_NUM)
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

    g_pin_irq_mask |= (1UL << irqindex);
    rt_hw_interrupt_enable(level);

    return RT_EOK;
}

static rt_err_t nu_gpio_detach_irq(struct rt_device *device, rt_int32_t pin)
{
    rt_base_t level;
    rt_int32_t irqindex;
    rt_uint32_t pin_irq_status;
    GPIO_PORT port;

    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
    {
        return -RT_EINVAL;
    }

    port = (GPIO_PORT)(GPIOA + (NU_GET_PORT(pin) * PORT_OFFSET));
    level = rt_hw_interrupt_disable();

    GPIO_DisableTriggerType(port, NU_GET_PIN_MASK(NU_GET_PINS(pin)));

    pin_irq_status = g_pin_irq_mask;

    /* Find index of pin attached in pool. */
    while ((irqindex = nu_ctz(pin_irq_status)) < IRQ_MAX_NUM)
    {
        if (pin_irq_hdr_tab[irqindex].pin == pin)
        {
            pin_irq_hdr_tab[irqindex].pin = PIN_IRQ_PIN_NONE;
            pin_irq_hdr_tab[irqindex].hdr = RT_NULL;
            pin_irq_hdr_tab[irqindex].mode = PIN_IRQ_MODE_RISING;
            pin_irq_hdr_tab[irqindex].args = RT_NULL;
            g_pin_irq_mask &= ~(1UL << irqindex);
            break;
        }
        pin_irq_status &= ~(1UL << irqindex);
    }

    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

static void nu_gpio_isr(int vector, void *param)
{
    int i;
    rt_uint32_t int_status_port;

    RT_UNUSED(vector);
    RT_UNUSED(param);

    int_status_port = inpw(REG_GPIO_ISR) | ~((1UL << MAX_PORT) - 1UL);
    while ((i = nu_ctz(int_status_port)) < MAX_PORT)
    {
        rt_uint32_t port_mask = (1UL << i);
        rt_uint32_t int_status_pins = inpw(REG_GPIOA_ISR + (PORT_OFFSET * i));

        /* Clear interrupt flag before invoking callback so new edges are not lost. */
        outpw(REG_GPIOA_ISR + (PORT_OFFSET * i), int_status_pins);

        /* Invoke pins status and port number */
        pin_irq_hdr(int_status_pins, (rt_uint32_t)i);

        /* Clear the served bit. */
        int_status_port &= ~port_mask;
    }
}

static rt_err_t nu_gpio_irq_enable(struct rt_device *device, rt_base_t pin, rt_uint8_t enabled)
{
    GPIO_PORT port;
    GPIO_TRIGGER_TYPE trigger_type;
    rt_base_t level;
    rt_int32_t irqindex;
    rt_err_t ret = RT_EOK;

    RT_UNUSED(device);

    if (nu_port_check(pin) != RT_EOK)
    {
        return -RT_EINVAL;
    }

    level = rt_hw_interrupt_disable();

    irqindex = nu_find_irqindex((rt_uint32_t)pin);
    if (irqindex < 0)
    {
        ret = -RT_ERROR;
        goto exit_nu_gpio_irq_enable;
    }

    port = (GPIO_PORT)(GPIOA + (NU_GET_PORT(pin) * PORT_OFFSET));

    if (enabled == PIN_IRQ_ENABLE)
    {
        switch (pin_irq_hdr_tab[irqindex].mode)
        {
        case PIN_IRQ_MODE_RISING:
            trigger_type = RISING;
            break;

        case PIN_IRQ_MODE_FALLING:
            trigger_type = FALLING;
            break;

        case PIN_IRQ_MODE_RISING_FALLING:
            trigger_type = BOTH_EDGE;
            break;

        case PIN_IRQ_MODE_HIGH_LEVEL:
            trigger_type = HIGH;
            break;

        case PIN_IRQ_MODE_LOW_LEVEL:
            trigger_type = LOW;
            break;

        default:
            ret = -RT_EINVAL;
            goto exit_nu_gpio_irq_enable;
        }
        GPIO_EnableTriggerType(port, NU_GET_PIN_MASK(NU_GET_PINS(pin)), trigger_type);
    }
    else
    {
        GPIO_DisableTriggerType(port, NU_GET_PIN_MASK(NU_GET_PINS(pin)));
    }

exit_nu_gpio_irq_enable:

    rt_hw_interrupt_enable(level);
    return ret;
}

static int rt_hw_gpio_init(void)
{
    rt_int32_t irqindex;

    for (irqindex = 0; irqindex < IRQ_MAX_NUM; irqindex++)
    {
        pin_irq_hdr_tab[irqindex].pin = PIN_IRQ_PIN_NONE;
        pin_irq_hdr_tab[irqindex].hdr = RT_NULL;
        pin_irq_hdr_tab[irqindex].mode = PIN_IRQ_MODE_RISING;
        pin_irq_hdr_tab[irqindex].args = RT_NULL;
    }

    nu_sys_ipclk_enable(GPIOCKEN);

    rt_hw_interrupt_install(IRQ_GPIO, nu_gpio_isr, RT_NULL, "gpio");
    rt_hw_interrupt_set_type(IRQ_GPIO, HIGH_LEVEL_SENSITIVE);
    rt_hw_interrupt_umask(IRQ_GPIO);

    return rt_device_pin_register("gpio", &nu_gpio_ops, RT_NULL);
}
INIT_BOARD_EXPORT(rt_hw_gpio_init);

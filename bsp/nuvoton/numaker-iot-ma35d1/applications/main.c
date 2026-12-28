/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtthread.h>
#include <rtdevice.h>

#if defined(RT_USING_PIN)

/* Defined LED pins */
#define LED_0   "PN.6"
#define LED_1   "PN.7"
#define LED_2   "PN.10"

/* Defined KEY pins */
#define KEY_0   "PN.2"
#define KEY_1   "PN.3"
#define KEY_2   "PN.12"
#define KEY_3   "PN.13"

static rt_base_t s_led1_pin = -1;
static rt_base_t s_led2_pin = -1;
static volatile rt_uint8_t s_key_events[4] = { 0 };

static void nu_button_cb(void *args)
{
    rt_ubase_t key_id = (rt_ubase_t)args;

    if (key_id < 4U)
    {
        s_key_events[key_id] = 1U;
    }

    switch (key_id)
    {
    case 0:
        if (s_led1_pin >= 0)
        {
            rt_pin_write(s_led1_pin, PIN_HIGH);
        }
        break;
    case 1:
        if (s_led1_pin >= 0)
        {
            rt_pin_write(s_led1_pin, PIN_LOW);
        }
        break;
    case 2:
        if (s_led2_pin >= 0)
        {
            rt_pin_write(s_led2_pin, PIN_HIGH);
        }
        break;
    case 3:
        if (s_led2_pin >= 0)
        {
            rt_pin_write(s_led2_pin, PIN_LOW);
        }
        break;
    default:
        break;
    }
}

static void nu_button_init(void)
{
    static const char *const key_names[4] = { KEY_0, KEY_1, KEY_2, KEY_3 };
    rt_ubase_t i;

    for (i = 0; i < 4; i++)
    {
        rt_base_t pin = rt_pin_get(key_names[i]);
        if (pin >= 0)
        {
            rt_pin_mode(pin, PIN_MODE_INPUT_PULLUP);
            rt_pin_attach_irq(pin, PIN_IRQ_MODE_FALLING, nu_button_cb, (void *)i);
            rt_pin_irq_enable(pin, PIN_IRQ_ENABLE);
        }
    }
}

static void nu_button_poll_log(void)
{
    rt_uint32_t i;

    for (i = 0; i < 4U; i++)
    {
        if (s_key_events[i] != 0U)
        {
            s_key_events[i] = 0U;
            rt_kprintf("KEY_%u pressed\n", (unsigned int)i);
        }
    }
}

int main(int argc, char **argv)
{
    rt_base_t led0 = rt_pin_get(LED_0);
    rt_uint32_t step;
    rt_uint8_t led_level = PIN_HIGH;

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    s_led1_pin = rt_pin_get(LED_1);
    s_led2_pin = rt_pin_get(LED_2);

    if (s_led1_pin >= 0)
    {
        rt_pin_mode(s_led1_pin, PIN_MODE_OUTPUT);
    }
    if (s_led2_pin >= 0)
    {
        rt_pin_mode(s_led2_pin, PIN_MODE_OUTPUT);
    }

    nu_button_init();

    if (led0 >= 0)
    {
        rt_pin_mode(led0, PIN_MODE_OUTPUT);
    }

    while (1)
    {
        if (led0 >= 0)
        {
            rt_pin_write(led0, led_level);
            led_level = (led_level == PIN_HIGH) ? PIN_LOW : PIN_HIGH;
        }

        for (step = 0; step < 10U; step++)
        {
            nu_button_poll_log();
            rt_thread_mdelay(50);
        }
    }

    return 0;
}

#else

int main(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    while (1)
    {
        rt_thread_mdelay(1000);
    }

    return 0;
}

#endif

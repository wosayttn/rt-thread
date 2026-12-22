/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>
#include <rtdevice.h>

#if defined(RT_USING_PIN)

/* defined the LED_R pin: PB13 */
#define LED_R "PB.13"

/* defined the LED_Y pin: PB8 */
#define LED_Y "PB.8"

/* defined the Key1 pin: PE10 */
#define KEY_1 "PE.10"

/* defined the Key2 pin: PE12 */
#define KEY_2 "PE.12"

static rt_base_t s_led_y_pin = -1;
static rt_base_t s_key1_pin = -1;
static rt_base_t s_key2_pin = -1;

static void nu_button_cb(void *args)
{
    rt_base_t key_pin = *((rt_base_t *)args);

    if (s_led_y_pin < 0)
    {
        return;
    }

    if (key_pin == s_key1_pin)
    {
        rt_pin_write(s_led_y_pin, PIN_HIGH);
    }
    else if (key_pin == s_key2_pin)
    {
        rt_pin_write(s_led_y_pin, PIN_LOW);
    }
}

#endif

int main(void)
{
#if defined(RT_USING_PIN)
    int counter = 1000;
    rt_base_t led_r_pin = rt_pin_get(LED_R);

    s_led_y_pin = rt_pin_get(LED_Y);
    s_key1_pin = rt_pin_get(KEY_1);
    s_key2_pin = rt_pin_get(KEY_2);

    if (led_r_pin >= 0)
    {
        rt_pin_mode(led_r_pin, PIN_MODE_OUTPUT);
    }

    if (s_led_y_pin >= 0)
    {
        rt_pin_mode(s_led_y_pin, PIN_MODE_OUTPUT);
    }

    if (s_key1_pin >= 0)
    {
        rt_pin_mode(s_key1_pin, PIN_MODE_INPUT_PULLUP);
        if (rt_pin_attach_irq(s_key1_pin, PIN_IRQ_MODE_FALLING, nu_button_cb, &s_key1_pin) == RT_EOK)
        {
            rt_pin_irq_enable(s_key1_pin, PIN_IRQ_ENABLE);
        }
    }

    if (s_key2_pin >= 0)
    {
        rt_pin_mode(s_key2_pin, PIN_MODE_INPUT_PULLUP);
        if (rt_pin_attach_irq(s_key2_pin, PIN_IRQ_MODE_FALLING, nu_button_cb, &s_key2_pin) == RT_EOK)
        {
            rt_pin_irq_enable(s_key2_pin, PIN_IRQ_ENABLE);
        }
    }

    while (counter--)
    {
        if (led_r_pin >= 0)
        {
            rt_pin_write(led_r_pin, PIN_HIGH);
        }
        rt_thread_mdelay(100);
        if (led_r_pin >= 0)
        {
            rt_pin_write(led_r_pin, PIN_LOW);
        }
        rt_thread_mdelay(100);
    }
#endif

    return 0;
}


/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>
#include <rtdevice.h>

#if defined(RT_USING_PIN)

/* defined the LED_G1 pin: PC3 */
#define LED_G1 "PC.3"

/* defined the LED_G2 pin: PC11 */
#define LED_G2 "PC.11"

/* defined the BUTTON pin: PC15 */
#define BUTTON "PC.15"

static rt_base_t s_led_g1_pin = -1;
static rt_base_t s_button_pin = -1;

static void nu_button_cb(void *args)
{
    static rt_bool_t toggle = RT_FALSE;
    rt_base_t key_pin = *((rt_base_t *)args);

    if ((key_pin == s_button_pin) && (s_led_g1_pin >= 0))
    {
        toggle = !toggle;
        rt_pin_write(s_led_g1_pin, toggle ? PIN_HIGH : PIN_LOW);
    }
}
#endif

int main(void)
{
#if defined(RT_USING_PIN)
    int counter = 1000;
    rt_base_t led_g2_pin = rt_pin_get(LED_G2);

    s_led_g1_pin = rt_pin_get(LED_G1);
    s_button_pin = rt_pin_get(BUTTON);

    if (s_led_g1_pin >= 0)
    {
        rt_pin_mode(s_led_g1_pin, PIN_MODE_OUTPUT);
    }

    if (led_g2_pin >= 0)
    {
        rt_pin_mode(led_g2_pin, PIN_MODE_OUTPUT);
    }

    if (s_button_pin >= 0)
    {
        rt_pin_mode(s_button_pin, PIN_MODE_INPUT_PULLUP);
        if (rt_pin_attach_irq(s_button_pin, PIN_IRQ_MODE_FALLING, nu_button_cb, &s_button_pin) == RT_EOK)
        {
            rt_pin_irq_enable(s_button_pin, PIN_IRQ_ENABLE);
        }
    }

    while (counter--)
    {
        if (led_g2_pin >= 0)
        {
            rt_pin_write(led_g2_pin, PIN_HIGH);
        }
        rt_thread_mdelay(200);
        if (led_g2_pin >= 0)
        {
            rt_pin_write(led_g2_pin, PIN_LOW);
        }
        rt_thread_mdelay(200);
    }
#endif

    return 0;
}


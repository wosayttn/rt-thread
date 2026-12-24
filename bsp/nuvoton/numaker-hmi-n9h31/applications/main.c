/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtthread.h>
#include <rtdevice.h>

/* Defined on-board LEDs for NuMaker-HMI-N9H31 */
#define LED_1 "PI.10"
#define LED_2 "PF.10"

int main(void)
{
#if defined(RT_USING_PIN)
    rt_base_t led1_pin = rt_pin_get(LED_1);
    rt_base_t led2_pin = rt_pin_get(LED_2);

    if (led1_pin >= 0)
    {
        rt_pin_mode(led1_pin, PIN_MODE_OUTPUT);
    }

    if (led2_pin >= 0)
    {
        rt_pin_mode(led2_pin, PIN_MODE_OUTPUT);
    }

    while (1)
    {
        if (led1_pin >= 0)
        {
            rt_pin_write(led1_pin, PIN_HIGH);
        }
        if (led2_pin >= 0)
        {
            rt_pin_write(led2_pin, PIN_LOW);
        }
        rt_thread_mdelay(500);

        if (led1_pin >= 0)
        {
            rt_pin_write(led1_pin, PIN_LOW);
        }
        if (led2_pin >= 0)
        {
            rt_pin_write(led2_pin, PIN_HIGH);
        }
        rt_thread_mdelay(500);
    }
#else
    return 0;
#endif
}


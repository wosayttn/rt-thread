/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtthread.h>
#include <rtdevice.h>

#if defined(RT_USING_PIN)

/* Defined the LED_0 pin: PJ.14 */
#define LED_0   "PJ.14"

int main(int argc, char **argv)
{
    rt_base_t led0 = rt_pin_get(LED_0);

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (led0 >= 0)
    {
        rt_pin_mode(led0, PIN_MODE_OUTPUT);

        while (1)
        {
            rt_pin_write(led0, PIN_HIGH);
            rt_thread_mdelay(500);
            rt_pin_write(led0, PIN_LOW);
            rt_thread_mdelay(500);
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

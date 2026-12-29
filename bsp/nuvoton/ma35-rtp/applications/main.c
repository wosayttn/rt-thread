/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtthread.h>
#include <rtdevice.h>

#if defined(RT_USING_PIN)
/* Defined the LED_1 pin: PJ.15 (delegated to SUBM via SSPCC) */
#define LED_1   "PJ.15"
#endif

int main(int argc, char **argv)
{
    int counter = 10000;
#if defined(RT_USING_PIN)
    rt_base_t led1 = rt_pin_get(LED_1);

    if (led1 >= 0)
    {
        rt_pin_mode(led1, PIN_MODE_OUTPUT);
    }
#endif

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    while (counter--)
    {
        rt_kprintf("Hello! MA35-RTP.\n");

#if defined(RT_USING_PIN)
        if (led1 >= 0)
        {
            rt_pin_write(led1, PIN_HIGH);
            rt_thread_mdelay(1000);
            rt_pin_write(led1, PIN_LOW);
            rt_thread_mdelay(1000);
        }
        else
        {
            rt_thread_mdelay(1000);
        }
#else
        rt_thread_mdelay(1000);
#endif
    }

    return 0;
}

/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>
#include <rtdevice.h>

/* defined the LEDR pin: PD.3 */
#define LEDR   "PD.3"

int main(int argc, char **argv)
{
#if defined(RT_USING_PIN)
    int counter = 100;
    rt_base_t pin_ledr = rt_pin_get(LEDR);

    /* set LEDR pin mode to output */
    rt_pin_mode(pin_ledr, PIN_MODE_OUTPUT);

    while (counter--)
    {
        rt_pin_write(pin_ledr, PIN_HIGH);
        rt_thread_mdelay(500);
        rt_pin_write(pin_ledr, PIN_LOW);
        rt_thread_mdelay(500);
    }
#endif

    return 0;
}

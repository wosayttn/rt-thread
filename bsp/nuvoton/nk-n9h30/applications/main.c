/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>
#include <rtdevice.h>

#if defined(RT_USING_PIN)

/* defined the INDICATOR_LED pin: PH2 */
#define INDICATOR_LED   "PH.2"

#define MATRIX_COL_NUM  2
#define MATRIX_ROW_NUM  3

/* defined the KEY_COL_0 pin: PB4 */
#define KEY_COL_0       "PB.4"

/* defined the KEY_COL_1 pin: PB5 */
#define KEY_COL_1       "PB.5"

/* defined the KEY_ROW_0 pin: PF10 */
#define KEY_ROW_0       "PF.10"

/* defined the KEY_ROW_1 pin: PE15 */
#define KEY_ROW_1       "PE.15"

/* defined the KEY_ROW_2 pin: PE14 */
#define KEY_ROW_2       "PE.14"

static const char *szKeyMatrix_Col[MATRIX_COL_NUM] = { KEY_COL_0, KEY_COL_1 };
static const char *szKeyMatrix_Row[MATRIX_ROW_NUM] = { KEY_ROW_0, KEY_ROW_1, KEY_ROW_2 };
static rt_base_t au32KeyMatrix_Col[MATRIX_COL_NUM];
static rt_base_t au32KeyMatrix_Row[MATRIX_ROW_NUM];

static const char *szKeyLabel[MATRIX_COL_NUM * MATRIX_ROW_NUM] =
{
    "K1",
    "K2",
    "K3",
    "K4",
    "K5",
    "K6"
};

static void nu_key_matrix_cb(void *args)
{
    rt_uint32_t ri = (rt_uint32_t)(rt_ubase_t)args;
    int ci;

    if (ri >= MATRIX_ROW_NUM)
    {
        return;
    }

    for (ci = 0; ci < MATRIX_COL_NUM; ci++)
    {
        /* Find column bit is low. */
        if ((au32KeyMatrix_Col[ci] >= 0) && !rt_pin_read(au32KeyMatrix_Col[ci]))
        {
            break;
        }
    }

    if (ci < MATRIX_COL_NUM)
    {
        rt_kprintf("[%d %d] Pressed %s button.\n", ci, (int)ri, szKeyLabel[ci + MATRIX_COL_NUM * ri]);
    }
}

static void nu_key_matrix_switch(rt_uint32_t counter)
{
    int i;
    for (i = 0; i < MATRIX_COL_NUM; i++)
    {
        if (au32KeyMatrix_Col[i] >= 0)
        {
            rt_pin_write(au32KeyMatrix_Col[i], PIN_HIGH);
        }
    }
    if (au32KeyMatrix_Col[counter % MATRIX_COL_NUM] >= 0)
    {
        rt_pin_write(au32KeyMatrix_Col[counter % MATRIX_COL_NUM], PIN_LOW);
    }
}
#endif

int main(void)
{
#if defined(RT_USING_PIN)
    rt_uint32_t counter = 1;
    rt_base_t indicator_led = rt_pin_get(INDICATOR_LED);
    int i = 0;

    for (i = 0; i < MATRIX_ROW_NUM; i++)
    {
        au32KeyMatrix_Row[i] = rt_pin_get(szKeyMatrix_Row[i]);
        if (au32KeyMatrix_Row[i] >= 0)
        {
            rt_pin_mode(au32KeyMatrix_Row[i], PIN_MODE_INPUT_PULLUP);
            rt_pin_attach_irq(au32KeyMatrix_Row[i], PIN_IRQ_MODE_FALLING, nu_key_matrix_cb, (void *)(rt_ubase_t)i);
            rt_pin_irq_enable(au32KeyMatrix_Row[i], PIN_IRQ_ENABLE);
        }
    }

    for (i = 0; i < MATRIX_COL_NUM; i++)
    {
        au32KeyMatrix_Col[i] = rt_pin_get(szKeyMatrix_Col[i]);
        if (au32KeyMatrix_Col[i] >= 0)
        {
            rt_pin_mode(au32KeyMatrix_Col[i], PIN_MODE_OUTPUT);
        }
    }

    if (indicator_led >= 0)
    {
        rt_pin_mode(indicator_led, PIN_MODE_OUTPUT);
    }

    /* Toggle column pins in key matrix. */
    while (counter++ > 0)
    {
        if (indicator_led >= 0)
        {
            rt_pin_write(indicator_led, PIN_HIGH);
        }
        rt_thread_mdelay(200);
        if (indicator_led >= 0)
        {
            rt_pin_write(indicator_led, PIN_LOW);
        }
        rt_thread_mdelay(200);
        nu_key_matrix_switch(counter);
    }
#endif

    return 0;
}


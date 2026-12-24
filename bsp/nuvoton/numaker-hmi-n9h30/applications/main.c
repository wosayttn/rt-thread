/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>
#include <rtdevice.h>

#if defined(RT_USING_PIN)

/* defined the INDICATOR_LED pin: PH2 */
#define INDICATOR_LED "PH.2"

#define MATRIX_COL_NUM 2
#define MATRIX_ROW_NUM 3

/* defined the KEY_COL_0 pin: PB4 */
#define KEY_COL_0 "PB.4"

/* defined the KEY_COL_1 pin: PB5 */
#define KEY_COL_1 "PB.5"

/* defined the KEY_ROW_0 pin: PF10 */
#define KEY_ROW_0 "PF.10"

/* defined the KEY_ROW_1 pin: PE15 */
#define KEY_ROW_1 "PE.15"

/* defined the KEY_ROW_2 pin: PE14 */
#define KEY_ROW_2 "PE.14"

static const char * const s_key_col_names[MATRIX_COL_NUM] = { KEY_COL_0, KEY_COL_1 };
static const char * const s_key_row_names[MATRIX_ROW_NUM] = { KEY_ROW_0, KEY_ROW_1, KEY_ROW_2 };
static rt_base_t s_key_col_pins[MATRIX_COL_NUM] = { -1, -1 };
static rt_base_t s_key_row_pins[MATRIX_ROW_NUM] = { -1, -1, -1 };
static volatile rt_int32_t s_pressed_key_idx = -1;

static const char * const s_key_labels[MATRIX_COL_NUM * MATRIX_ROW_NUM] = {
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
    rt_uint32_t ci;

    if (ri >= MATRIX_ROW_NUM)
    {
        return;
    }

    for (ci = 0; ci < MATRIX_COL_NUM; ci++)
    {
        /* Find column bit that is driven low. */
        if ((s_key_col_pins[ci] >= 0) && (rt_pin_read(s_key_col_pins[ci]) == PIN_LOW))
        {
            s_pressed_key_idx = (rt_int32_t)(ci + (MATRIX_COL_NUM * ri));
            break;
        }
    }
}

static void nu_key_matrix_switch(rt_uint32_t counter)
{
    rt_uint32_t i;

    for (i = 0; i < MATRIX_COL_NUM; i++)
    {
        if (s_key_col_pins[i] >= 0)
        {
            rt_pin_write(s_key_col_pins[i], PIN_HIGH);
        }
    }
    if (s_key_col_pins[counter % MATRIX_COL_NUM] >= 0)
    {
        rt_pin_write(s_key_col_pins[counter % MATRIX_COL_NUM], PIN_LOW);
    }
}
#endif

int main(void)
{
#if defined(RT_USING_PIN)
    rt_uint32_t counter = 0;
    rt_base_t indicator_led = rt_pin_get(INDICATOR_LED);
    rt_uint32_t i;

    /* Configure column outputs before attaching/enabling row IRQs */
    for (i = 0; i < MATRIX_COL_NUM; i++)
    {
        s_key_col_pins[i] = rt_pin_get(s_key_col_names[i]);
        if (s_key_col_pins[i] >= 0)
        {
            rt_pin_mode(s_key_col_pins[i], PIN_MODE_OUTPUT);
            rt_pin_write(s_key_col_pins[i], PIN_HIGH);
        }
    }
    nu_key_matrix_switch(0);

    for (i = 0; i < MATRIX_ROW_NUM; i++)
    {
        s_key_row_pins[i] = rt_pin_get(s_key_row_names[i]);
        if (s_key_row_pins[i] >= 0)
        {
            rt_pin_mode(s_key_row_pins[i], PIN_MODE_INPUT_PULLUP);
            if (rt_pin_attach_irq(s_key_row_pins[i], PIN_IRQ_MODE_FALLING, nu_key_matrix_cb, (void *)(rt_ubase_t)i) == RT_EOK)
            {
                rt_pin_irq_enable(s_key_row_pins[i], PIN_IRQ_ENABLE);
            }
        }
    }

    if (indicator_led >= 0)
    {
        rt_pin_mode(indicator_led, PIN_MODE_OUTPUT);
    }

    /* Toggle column pins in key matrix and report key press outside ISR. */
    while (1)
    {
        rt_int32_t key_idx = s_pressed_key_idx;

        if (key_idx >= 0)
        {
            s_pressed_key_idx = -1;
            rt_kprintf("[%d %d] Pressed %s button.\n",
                       (int)(key_idx % MATRIX_COL_NUM),
                       (int)(key_idx / MATRIX_COL_NUM),
                       s_key_labels[key_idx]);
        }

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
        counter++;
        nu_key_matrix_switch(counter);
    }
#else
    return 0;
#endif
}

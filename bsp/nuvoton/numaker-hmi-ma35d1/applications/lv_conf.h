/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef LV_CONF_H
#define LV_CONF_H

#include "rtconfig.h"

#ifndef BSP_LCD_BPP
#define BSP_LCD_BPP 32
#endif
#ifndef BSP_LCD_WIDTH
#define BSP_LCD_WIDTH 1024
#endif
#ifndef BSP_LCD_HEIGHT
#define BSP_LCD_HEIGHT 600
#endif

#define LV_COLOR_DEPTH BSP_LCD_BPP
#define LV_HOR_RES_MAX BSP_LCD_WIDTH
#define LV_VER_RES_MAX BSP_LCD_HEIGHT

#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_USE_PERF_MONITOR   1

#endif /* LV_CONF_H */

/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NVTMEDIA_LOG_H__
#define __NVTMEDIA_LOG_H__

#include "NVTMedia_OSAL.h"

extern int g_NM_i32LogLevel;

#define DEF_NM_MSG_NONE         0
#define DEF_NM_MSG_ERROR        1
#define DEF_NM_MSG_INFO         2
#define DEF_NM_MSG_WARNING      3
#define DEF_NM_MSG_DEBUG        4
#define DEF_NM_MSG_ALL          5

#define NMLOG_ENTER() \
    do { \
        if (g_NM_i32LogLevel >= DEF_NM_MSG_ALL) { \
            nm_log_printf(DEF_NM_MSG_ALL, "NM[%-20s] : Enter...\n", __func__); \
        } \
    } while (0)

#define NMLOG_LEAVE() \
    do { \
        if (g_NM_i32LogLevel >= DEF_NM_MSG_ALL) { \
            nm_log_printf(DEF_NM_MSG_ALL, "NM[%-20s] : Leave...\n", __func__); \
        } \
    } while (0)

#define NMLOG_WARNING(...) \
    do { \
        if (g_NM_i32LogLevel >= DEF_NM_MSG_WARNING) { \
            nm_log_printf(DEF_NM_MSG_WARNING, __VA_ARGS__); \
        } \
    } while (0)

#define NMLOG_ERROR(...) \
    do { \
        if (g_NM_i32LogLevel >= DEF_NM_MSG_ERROR) { \
            nm_log_printf(DEF_NM_MSG_ERROR, __VA_ARGS__); \
        } \
    } while (0)

#define NMLOG_DEBUG(...) \
    do { \
        if (g_NM_i32LogLevel >= DEF_NM_MSG_DEBUG) { \
            nm_log_printf(DEF_NM_MSG_DEBUG, __VA_ARGS__); \
        } \
    } while (0)

#define NMLOG_INFO(...) \
    do { \
        if (g_NM_i32LogLevel >= DEF_NM_MSG_INFO) { \
            nm_log_printf(DEF_NM_MSG_INFO, __VA_ARGS__); \
        } \
    } while (0)

#endif /* __NVTMEDIA_LOG_H__ */

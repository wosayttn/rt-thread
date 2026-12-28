/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NVTMEDIA_UTIL_H__
#define __NVTMEDIA_UTIL_H__

#include <inttypes.h>

typedef enum
{
    eNM_UTIL_H264_NAL_UNKNOWN   = 0x00000000,
    eNM_UTIL_H264_NAL_SPS       = 0x00000001,
    eNM_UTIL_H264_NAL_PPS       = 0x00000002,
    eNM_UTIL_H264_NAL_I     = 0x00000004,
    eNM_UTIL_H264_NAL_P     = 0x00000008,
    eNM_UTIL_H264_NAL_AUD       = 0x00000010,
    eNM_UTIL_H264_NAL_SEI       = 0x00000020,
} E_NM_UTIL_H264_NALTYPE_MASK;

typedef struct
{
    E_NM_UTIL_H264_NALTYPE_MASK eNALType;
    uint32_t u32SPSOffset;
    uint32_t u32SPSStartCodeLen;
    uint32_t u32SPSLen;
    uint32_t u32PPSOffset;
    uint32_t u32PPSStartCodeLen;
    uint32_t u32PPSLen;
    uint32_t u32IPOffset;
    uint32_t u32IPStartCodeLen;
    uint32_t u32IPLen;
    uint32_t u32AUDOffset;
    uint32_t u32AUDStartCodeLen;
    uint32_t u32AUDLen;
    uint32_t u32SEIOffset;
    uint32_t u32SEIStartCodeLen;
    uint32_t u32SEILen;
} S_NM_UTIL_H264_FRAME_INFO;

// Parse H264 frame
void
NMUtil_ParseH264Frame(
    uint8_t *pu8BitStream,
    uint32_t u32BitStreamLen,
    S_NM_UTIL_H264_FRAME_INFO *psFrameInfo
);

uint16_t
NMUtil_GCD(
    uint16_t m1,
    uint16_t m2
);

E_NM_ERRNO
NMUtil_ParseJPEG(
    S_NM_VIDEO_CTX  *psVideoCtx,
    uint8_t *pu8Buf,
    uint32_t u32BufLen
);

char *
NMUtil_strdup(
    const char *szStr
);

uint64_t
NMUtil_GetTimeMilliSec(void);

char *
NMUtil_dirname(char *path);

char *
NMUtil_basename(
    char *name
);

void NMUtil_SetLogLevel(
    int i32LogLevel
);

#endif

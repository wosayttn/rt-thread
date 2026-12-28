/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NVTMEDIA_CONTEXT_H__
#define __NVTMEDIA_CONTEXT_H__

typedef enum
{
    eNM_CTX_VIDEO_UNKNOWN = -1,
    eNM_CTX_VIDEO_NONE,
    eNM_CTX_VIDEO_MJPG,
    eNM_CTX_VIDEO_H264,
    eNM_CTX_VIDEO_YUV422,       //Raw data format
    eNM_CTX_VIDEO_YUV422P,
    eNM_CTX_VIDEO_YUV420P_MB,
    eNM_CTX_VIDEO_RGB565,
    eNM_CTX_VIDEO_RGB888,
    eNM_CTX_VIDEO_NV12,
    eNM_CTX_VIDEO_END,
} E_NM_CTX_VIDEO_TYPE;

typedef enum
{
    eNM_CTX_AUDIO_UNKNOWN = -1,
    eNM_CTX_AUDIO_NONE,
    eNM_CTX_AUDIO_ALAW,
    eNM_CTX_AUDIO_ULAW,
    eNM_CTX_AUDIO_AAC,
    eNM_CTX_AUDIO_MP3,
    eNM_CTX_AUDIO_PCM_L16,      //Raw data format
    eNM_CTX_AUDIO_ADPCM,
    eNM_CTX_AUDIO_G726,
    eNM_CTX_AUDIO_END,
} E_NM_CTX_AUDIO_TYPE;


typedef struct
{
    E_NM_AAC_PROFILE eProfile;
    const uint8_t   *pu8AscData;
    uint32_t         u32AscSize;
} S_NM_AAC_CTX_PARAM;


//Used for H264 encoder. Optional
typedef struct
{
    E_NM_H264_PROFILE eProfile;

    uint32_t u32FixQuality; //Fixed quality(dynamic bitrate) (1(Better) ~ 52, Dynamic: 0 (According to bitrate))
    uint32_t u32FixBitrate; //Fixed bitrate kbps (dynamic quality) (default value is 1024 (1Mbps))
    uint32_t u32FixGOP;         //GOP (0: According to dest context frame rate, 1:All I frame, > 1: Fixed GOP)

    uint32_t u32MaxQuality; //Max quality for fixed bitrate  (1(Better) ~ 51). 0:default 50
    uint32_t u32MinQuality; //Min quality for fixed bitrate  (1(Better) ~ 51). 0:default 25

} S_NM_H264_CTX_PARAM;


typedef struct
{
    E_NM_CTX_VIDEO_TYPE eVideoType;     //video type
    uint32_t u32Width;                  //video width
    uint32_t u32Height;                 //video height
    uint32_t u32FrameRate;
    uint32_t u32BitRate;                //video bit rate

    uint8_t *pu8DataBuf;                //data buffer pointer
    uint32_t u32DataSize;               //data size
    uint32_t u32DataLimit;              //data buffer limit
    uint64_t u64DataTime;               //data time
    bool bKeyFrame;                     //key frame

    void *pvParamSet;                   //video parameter set
} S_NM_VIDEO_CTX;


typedef struct
{
    E_NM_CTX_AUDIO_TYPE eAudioType;     //audio type
    uint32_t u32SampleRate;             //audio sample rate
    uint32_t u32Channel;                //audio channel
    uint32_t u32SamplePerBlock;         //audio samples per block
    uint32_t u32BitRate;                //audio bit rate

    uint8_t *pu8DataBuf;                //data buffer pointer
    uint32_t u32DataSize;               //data size
    uint32_t u32DataLimit;              //data buffer limit
    uint64_t u64DataTime;               //data time
    bool bKeyFrame;                     //key frame

    void *pvParamSet;                   //audio parameter set
} S_NM_AUDIO_CTX;

/** @brief  Non-blocking callback function to flush audio/video context
 *
 *  @param[out] psAudioCtx      Audio context
 *
 *  @return none
 *
 */
typedef void
(*PFN_NM_AUDIOCTX_FLUSHCB)(
    S_NM_AUDIO_CTX  *psAudioCtx
);

/** @brief  Non-blocking callback function to flush audio/video context
 *
 *  @param[out] psVideoCtx      Video context
 *
 *  @return none
 *
 */
typedef void
(*PFN_NM_VIDEOCTX_FLUSHCB)(
    S_NM_VIDEO_CTX  *psVideoCtx
);

/** @brief  Non-blocking callback function to fill audio/video context
 *
 *  @param[out] psAudioCtx      Audio context
 *
 *  @return none
 *
 */
typedef bool
(*PFN_NM_AUDIOCTX_FILLCB)(
    S_NM_AUDIO_CTX  *psAudioCtx
);

/** @brief  Non-blocking callback function to fill audio/video context
 *
 *  @param[out] psVideoCtx      Video context
 *
 *  @return none
 *
 */
typedef bool
(*PFN_NM_VIDEOCTX_FILLCB)(
    S_NM_VIDEO_CTX  *psVideoCtx
);



#endif

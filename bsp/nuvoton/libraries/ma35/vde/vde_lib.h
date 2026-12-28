/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef _VDE_LIB_H_
#define _VDE_LIB_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** @addtogroup LIBRARY Library
  @{
*/

/** @addtogroup VDE_Library VDE Library
  @{
*/

/** @addtogroup VDE_EXPORTED_CONSTANTS VDE Exported Constants
  @{
*/

#define VDE_PP_MAX_WIDTH              1920   /*!< Maximum width of PP output */
#define VDE_PP_MAX_HEIGHT             1080   /*!< Maximum height of PP output */

#define VDE_OK                        0      /*!< No error */
#define VDE_ERR_LIB_SERIOUS           -1     /*!< A serious error. Some internal data corrupted */
#define VDE_ERR_MEMORY_OUT            -10    /*!< Out of memory */
#define VDE_ERR_NO_FREE_INSTANCE      -11    /*!< There are no free instances */
#define VDE_ERR_INVALID_INSTANCE      -12    /*!< Is not a valid instance */
#define VDE_ERR_NOT_SUPPORTED         -21    /*!< Function not supported */
#define VDE_ERR_INVALID_PARAM         -31    /*!< Invalid parameter */
#define VDE_ERR_OUT_REQUIRED          -32    /*!< Output buffer is required */
#define VDE_ERR_DEC_INIT              -100   /*!< H264/JPEG decoder initialization failed */
#define VDE_ERR_TIMEOUT               -101   /*!< H264/JPEG decode timeout */
#define VDE_ERR_DECODE                -102   /*!< H264/JPEG decode error */
#define VDE_ERR_BUS                   -103   /*!< System bus error */
#define VDE_ERR_BIT_STREAM            -104   /*!< Invalid or unsupported bit stream */
#define VDE_ERR_JPEG_YUV_ADDR         -151   /*!< JPEG PP is not enabled and YUV address required */
#define VDE_ERR_PP_INIT               -201   /*!< PP config failed */

#define VDE_PP_F_RGB888               1      /*!< Color format RGB888 */
#define VDE_PP_F_RGB565               2      /*!< Color format RGB565 */
#define VDE_PP_F_NV12                 3      /*!< Color format NV12 (YUV420) */
#define VDE_PP_F_YUV422               4      /*!< Color format YUV422 */

#define VDE_PP_ROTATION_NONE          0      /*!< PP output image no rotate */
#define VDE_PP_ROTATION_RIGHT_90      1      /*!< PP output image rotate right 90 degree */
#define VDE_PP_ROTATION_LEFT_90       2      /*!< PP output image rotate left 90 degree */
#define VDE_PP_ROTATION_HOR_FLIP      3      /*!< PP output image horizontal flip */
#define VDE_PP_ROTATION_VER_FLIP      4      /*!< PP output image vertical flip */
#define VDE_PP_ROTATION_180           5      /*!< PP output image rotate 180 degree */

#define VDE_WAIT_FOREVER              0xFFFFFFFFU

/*! @}*/ /* end of group VDE_EXPORTED_CONSTANTS */

typedef struct
{
    uint32_t u32ImgWidth;        /*!< width of frame buffer */
    uint32_t u32ImgHeight;       /*!< height of frame buffer */
    uint32_t u32FrameBufAddr;    /*!< 32-bit physical DMA start address of frame buffer */
    uint32_t u32FrameBufSize;    /*!< size of frame buffer in bytes */
} VDE_FLUSH_CXT;

/**
  * @brief  Picture flush callback invoked when a decoded frame is ready.
  * @note   Invoked while the VDE API mutex is held; callbacks MUST NOT
  *         re-enter VDE_* APIs on the same call stack.
  */
typedef void (*pfnPicFlush)(VDE_FLUSH_CXT *psVDEFlushCtx);

struct pp_params
{
    int      frame_buf_w;        /*!< width of frame buffer */
    int      frame_buf_h;        /*!< height of frame buffer */
    int      img_out_x;          /*!< image original point(x,y) on frame buffer */
    int      img_out_y;          /*!< image original point(x,y) on frame buffer */
    int      img_out_w;          /*!< image output width on frame buffer */
    int      img_out_h;          /*!< image output height on frame buffer */
    int      img_out_fmt;        /*!< image output format */
    int      rotation;           /*!< select image output rotation */
    uint32_t pp_out_dst;         /*!< 32-bit physical DMA bus address of PP output buffer (VA2PA) */
    uint32_t pp_out_dst_bufsize; /*!< PP output buffer size in bytes */
};                               /*!< VDE post-processing parameters */

typedef enum
{
    VDE_CODEC_H264,              /*!< Use H264 decoding */
    VDE_CODEC_JPEG               /*!< Use JPEG decoding */
} E_VDE_CODEC;

struct vde_osal_ops
{
    /* Mutex operations */
    void *(*mutex_create)(void);
    void (*mutex_delete)(void *mutex);
    int (*mutex_lock)(void *mutex, uint32_t timeout_ms);
    void (*mutex_unlock)(void *mutex);

    /* Event / completion operations (event_signal must be ISR-safe) */
    void *(*event_create)(void);
    void (*event_delete)(void *event);
    void (*event_reset)(void *event);
    int (*event_wait)(void *event, uint32_t timeout_ms);
    void (*event_signal)(void *event);

    /* Timing & optional logging */
    uint32_t (*get_tick_ms)(void);
    void (*udelay)(uint32_t us);
    void (*log)(const char *msg);

    /* Cache maintenance & DMA address translation */
    void (*dcache_clean)(void *addr, size_t size);
    void (*dcache_invalidate)(void *addr, size_t size);
    void (*dcache_clean_invalidate)(void *addr, size_t size);
    uintptr_t (*va_to_pa)(const void *vaddr);
    void *(*pa_to_va)(uintptr_t paddr);

    /* Interrupt controller operations */
    void (*irq_enable)(void);
    void (*irq_disable)(void);
};

struct vde_drv_cfg
{
    uintptr_t reg_base;                  /*!< VDE MMIO register base address */
    uint32_t buf_base;                   /*!< Contiguous DMA pool physical base address */
    uint32_t buf_size;                   /*!< Contiguous DMA pool size in bytes */
    const struct vde_osal_ops *osal;     /*!< Platform OSAL/Cache/IRQ operations */
};

/** @addtogroup VDE_EXPORTED_FUNCTIONS VDE Exported Functions
  @{
*/

/*------------------------------------------------------------------*/
/*  VDE Platform / Driver Lifecycle APIs                            */
/*------------------------------------------------------------------*/
int vde_register_osal(const struct vde_osal_ops *osal);
int vde_drv_init(const struct vde_drv_cfg *cfg);
void vde_drv_deinit(void);
int vde_irq_handler(void);
int vde_get_pool_stats(uint32_t *used_bytes, uint32_t *total_bytes);

/*------------------------------------------------------------------*/
/*  VDE Library APIs                                                */
/*------------------------------------------------------------------*/

/**
  * @brief    Initialize VDE library. It requires a large block
  *           of memory for H264 reference buffer. For 1080P H264
  *           decode, at least 32 MB memory is required, while for
  *           720P H264 decode, at least 26 MB memory is required.
  * @param[in]  buf_base   Physical base address of the memory block
  * @param[in]  buf_size   Size of memory block in bytes
  * @retval   0     Init OK
  * @retval   < 0   Failed. Refer to error code definitions.
  */
int VDE_DrvInit(uint32_t buf_base, uint32_t buf_size);

/**
  * @brief    Request a VDE decode instance from VDE library.
  * @param[in]  codec      VDE_CODEC_H264 or VDE_CODEC_JPEG
  * @param[in]  pic_flush  Optional picture flush callback (must not re-enter
  *                        VDE_* APIs on the same call stack)
  * @return   Handle (> 0) on success, or negative error code on failure.
  */
int VDE_Open(E_VDE_CODEC codec, pfnPicFlush pic_flush);

/**
  * @brief    Enable post-processing for the decode instance.
  * @param[in]  handle  Handle of the VDE decode instance
  * @param[in]  pp      PP output parameters (pp->pp_out_dst must be a 32-bit
  *                     physical DMA bus address obtained via VA2PA)
  * @retval   0     Success
  * @retval   < 0   Failed. Refer to error code definitions.
  */
int VDE_PostProcess(int handle, struct pp_params *pp);

/**
  * @brief    Perform decode. Decodes frame(s) and returns remaining
  *           length of input bit stream data.
  * @param[in]  handle   Handle of the VDE decode instance
  * @param[in]  in       Input bit stream
  * @param[in]  in_size  Length of the input bit stream
  * @param[out] out      Decode output buffer.
  *                      If PP is enabled and 'out' is NULL, VDE PP
  *                      outputs directly to the buffer configured by
  *                      VDE_PostProcess().
  * @param[out] remain   Remaining byte count of input bit stream (optional).
  * @retval   0     Success
  * @retval   < 0   Failed. Refer to error code definitions.
  */
int VDE_Decode(int handle, uint8_t *in, uint32_t in_size, uint8_t *out, uint32_t *remain);

/**
  * @brief    Close a VDE decode instance.
  * @param[in]  handle   Handle of the VDE decode instance to be closed
  * @retval   0     Success
  * @retval   < 0   Failed. Refer to error code definitions.
  */
int VDE_Close(int handle);

/*! @}*/ /* end of group VDE_EXPORTED_FUNCTIONS */

/*! @}*/ /* end of group VDE_Library */

/*! @}*/ /* end of group LIBRARY */

#ifdef __cplusplus
}
#endif

#endif /* _VDE_LIB_H_ */

/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_CRYPTO)

#include "NuMicro.h"
#include "drv_common.h"
#include "drv_sys.h"
#include "nu_bitutil.h"
#include <rtdevice.h>
#if defined(RT_USING_HWCRYPTO)
#include <drivers/crypto.h>
#endif
#include <rthw.h>
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.crypto"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define NU_CRYPTO_DMA_ALIGN     (64U)
#define NU_CRYPTO_TIMEOUT_MS    (1000U)
#define REG_SYS_CHIPCFG         (SYS_BASE + 0x1F4UL)
#define REG_TSI_CLK_APBCLK0     (TSI_CLK_BASE + 0x04UL)
#define TSI_CLK_CRPTCKEN_Msk    (1UL << 12)
#define TSI_CLK_TRNGCKEN_Msk    (1UL << 25)

#define NU_CRYPTO_DMA_ADDR(x)   ((uint32_t)VA2PA(x))

/* Types / Structures ---------------------------------------------------------*/
#if defined(RT_USING_HWCRYPTO)

#if defined(RT_HWCRYPTO_USING_SHA1) || defined(RT_HWCRYPTO_USING_SHA2)
typedef struct
{
    rt_uint8_t *pu8Buf;
    rt_size_t   u32Len;
    rt_size_t   u32Cap;
} S_SHA_CONTEXT;
#endif

#if defined(RT_HWCRYPTO_USING_GCM)
typedef struct
{
    rt_uint8_t   *pu8Add;
    rt_size_t     u32AddLen;
    rt_uint8_t   *pu8Payload;
    rt_size_t     u32PayloadLen;
    rt_size_t     u32PayloadCap;
    hwcrypto_mode eMode;
    rt_uint8_t    au8Tag[16];
    rt_bool_t     bHasTag;
} S_GCM_CONTEXT;
#endif

#endif /* defined(RT_USING_HWCRYPTO) */

/* Static Function Prototypes ------------------------------------------------*/
static void nu_crypto_isr(int vector, void *param);

#if defined(RT_USING_HWCRYPTO)
static rt_err_t nu_hwcrypto_create(struct rt_hwcrypto_ctx *ctx);
static void nu_hwcrypto_destroy(struct rt_hwcrypto_ctx *ctx);
static rt_err_t nu_hwcrypto_clone(struct rt_hwcrypto_ctx *des, const struct rt_hwcrypto_ctx *src);
static void nu_hwcrypto_reset(struct rt_hwcrypto_ctx *ctx);
#endif

/* Static Variables ----------------------------------------------------------*/
static struct rt_semaphore s_sem_prng;
static struct rt_semaphore s_sem_aes;
static struct rt_semaphore s_sem_hmac;
static volatile rt_uint32_t s_u32AesErr = 0U;
static volatile rt_uint32_t s_u32ShaErr = 0U;
static rt_bool_t s_bCryptoHwReady = RT_FALSE;

#if defined(RT_USING_HWCRYPTO)
static struct rt_hwcrypto_device s_nu_hwcrypto_dev;

static const struct rt_hwcrypto_ops nu_hwcrypto_ops =
{
    .create  = nu_hwcrypto_create,
    .destroy = nu_hwcrypto_destroy,
    .copy    = nu_hwcrypto_clone,
    .reset   = nu_hwcrypto_reset,
};

#if defined(RT_HWCRYPTO_USING_AES) || defined(RT_HWCRYPTO_USING_GCM)
static struct rt_mutex s_aes_mutex;
#endif

#if defined(RT_HWCRYPTO_USING_SHA1) || defined(RT_HWCRYPTO_USING_SHA2)
static struct rt_mutex s_sha_mutex;
#endif

#if defined(RT_HWCRYPTO_USING_RNG)
static struct rt_mutex s_prng_mutex;
#endif
#endif /* defined(RT_USING_HWCRYPTO) */

/* Functions Implementation --------------------------------------------------*/
static void nu_crypto_isr(int vector, void *param)
{
    rt_uint32_t intsts = CRYPTO->INTSTS;

    RT_UNUSED(vector);
    RT_UNUSED(param);

    if (intsts & (CRYPTO_INTSTS_PRNGIF_Msk | CRYPTO_INTSTS_PRNGEIF_Msk))
    {
        CRYPTO->INTSTS = (CRYPTO_INTSTS_PRNGIF_Msk | CRYPTO_INTSTS_PRNGEIF_Msk);
        rt_sem_release(&s_sem_prng);
    }

    if (intsts & (CRYPTO_INTSTS_AESIF_Msk | CRYPTO_INTSTS_AESEIF_Msk))
    {
        s_u32AesErr = intsts & CRYPTO_INTSTS_AESEIF_Msk;
        CRYPTO->INTSTS = (CRYPTO_INTSTS_AESIF_Msk | CRYPTO_INTSTS_AESEIF_Msk);
        rt_sem_release(&s_sem_aes);
    }

    if (intsts & (CRYPTO_INTSTS_HMACIF_Msk | CRYPTO_INTSTS_HMACEIF_Msk))
    {
        s_u32ShaErr = intsts & CRYPTO_INTSTS_HMACEIF_Msk;
        CRYPTO->INTSTS = (CRYPTO_INTSTS_HMACIF_Msk | CRYPTO_INTSTS_HMACEIF_Msk);
        rt_sem_release(&s_sem_hmac);
    }

    if (intsts & (CRYPTO_INTSTS_ECCIF_Msk | CRYPTO_INTSTS_ECCEIF_Msk))
    {
        CRYPTO->INTSTS = (CRYPTO_INTSTS_ECCIF_Msk | CRYPTO_INTSTS_ECCEIF_Msk);
    }
}

#if defined(RT_USING_HWCRYPTO)

#if defined(RT_HWCRYPTO_USING_AES) || defined(RT_HWCRYPTO_USING_GCM)
static rt_err_t nu_aes_parse_key_size(rt_uint16_t key_bitlen, rt_uint32_t *pu32KeySize)
{
    if (key_bitlen == 128U)
    {
        *pu32KeySize = AES_KEY_SIZE_128;
        return RT_EOK;
    }
    if (key_bitlen == 192U)
    {
        *pu32KeySize = AES_KEY_SIZE_192;
        return RT_EOK;
    }
    if (key_bitlen == 256U)
    {
        *pu32KeySize = AES_KEY_SIZE_256;
        return RT_EOK;
    }
    return -RT_EINVAL;
}

static void nu_aes_load_key_be(const rt_uint8_t *pu8Key, rt_uint32_t u32KeySize, rt_uint32_t au32SwapKey[8])
{
    au32SwapKey[0] = nu_get32_be(&pu8Key[0]);
    au32SwapKey[1] = nu_get32_be(&pu8Key[4]);
    au32SwapKey[2] = nu_get32_be(&pu8Key[8]);
    au32SwapKey[3] = nu_get32_be(&pu8Key[12]);

    if ((u32KeySize == AES_KEY_SIZE_192) || (u32KeySize == AES_KEY_SIZE_256))
    {
        au32SwapKey[4] = nu_get32_be(&pu8Key[16]);
        au32SwapKey[5] = nu_get32_be(&pu8Key[20]);
    }

    if (u32KeySize == AES_KEY_SIZE_256)
    {
        au32SwapKey[6] = nu_get32_be(&pu8Key[24]);
        au32SwapKey[7] = nu_get32_be(&pu8Key[28]);
    }
}
#endif /* defined(RT_HWCRYPTO_USING_AES) || defined(RT_HWCRYPTO_USING_GCM) */

#if defined(RT_HWCRYPTO_USING_AES)
static rt_bool_t nu_crypto_dma_buf_ok(const void *buf, rt_size_t len)
{
    rt_ubase_t addr = (rt_ubase_t)buf;
    rt_ubase_t pa = VA2PA(buf);

    if (buf == RT_NULL)
    {
        return RT_FALSE;
    }
    if (((addr & (NU_CRYPTO_DMA_ALIGN - 1U)) != 0U) ||
        ((len & (NU_CRYPTO_DMA_ALIGN - 1U)) != 0U))
    {
        return RT_FALSE;
    }
    if ((pa < 0x80000000UL) || (pa > 0xFFFFFFFFUL) || ((len > 0U) && ((pa + len - 1U) > 0xFFFFFFFFUL)))
    {
        return RT_FALSE;
    }
    return RT_TRUE;
}

static rt_err_t nu_aes_crypt_run(rt_bool_t bEncrypt,
                                 rt_uint32_t u32OpMode,
                                 const rt_uint8_t *pu8Key,
                                 rt_uint32_t u32KeySize,
                                 rt_uint8_t *pu8IV,
                                 const rt_uint8_t *pu8InData,
                                 rt_uint8_t *pu8OutData,
                                 rt_uint32_t u32DataLen)
{
    rt_uint32_t au32SwapKey[8] = { 0 };
    rt_uint32_t au32SwapIV[4] = { 0 };
    rt_size_t u32AlignedLen = RT_ALIGN(u32DataLen, NU_CRYPTO_DMA_ALIGN);
    rt_err_t result;
    rt_err_t aes_ret = RT_EOK;

    if (!s_bCryptoHwReady)
    {
        return -RT_ENOSYS;
    }

    nu_aes_load_key_be(pu8Key, u32KeySize, au32SwapKey);
    au32SwapIV[0] = nu_get32_be(&pu8IV[0]);
    au32SwapIV[1] = nu_get32_be(&pu8IV[4]);
    au32SwapIV[2] = nu_get32_be(&pu8IV[8]);
    au32SwapIV[3] = nu_get32_be(&pu8IV[12]);

    result = rt_mutex_take(&s_aes_mutex, RT_WAITING_FOREVER);
    RT_ASSERT(result == RT_EOK);

    AES_Open(CRYPTO, bEncrypt ? AES_MODE_ENCRYPT : AES_MODE_DECRYPT, u32OpMode, u32KeySize, AES_IN_OUT_SWAP);
    AES_SetKey(CRYPTO, au32SwapKey, u32KeySize);
    AES_SetInitVect(CRYPTO, au32SwapIV);
    AES_SetDMATransfer(CRYPTO, 0U, 0U, NU_CRYPTO_DMA_ADDR(pu8InData), NU_CRYPTO_DMA_ADDR(pu8OutData), u32DataLen);

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, (void *)pu8InData, (int)u32AlignedLen);
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)pu8OutData, (int)u32AlignedLen);
#else
    RT_UNUSED(u32AlignedLen);
#endif

    s_u32AesErr = 0U;
    AES_CLR_INT_FLAG(CRYPTO);
    result = rt_sem_control(&s_sem_aes, RT_IPC_CMD_RESET, RT_NULL);
    RT_ASSERT(result == RT_EOK);

    AES_Start(CRYPTO, 0, CRYPTO_DMA_ONE_SHOT);

    result = rt_sem_take(&s_sem_aes, rt_tick_from_millisecond(NU_CRYPTO_TIMEOUT_MS));
    if (result != RT_EOK)
    {
        LOG_E("AES DMA timeout");
        CRYPTO->AES_CTL |= CRYPTO_AES_CTL_STOP_Msk;
        AES_CLR_INT_FLAG(CRYPTO);
        rt_mutex_release(&s_aes_mutex);
        return -RT_ETIMEOUT;
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, (void *)pu8OutData, (int)u32AlignedLen);
#endif

    if ((s_u32AesErr != 0U) && ((u32DataLen % 16U) == 0U))
    {
        LOG_E("AES error: AES_STS=0x%08x", CRYPTO->AES_STS);
        aes_ret = -RT_EIO;
    }
    else if ((CRYPTO->AES_STS & CRYPTO_AES_STS_BUSERR_Msk) != 0U)
    {
        LOG_E("AES bus error: AES_STS=0x%08x", CRYPTO->AES_STS);
        aes_ret = -RT_EIO;
    }

    if ((aes_ret == RT_EOK) && (u32OpMode != AES_MODE_ECB) && (u32OpMode != AES_MODE_CBC))
    {
        nu_set32_be(&pu8IV[0], CRYPTO->AES_FDBCK[0]);
        nu_set32_be(&pu8IV[4], CRYPTO->AES_FDBCK[1]);
        nu_set32_be(&pu8IV[8], CRYPTO->AES_FDBCK[2]);
        nu_set32_be(&pu8IV[12], CRYPTO->AES_FDBCK[3]);
    }

    result = rt_mutex_release(&s_aes_mutex);
    RT_ASSERT(result == RT_EOK);

    return aes_ret;
}

static rt_err_t nu_aes_crypt(struct hwcrypto_symmetric *symmetric_ctx,
                             struct hwcrypto_symmetric_info *symmetric_info)
{
    rt_uint32_t u32AESOpMode;
    rt_uint32_t u32AESKeySize;
    rt_uint8_t *in_buf;
    rt_uint8_t *out_buf;
    rt_bool_t in_alloc = RT_FALSE;
    rt_bool_t out_alloc = RT_FALSE;
    rt_uint8_t iv_next[16];
    rt_err_t ret;

    RT_ASSERT(symmetric_ctx != RT_NULL);
    RT_ASSERT(symmetric_info != RT_NULL);

    if ((symmetric_info->length == 0U) || ((symmetric_info->length % 4U) != 0U))
    {
        return -RT_EINVAL;
    }

    ret = nu_aes_parse_key_size(symmetric_ctx->key_bitlen, &u32AESKeySize);
    if (ret != RT_EOK)
    {
        return ret;
    }

    switch (symmetric_ctx->parent.type & (HWCRYPTO_MAIN_TYPE_MASK | HWCRYPTO_SUB_TYPE_MASK))
    {
    case HWCRYPTO_TYPE_AES_ECB:
        if ((symmetric_info->length % 16U) != 0U)
        {
            return -RT_EINVAL;
        }
        u32AESOpMode = AES_MODE_ECB;
        break;
    case HWCRYPTO_TYPE_AES_CBC:
        if ((symmetric_info->length % 16U) != 0U)
        {
            return -RT_EINVAL;
        }
        u32AESOpMode = AES_MODE_CBC;
        break;
    case HWCRYPTO_TYPE_AES_CFB:
        u32AESOpMode = AES_MODE_CFB;
        break;
    case HWCRYPTO_TYPE_AES_OFB:
        u32AESOpMode = AES_MODE_OFB;
        break;
    case HWCRYPTO_TYPE_AES_CTR:
        u32AESOpMode = AES_MODE_CTR;
        break;
    default:
        return -RT_ERROR;
    }

    in_buf  = (rt_uint8_t *)symmetric_info->in;
    out_buf = symmetric_info->out;

    if (!nu_crypto_dma_buf_ok(in_buf, symmetric_info->length))
    {
        rt_size_t alloc_sz = RT_ALIGN(symmetric_info->length, NU_CRYPTO_DMA_ALIGN);
        in_buf = (rt_uint8_t *)rt_malloc_align(alloc_sz, NU_CRYPTO_DMA_ALIGN);
        if (in_buf == RT_NULL)
        {
            return -RT_ENOMEM;
        }
        rt_memset(in_buf, 0, alloc_sz);
        rt_memcpy(in_buf, symmetric_info->in, symmetric_info->length);
        in_alloc = RT_TRUE;
    }

    if (!nu_crypto_dma_buf_ok(out_buf, symmetric_info->length) || (out_buf == in_buf))
    {
        rt_size_t alloc_sz = RT_ALIGN(symmetric_info->length, NU_CRYPTO_DMA_ALIGN);
        out_buf = (rt_uint8_t *)rt_malloc_align(alloc_sz, NU_CRYPTO_DMA_ALIGN);
        if (out_buf == RT_NULL)
        {
            if (in_alloc)
            {
                rt_free_align(in_buf);
            }
            return -RT_ENOMEM;
        }
        rt_memset(out_buf, 0, alloc_sz);
        out_alloc = RT_TRUE;
    }

    if ((u32AESOpMode == AES_MODE_CBC) && (symmetric_info->mode == HWCRYPTO_MODE_DECRYPT))
    {
        rt_memcpy(iv_next, symmetric_info->in + symmetric_info->length - 16U, 16U);
    }

    ret = nu_aes_crypt_run((symmetric_info->mode == HWCRYPTO_MODE_ENCRYPT) ? RT_TRUE : RT_FALSE,
                           u32AESOpMode,
                           symmetric_ctx->key,
                           u32AESKeySize,
                           symmetric_ctx->iv,
                           in_buf,
                           out_buf,
                           (rt_uint32_t)symmetric_info->length);

    if ((ret == RT_EOK) && (u32AESOpMode == AES_MODE_CBC))
    {
        if (symmetric_info->mode == HWCRYPTO_MODE_DECRYPT)
        {
            rt_memcpy(symmetric_ctx->iv, iv_next, 16U);
        }
        else
        {
            rt_memcpy(symmetric_ctx->iv, out_buf + symmetric_info->length - 16U, 16U);
        }
    }

    if (out_alloc)
    {
        if (ret == RT_EOK)
        {
            rt_memcpy(symmetric_info->out, out_buf, symmetric_info->length);
        }
        rt_free_align(out_buf);
    }

    if (in_alloc)
    {
        rt_free_align(in_buf);
    }

    return ret;
}

static const struct hwcrypto_symmetric_ops nu_aes_ops =
{
    .crypt = nu_aes_crypt,
};
#endif /* defined(RT_HWCRYPTO_USING_AES) */

#if defined(RT_HWCRYPTO_USING_GCM)
static rt_err_t nu_gcm_execute(struct hwcrypto_gcm *gcm_ctx,
                               hwcrypto_mode mode,
                               const rt_uint8_t *payload_in,
                               rt_size_t payload_len,
                               rt_uint8_t *payload_out,
                               rt_uint8_t tag_out[16])
{
    S_GCM_CONTEXT *priv = (S_GCM_CONTEXT *)gcm_ctx->parent.parent.contex;
    rt_uint32_t u32KeySize;
    rt_uint32_t au32SwapKey[8] = { 0 };
    rt_size_t iv_len;
    rt_size_t iv_blk;
    rt_size_t a_blk;
    rt_size_t p_blk;
    rt_size_t src_total;
    rt_size_t src_alloc;
    rt_size_t dst_alloc;
    rt_uint8_t *src_buf = RT_NULL;
    rt_uint8_t *dst_buf = RT_NULL;
    rt_err_t result;
    rt_err_t ret;

    if (!s_bCryptoHwReady)
    {
        return -RT_ENOSYS;
    }

    if (gcm_ctx->crypt_type != HWCRYPTO_TYPE_AES)
    {
        return -RT_EINVAL;
    }

    ret = nu_aes_parse_key_size(gcm_ctx->parent.key_bitlen, &u32KeySize);
    if (ret != RT_EOK)
    {
        return ret;
    }

    iv_len = (gcm_ctx->parent.iv_len > 0U) ? gcm_ctx->parent.iv_len : 12U;
    if (iv_len == 12U)
    {
        iv_blk = 16U;
    }
    else
    {
        iv_blk = RT_ALIGN(iv_len, 16U) + 16U;
    }

    a_blk = (priv->u32AddLen > 0U) ? RT_ALIGN(priv->u32AddLen, 16U) : 0U;
    p_blk = (payload_len > 0U) ? RT_ALIGN(payload_len, 16U) : 0U;

    src_total = iv_blk + a_blk + p_blk;
    src_alloc = RT_ALIGN(src_total, NU_CRYPTO_DMA_ALIGN);
    dst_alloc = RT_ALIGN(p_blk + 16U, NU_CRYPTO_DMA_ALIGN);

    src_buf = (rt_uint8_t *)rt_malloc_align(src_alloc, NU_CRYPTO_DMA_ALIGN);
    dst_buf = (rt_uint8_t *)rt_malloc_align(dst_alloc, NU_CRYPTO_DMA_ALIGN);
    if ((src_buf == RT_NULL) || (dst_buf == RT_NULL))
    {
        if (src_buf != RT_NULL)
        {
            rt_free_align(src_buf);
        }
        if (dst_buf != RT_NULL)
        {
            rt_free_align(dst_buf);
        }
        return -RT_ENOMEM;
    }

    rt_memset(src_buf, 0, src_alloc);
    rt_memset(dst_buf, 0, dst_alloc);

    /* Pack IV block(s) */
    rt_memcpy(src_buf, gcm_ctx->parent.iv, iv_len);
    if (iv_len == 12U)
    {
        src_buf[15] = 0x01U;
    }
    else
    {
        rt_uint64_t iv_bits = (rt_uint64_t)iv_len * 8ULL;
        nu_set32_be(&src_buf[iv_blk - 8U], (rt_uint32_t)(iv_bits >> 32));
        nu_set32_be(&src_buf[iv_blk - 4U], (rt_uint32_t)(iv_bits & 0xFFFFFFFFULL));
    }

    /* Pack AAD */
    if ((priv->u32AddLen > 0U) && (priv->pu8Add != RT_NULL))
    {
        rt_memcpy(src_buf + iv_blk, priv->pu8Add, priv->u32AddLen);
    }

    /* Pack Plaintext / Ciphertext */
    if ((payload_len > 0U) && (payload_in != RT_NULL))
    {
        rt_memcpy(src_buf + iv_blk + a_blk, payload_in, payload_len);
    }

    nu_aes_load_key_be(gcm_ctx->parent.key, u32KeySize, au32SwapKey);

    result = rt_mutex_take(&s_aes_mutex, RT_WAITING_FOREVER);
    RT_ASSERT(result == RT_EOK);

    AES_Open(CRYPTO,
             (mode == HWCRYPTO_MODE_ENCRYPT) ? AES_MODE_ENCRYPT : AES_MODE_DECRYPT,
             AES_MODE_GCM,
             u32KeySize,
             AES_IN_OUT_SWAP);
    AES_SetKey(CRYPTO, au32SwapKey, u32KeySize);
    AES_SetGCMCount(CRYPTO, (uint64_t)iv_len, (uint64_t)priv->u32AddLen, (uint64_t)payload_len);
    AES_SetDMATransfer(CRYPTO, 0U, 0U, NU_CRYPTO_DMA_ADDR(src_buf), NU_CRYPTO_DMA_ADDR(dst_buf), (uint32_t)src_total);

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, src_buf, (int)src_alloc);
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, dst_buf, (int)dst_alloc);
#endif

    s_u32AesErr = 0U;
    AES_CLR_INT_FLAG(CRYPTO);
    result = rt_sem_control(&s_sem_aes, RT_IPC_CMD_RESET, RT_NULL);
    RT_ASSERT(result == RT_EOK);

    AES_Start(CRYPTO, 0, CRYPTO_DMA_ONE_SHOT);

    result = rt_sem_take(&s_sem_aes, rt_tick_from_millisecond(NU_CRYPTO_TIMEOUT_MS));
    if (result != RT_EOK)
    {
        LOG_E("AES-GCM DMA timeout");
        CRYPTO->AES_CTL |= CRYPTO_AES_CTL_STOP_Msk;
        AES_CLR_INT_FLAG(CRYPTO);
        rt_mutex_release(&s_aes_mutex);
        rt_free_align(src_buf);
        rt_free_align(dst_buf);
        return -RT_ETIMEOUT;
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, dst_buf, (int)dst_alloc);
#endif

    if ((s_u32AesErr != 0U) || ((CRYPTO->AES_STS & CRYPTO_AES_STS_BUSERR_Msk) != 0U))
    {
        LOG_E("AES-GCM error: AES_STS=0x%08x", CRYPTO->AES_STS);
        ret = -RT_EIO;
    }
    else
    {
        if ((payload_out != RT_NULL) && (payload_len > 0U))
        {
            rt_memcpy(payload_out, dst_buf, payload_len);
        }
        if (tag_out != RT_NULL)
        {
            rt_memcpy(tag_out, dst_buf + p_blk, 16U);
        }
        ret = RT_EOK;
    }

    result = rt_mutex_release(&s_aes_mutex);
    RT_ASSERT(result == RT_EOK);

    rt_free_align(src_buf);
    rt_free_align(dst_buf);
    return ret;
}

static rt_err_t nu_gcm_start(struct hwcrypto_gcm *gcm_ctx,
                             const unsigned char *add,
                             rt_size_t add_len)
{
    S_GCM_CONTEXT *priv;

    if ((gcm_ctx == RT_NULL) || (gcm_ctx->parent.parent.contex == RT_NULL))
    {
        return -RT_EINVAL;
    }

    priv = (S_GCM_CONTEXT *)gcm_ctx->parent.parent.contex;
    nu_hwcrypto_reset(&gcm_ctx->parent.parent);

    if ((add != RT_NULL) && (add_len > 0U))
    {
        priv->pu8Add = (rt_uint8_t *)rt_malloc(add_len);
        if (priv->pu8Add == RT_NULL)
        {
            return -RT_ENOMEM;
        }
        rt_memcpy(priv->pu8Add, add, add_len);
        priv->u32AddLen = add_len;
    }

    return RT_EOK;
}

static rt_err_t nu_gcm_crypt(struct hwcrypto_symmetric *symmetric_ctx,
                             struct hwcrypto_symmetric_info *symmetric_info)
{
    struct hwcrypto_gcm *gcm_ctx = (struct hwcrypto_gcm *)symmetric_ctx;
    S_GCM_CONTEXT *priv;
    rt_size_t prev_len;
    rt_uint8_t *full_out = RT_NULL;
    rt_err_t ret;

    if ((gcm_ctx == RT_NULL) || (symmetric_info == RT_NULL) || (symmetric_ctx->parent.contex == RT_NULL))
    {
        return -RT_EINVAL;
    }

    priv = (S_GCM_CONTEXT *)symmetric_ctx->parent.contex;
    priv->eMode = symmetric_info->mode;

    if (symmetric_info->length == 0U)
    {
        ret = nu_gcm_execute(gcm_ctx, symmetric_info->mode, RT_NULL, 0U, RT_NULL, priv->au8Tag);
        if (ret == RT_EOK)
        {
            priv->bHasTag = RT_TRUE;
        }
        return ret;
    }

    if ((symmetric_info->in == RT_NULL) || (symmetric_info->out == RT_NULL))
    {
        return -RT_EINVAL;
    }

    prev_len = priv->u32PayloadLen;
    if ((prev_len + symmetric_info->length) > priv->u32PayloadCap)
    {
        rt_size_t new_cap = RT_ALIGN(prev_len + symmetric_info->length, 64U);
        rt_uint8_t *new_buf = (rt_uint8_t *)rt_realloc(priv->pu8Payload, new_cap);
        if (new_buf == RT_NULL)
        {
            return -RT_ENOMEM;
        }
        priv->pu8Payload = new_buf;
        priv->u32PayloadCap = new_cap;
    }

    rt_memcpy(priv->pu8Payload + prev_len, symmetric_info->in, symmetric_info->length);
    priv->u32PayloadLen = prev_len + symmetric_info->length;

    if (prev_len == 0U)
    {
        ret = nu_gcm_execute(gcm_ctx,
                             symmetric_info->mode,
                             priv->pu8Payload,
                             priv->u32PayloadLen,
                             symmetric_info->out,
                             priv->au8Tag);
    }
    else
    {
        full_out = (rt_uint8_t *)rt_malloc(priv->u32PayloadLen);
        if (full_out == RT_NULL)
        {
            return -RT_ENOMEM;
        }
        ret = nu_gcm_execute(gcm_ctx,
                             symmetric_info->mode,
                             priv->pu8Payload,
                             priv->u32PayloadLen,
                             full_out,
                             priv->au8Tag);
        if (ret == RT_EOK)
        {
            rt_memcpy(symmetric_info->out, full_out + prev_len, symmetric_info->length);
        }
        rt_free(full_out);
    }

    if (ret == RT_EOK)
    {
        priv->bHasTag = RT_TRUE;
    }
    return ret;
}

static rt_err_t nu_gcm_finish(struct hwcrypto_gcm *gcm_ctx,
                              const unsigned char *tag,
                              rt_size_t tag_len)
{
    S_GCM_CONTEXT *priv;
    rt_err_t ret = RT_EOK;

    if ((gcm_ctx == RT_NULL) || (tag == RT_NULL) || (tag_len == 0U) || (tag_len > 16U) ||
        (gcm_ctx->parent.parent.contex == RT_NULL))
    {
        return -RT_EINVAL;
    }

    priv = (S_GCM_CONTEXT *)gcm_ctx->parent.parent.contex;
    if (!priv->bHasTag)
    {
        hwcrypto_mode mode = (priv->eMode == HWCRYPTO_MODE_DECRYPT) ? HWCRYPTO_MODE_DECRYPT : HWCRYPTO_MODE_ENCRYPT;
        ret = nu_gcm_execute(gcm_ctx, mode, priv->pu8Payload, priv->u32PayloadLen, RT_NULL, priv->au8Tag);
        if (ret != RT_EOK)
        {
            return ret;
        }
        priv->bHasTag = RT_TRUE;
    }

    rt_memcpy((void *)tag, priv->au8Tag, tag_len);
    return RT_EOK;
}

static const struct hwcrypto_gcm_ops nu_gcm_ops =
{
    .start  = nu_gcm_start,
    .finish = nu_gcm_finish,
};

static const struct hwcrypto_symmetric_ops nu_gcm_sym_ops =
{
    .crypt = nu_gcm_crypt,
};
#endif /* defined(RT_HWCRYPTO_USING_GCM) */

#if defined(RT_HWCRYPTO_USING_SHA1) || defined(RT_HWCRYPTO_USING_SHA2)
static const rt_uint8_t s_sha1_empty[20] =
{
    0xda, 0x39, 0xa3, 0xee, 0x5e, 0x6b, 0x4b, 0x0d, 0x32, 0x55,
    0xbf, 0xef, 0x95, 0x60, 0x18, 0x90, 0xaf, 0xd8, 0x07, 0x09
};

static const rt_uint8_t s_sha224_empty[28] =
{
    0xd1, 0x4a, 0x02, 0x8c, 0x2a, 0x3a, 0x2b, 0xc9, 0x47, 0x61,
    0x02, 0xbb, 0x28, 0x82, 0x34, 0xc4, 0x15, 0xa2, 0xb0, 0x1f,
    0x82, 0x8e, 0xa6, 0x2a, 0xc5, 0xb3, 0xe4, 0x2f
};

static const rt_uint8_t s_sha256_empty[32] =
{
    0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14, 0x9a, 0xfb,
    0xf4, 0xc8, 0x99, 0x6f, 0xb9, 0x24, 0x27, 0xae, 0x41, 0xe4,
    0x64, 0x9b, 0x93, 0x4c, 0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52,
    0xb8, 0x55
};

static const rt_uint8_t s_sha384_empty[48] =
{
    0x38, 0xb0, 0x60, 0xa7, 0x51, 0xac, 0x96, 0x38, 0x4c, 0xd9,
    0x32, 0x7e, 0xb1, 0xb1, 0xe3, 0x6a, 0x21, 0xfd, 0xb7, 0x11,
    0x14, 0xbe, 0x07, 0x43, 0x4c, 0x0c, 0xc7, 0xbf, 0x63, 0xf6,
    0xe1, 0xda, 0x27, 0x4e, 0xde, 0xbf, 0xe7, 0x6f, 0x65, 0xfb,
    0xd5, 0x1a, 0xd2, 0xf1, 0x48, 0x98, 0xb9, 0x5b
};

static const rt_uint8_t s_sha512_empty[64] =
{
    0xcf, 0x83, 0xe1, 0x35, 0x7e, 0xef, 0xb8, 0xbd, 0xf1, 0x54,
    0x28, 0x50, 0xd6, 0x6d, 0x80, 0x07, 0xd6, 0x20, 0xe4, 0x05,
    0x0b, 0x57, 0x15, 0xdc, 0x83, 0xf4, 0xa9, 0x21, 0xd3, 0x6c,
    0xe9, 0xce, 0x47, 0xd0, 0xd1, 0x3c, 0x5d, 0x85, 0xf2, 0xb0,
    0xff, 0x83, 0x18, 0xd2, 0x87, 0x7e, 0xec, 0x2f, 0x63, 0xb9,
    0x31, 0xbd, 0x47, 0x41, 0x7a, 0x81, 0xa5, 0x38, 0x32, 0x7a,
    0xf9, 0x27, 0xda, 0x3e
};

static rt_err_t nu_sha_get_mode(hwcrypto_type type,
                                rt_uint32_t *pu32OpMode,
                                rt_size_t *pu32DigestLen,
                                const rt_uint8_t **ppu8EmptyDigest)
{
    switch (type & (HWCRYPTO_MAIN_TYPE_MASK | HWCRYPTO_SUB_TYPE_MASK))
    {
    case HWCRYPTO_TYPE_SHA1:
        *pu32OpMode      = SHA_MODE_SHA1;
        *pu32DigestLen   = 20U;
        *ppu8EmptyDigest = s_sha1_empty;
        return RT_EOK;
    case HWCRYPTO_TYPE_SHA224:
        *pu32OpMode      = SHA_MODE_SHA224;
        *pu32DigestLen   = 28U;
        *ppu8EmptyDigest = s_sha224_empty;
        return RT_EOK;
    case HWCRYPTO_TYPE_SHA256:
        *pu32OpMode      = SHA_MODE_SHA256;
        *pu32DigestLen   = 32U;
        *ppu8EmptyDigest = s_sha256_empty;
        return RT_EOK;
    case HWCRYPTO_TYPE_SHA384:
        *pu32OpMode      = SHA_MODE_SHA384;
        *pu32DigestLen   = 48U;
        *ppu8EmptyDigest = s_sha384_empty;
        return RT_EOK;
    case HWCRYPTO_TYPE_SHA512:
        *pu32OpMode      = SHA_MODE_SHA512;
        *pu32DigestLen   = 64U;
        *ppu8EmptyDigest = s_sha512_empty;
        return RT_EOK;
    default:
        return -RT_EINVAL;
    }
}

static rt_err_t nu_sha_update(struct hwcrypto_hash *hash_ctx,
                              const rt_uint8_t *in,
                              rt_size_t length)
{
    S_SHA_CONTEXT *psSHACtx;
    rt_uint32_t u32OpMode;
    rt_size_t u32DigestLen;
    const rt_uint8_t *pu8Empty;

    if ((hash_ctx == RT_NULL) || (hash_ctx->parent.contex == RT_NULL))
    {
        return -RT_EINVAL;
    }
    if (length == 0U)
    {
        return RT_EOK;
    }
    if (in == RT_NULL)
    {
        return -RT_EINVAL;
    }
    if (nu_sha_get_mode(hash_ctx->parent.type, &u32OpMode, &u32DigestLen, &pu8Empty) != RT_EOK)
    {
        return -RT_EINVAL;
    }

    psSHACtx = (S_SHA_CONTEXT *)hash_ctx->parent.contex;
    if ((psSHACtx->u32Len + length) > psSHACtx->u32Cap)
    {
        rt_size_t new_cap = RT_ALIGN(psSHACtx->u32Len + length, NU_CRYPTO_DMA_ALIGN);
        if (new_cap < (psSHACtx->u32Cap * 2U))
        {
            new_cap = RT_ALIGN(psSHACtx->u32Cap * 2U, NU_CRYPTO_DMA_ALIGN);
        }
        rt_uint8_t *new_buf = (rt_uint8_t *)rt_malloc_align(new_cap, NU_CRYPTO_DMA_ALIGN);
        if (new_buf == RT_NULL)
        {
            return -RT_ENOMEM;
        }
        if ((psSHACtx->pu8Buf != RT_NULL) && (psSHACtx->u32Len > 0U))
        {
            rt_memcpy(new_buf, psSHACtx->pu8Buf, psSHACtx->u32Len);
        }
        if (psSHACtx->pu8Buf != RT_NULL)
        {
            rt_free_align(psSHACtx->pu8Buf);
        }
        psSHACtx->pu8Buf = new_buf;
        psSHACtx->u32Cap = new_cap;
    }

    rt_memcpy(psSHACtx->pu8Buf + psSHACtx->u32Len, in, length);
    psSHACtx->u32Len += length;
    return RT_EOK;
}

static rt_err_t nu_sha_finish(struct hwcrypto_hash *hash_ctx,
                              rt_uint8_t *out,
                              rt_size_t length)
{
    S_SHA_CONTEXT *psSHACtx;
    rt_uint32_t u32OpMode;
    rt_size_t u32DigestLen;
    const rt_uint8_t *pu8EmptyDigest;
    rt_uint32_t au32Digest[16] = { 0 };
    rt_err_t result;
    rt_err_t ret = RT_EOK;

    if (!s_bCryptoHwReady)
    {
        return -RT_ENOSYS;
    }
    if ((hash_ctx == RT_NULL) || (out == RT_NULL) || (hash_ctx->parent.contex == RT_NULL))
    {
        return -RT_EINVAL;
    }
    if (nu_sha_get_mode(hash_ctx->parent.type, &u32OpMode, &u32DigestLen, &pu8EmptyDigest) != RT_EOK)
    {
        return -RT_EINVAL;
    }
    if (length < u32DigestLen)
    {
        return -RT_EINVAL;
    }

    psSHACtx = (S_SHA_CONTEXT *)hash_ctx->parent.contex;
    if (psSHACtx->u32Len == 0U)
    {
        rt_memcpy(out, pu8EmptyDigest, u32DigestLen);
        return RT_EOK;
    }

    result = rt_mutex_take(&s_sha_mutex, RT_WAITING_FOREVER);
    RT_ASSERT(result == RT_EOK);

    SHA_Open(CRYPTO, u32OpMode, SHA_IN_OUT_SWAP, 0U);
    SHA_SetDMATransfer(CRYPTO, NU_CRYPTO_DMA_ADDR(psSHACtx->pu8Buf), (uint32_t)psSHACtx->u32Len);

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH,
                         psSHACtx->pu8Buf,
                         (int)RT_ALIGN(psSHACtx->u32Len, NU_CRYPTO_DMA_ALIGN));
#endif

    s_u32ShaErr = 0U;
    SHA_CLR_INT_FLAG(CRYPTO);
    result = rt_sem_control(&s_sem_hmac, RT_IPC_CMD_RESET, RT_NULL);
    RT_ASSERT(result == RT_EOK);

    SHA_Start(CRYPTO, CRYPTO_DMA_ONE_SHOT);

    result = rt_sem_take(&s_sem_hmac, rt_tick_from_millisecond(NU_CRYPTO_TIMEOUT_MS));
    if (result != RT_EOK)
    {
        LOG_E("SHA DMA timeout");
        CRYPTO->HMAC_CTL |= CRYPTO_HMAC_CTL_STOP_Msk;
        SHA_CLR_INT_FLAG(CRYPTO);
        rt_mutex_release(&s_sha_mutex);
        return -RT_ETIMEOUT;
    }

    if ((s_u32ShaErr != 0U) || ((CRYPTO->HMAC_STS & CRYPTO_HMAC_STS_DMAERR_Msk) != 0U))
    {
        LOG_E("SHA error: HMAC_STS=0x%08x", CRYPTO->HMAC_STS);
        ret = -RT_EIO;
    }
    else
    {
        SHA_Read(CRYPTO, au32Digest);
        rt_memcpy(out, au32Digest, u32DigestLen);
    }

    result = rt_mutex_release(&s_sha_mutex);
    RT_ASSERT(result == RT_EOK);

    nu_hwcrypto_reset(&hash_ctx->parent);
    return ret;
}

static const struct hwcrypto_hash_ops nu_sha_ops =
{
    .update = nu_sha_update,
    .finish = nu_sha_finish,
};
#endif /* defined(RT_HWCRYPTO_USING_SHA1) || defined(RT_HWCRYPTO_USING_SHA2) */

#if defined(RT_HWCRYPTO_USING_RNG)
static rt_err_t nu_prng_seed_init(void)
{
    rt_err_t result;

    CRYPTO->PRNG_KSCTL = 0U;
    PRNG_CLR_INT_FLAG(CRYPTO);

#if defined(NU_PRNG_USE_SEED)
    CRYPTO->PRNG_SEED = (uint32_t)NU_PRNG_SEED_VALUE;
    CRYPTO->PRNG_CTL  = (PRNG_KEY_SIZE_128 << CRYPTO_PRNG_CTL_KEYSZ_Pos) |
                        PRNG_CTL_SEEDSRC_SEEDREG |
                        CRYPTO_PRNG_CTL_SEEDRLD_Msk;
#else
    /* Attempt hardware TRNG seed first (SEEDSRC = 0) */
    CRYPTO->PRNG_CTL = (PRNG_KEY_SIZE_128 << CRYPTO_PRNG_CTL_KEYSZ_Pos) |
                       PRNG_CTL_SEEDSRC_TRNG |
                       CRYPTO_PRNG_CTL_SEEDRLD_Msk;
#endif

    result = rt_sem_control(&s_sem_prng, RT_IPC_CMD_RESET, RT_NULL);
    RT_ASSERT(result == RT_EOK);

    PRNG_Trigger(CRYPTO);
    result = rt_sem_take(&s_sem_prng, rt_tick_from_millisecond(100U));

    if ((result != RT_EOK) || ((CRYPTO->PRNG_KSSTS & CRYPTO_PRNG_STS_TRNGERR_Msk) != 0U))
    {
        rt_uint32_t fallback_seed = (rt_uint32_t)rt_tick_get() ^ 0xA55A5AA5UL;
#if !defined(USE_MA35_RTP)
        fallback_seed ^= (rt_uint32_t)rt_hw_get_cntpct_val();
#endif
        if (fallback_seed == 0U)
        {
            fallback_seed = 0x13572468UL;
        }
        PRNG_CLR_INT_FLAG(CRYPTO);
        CRYPTO->PRNG_SEED = fallback_seed;
        CRYPTO->PRNG_CTL  = (PRNG_KEY_SIZE_128 << CRYPTO_PRNG_CTL_KEYSZ_Pos) |
                            PRNG_CTL_SEEDSRC_SEEDREG |
                            CRYPTO_PRNG_CTL_SEEDRLD_Msk;

        result = rt_sem_control(&s_sem_prng, RT_IPC_CMD_RESET, RT_NULL);
        RT_ASSERT(result == RT_EOK);

        PRNG_Trigger(CRYPTO);
        result = rt_sem_take(&s_sem_prng, rt_tick_from_millisecond(NU_CRYPTO_TIMEOUT_MS));
        if (result != RT_EOK)
        {
            return -RT_ETIMEOUT;
        }
    }

    CRYPTO->PRNG_CTL &= ~CRYPTO_PRNG_CTL_SEEDRLD_Msk;
    return RT_EOK;
}

static rt_uint32_t nu_prng_rand(struct hwcrypto_rng *ctx)
{
    rt_uint32_t au32RNGValue[4] = { 0 };
    rt_err_t result;

    RT_UNUSED(ctx);

    if (!s_bCryptoHwReady)
    {
        return 0U;
    }

    result = rt_mutex_take(&s_prng_mutex, RT_WAITING_FOREVER);
    RT_ASSERT(result == RT_EOK);

    PRNG_CLR_INT_FLAG(CRYPTO);
    result = rt_sem_control(&s_sem_prng, RT_IPC_CMD_RESET, RT_NULL);
    RT_ASSERT(result == RT_EOK);

    CRYPTO->PRNG_CTL &= ~CRYPTO_PRNG_CTL_SEEDRLD_Msk;
    PRNG_Trigger(CRYPTO);

    result = rt_sem_take(&s_sem_prng, rt_tick_from_millisecond(NU_CRYPTO_TIMEOUT_MS));
    if (result == RT_EOK)
    {
        PRNG_Read(CRYPTO, au32RNGValue);
    }
    else
    {
        LOG_E("PRNG timeout");
    }

    result = rt_mutex_release(&s_prng_mutex);
    RT_ASSERT(result == RT_EOK);

    return au32RNGValue[0] ^ au32RNGValue[1] ^ au32RNGValue[2] ^ au32RNGValue[3];
}

static const struct hwcrypto_rng_ops nu_rng_ops =
{
    .update = nu_prng_rand,
};
#endif /* defined(RT_HWCRYPTO_USING_RNG) */

static rt_err_t nu_hwcrypto_create(struct rt_hwcrypto_ctx *ctx)
{
    rt_err_t res = RT_EOK;

    RT_ASSERT(ctx != RT_NULL);

    switch (ctx->type & HWCRYPTO_MAIN_TYPE_MASK)
    {
#if defined(RT_HWCRYPTO_USING_RNG)
    case HWCRYPTO_TYPE_RNG:
        ctx->contex = RT_NULL;
        ((struct hwcrypto_rng *)ctx)->ops = &nu_rng_ops;
        break;
#endif

#if defined(RT_HWCRYPTO_USING_AES)
    case HWCRYPTO_TYPE_AES:
        ctx->contex = RT_NULL;
        ((struct hwcrypto_symmetric *)ctx)->ops = &nu_aes_ops;
        break;
#endif

#if defined(RT_HWCRYPTO_USING_GCM)
    case HWCRYPTO_TYPE_GCM:
        ctx->contex = rt_calloc(1U, sizeof(S_GCM_CONTEXT));
        if (ctx->contex == RT_NULL)
        {
            return -RT_ENOMEM;
        }
        ((struct hwcrypto_gcm *)ctx)->ops = &nu_gcm_ops;
        ((struct hwcrypto_symmetric *)ctx)->ops = &nu_gcm_sym_ops;
        break;
#endif

#if defined(RT_HWCRYPTO_USING_SHA1) || defined(RT_HWCRYPTO_USING_SHA2)
    case HWCRYPTO_TYPE_SHA1:
    case HWCRYPTO_TYPE_SHA2:
        ctx->contex = rt_calloc(1U, sizeof(S_SHA_CONTEXT));
        if (ctx->contex == RT_NULL)
        {
            return -RT_ENOMEM;
        }
        ((struct hwcrypto_hash *)ctx)->ops = &nu_sha_ops;
        break;
#endif

    default:
        res = -RT_ENOSYS;
        break;
    }

    if (res == RT_EOK)
    {
        nu_hwcrypto_reset(ctx);
    }

    return res;
}

static void nu_hwcrypto_destroy(struct rt_hwcrypto_ctx *ctx)
{
    RT_ASSERT(ctx != RT_NULL);

    nu_hwcrypto_reset(ctx);
    if (ctx->contex != RT_NULL)
    {
        rt_free(ctx->contex);
        ctx->contex = RT_NULL;
    }
}

static rt_err_t nu_hwcrypto_clone(struct rt_hwcrypto_ctx *des, const struct rt_hwcrypto_ctx *src)
{
    RT_ASSERT(des != RT_NULL);
    RT_ASSERT(src != RT_NULL);

#if defined(RT_HWCRYPTO_USING_SHA1) || defined(RT_HWCRYPTO_USING_SHA2)
    if (((src->type & HWCRYPTO_MAIN_TYPE_MASK) == HWCRYPTO_TYPE_SHA1) ||
        ((src->type & HWCRYPTO_MAIN_TYPE_MASK) == HWCRYPTO_TYPE_SHA2))
    {
        S_SHA_CONTEXT *dst_sha = (S_SHA_CONTEXT *)des->contex;
        const S_SHA_CONTEXT *src_sha = (const S_SHA_CONTEXT *)src->contex;

        if ((dst_sha == RT_NULL) || (src_sha == RT_NULL))
        {
            return -RT_EINVAL;
        }

        nu_hwcrypto_reset(des);
        if ((src_sha->pu8Buf != RT_NULL) && (src_sha->u32Len > 0U))
        {
            rt_size_t cap = RT_ALIGN(src_sha->u32Len, NU_CRYPTO_DMA_ALIGN);
            dst_sha->pu8Buf = (rt_uint8_t *)rt_malloc_align(cap, NU_CRYPTO_DMA_ALIGN);
            if (dst_sha->pu8Buf == RT_NULL)
            {
                return -RT_ENOMEM;
            }
            rt_memcpy(dst_sha->pu8Buf, src_sha->pu8Buf, src_sha->u32Len);
            dst_sha->u32Len = src_sha->u32Len;
            dst_sha->u32Cap = cap;
        }
        return RT_EOK;
    }
#endif

#if defined(RT_HWCRYPTO_USING_GCM)
    if ((src->type & HWCRYPTO_MAIN_TYPE_MASK) == HWCRYPTO_TYPE_GCM)
    {
        S_GCM_CONTEXT *dst_gcm = (S_GCM_CONTEXT *)des->contex;
        const S_GCM_CONTEXT *src_gcm = (const S_GCM_CONTEXT *)src->contex;

        if ((dst_gcm == RT_NULL) || (src_gcm == RT_NULL))
        {
            return -RT_EINVAL;
        }

        nu_hwcrypto_reset(des);
        dst_gcm->eMode = src_gcm->eMode;
        dst_gcm->bHasTag = src_gcm->bHasTag;
        rt_memcpy(dst_gcm->au8Tag, src_gcm->au8Tag, sizeof(dst_gcm->au8Tag));

        if ((src_gcm->pu8Add != RT_NULL) && (src_gcm->u32AddLen > 0U))
        {
            dst_gcm->pu8Add = (rt_uint8_t *)rt_malloc(src_gcm->u32AddLen);
            if (dst_gcm->pu8Add == RT_NULL)
            {
                return -RT_ENOMEM;
            }
            rt_memcpy(dst_gcm->pu8Add, src_gcm->pu8Add, src_gcm->u32AddLen);
            dst_gcm->u32AddLen = src_gcm->u32AddLen;
        }

        if ((src_gcm->pu8Payload != RT_NULL) && (src_gcm->u32PayloadLen > 0U))
        {
            rt_size_t cap = RT_ALIGN(src_gcm->u32PayloadLen, 64U);
            dst_gcm->pu8Payload = (rt_uint8_t *)rt_malloc(cap);
            if (dst_gcm->pu8Payload == RT_NULL)
            {
                nu_hwcrypto_reset(des);
                return -RT_ENOMEM;
            }
            rt_memcpy(dst_gcm->pu8Payload, src_gcm->pu8Payload, src_gcm->u32PayloadLen);
            dst_gcm->u32PayloadLen = src_gcm->u32PayloadLen;
            dst_gcm->u32PayloadCap = cap;
        }
        return RT_EOK;
    }
#endif

    return RT_EOK;
}

static void nu_hwcrypto_reset(struct rt_hwcrypto_ctx *ctx)
{
    if (ctx == RT_NULL)
    {
        return;
    }

    switch (ctx->type & HWCRYPTO_MAIN_TYPE_MASK)
    {
#if defined(RT_HWCRYPTO_USING_SHA1) || defined(RT_HWCRYPTO_USING_SHA2)
    case HWCRYPTO_TYPE_SHA1:
    case HWCRYPTO_TYPE_SHA2:
    {
        S_SHA_CONTEXT *psSHACtx = (S_SHA_CONTEXT *)ctx->contex;
        if (psSHACtx != RT_NULL)
        {
            if (psSHACtx->pu8Buf != RT_NULL)
            {
                rt_free_align(psSHACtx->pu8Buf);
                psSHACtx->pu8Buf = RT_NULL;
            }
            psSHACtx->u32Len = 0U;
            psSHACtx->u32Cap = 0U;
        }
        break;
    }
#endif

#if defined(RT_HWCRYPTO_USING_GCM)
    case HWCRYPTO_TYPE_GCM:
    {
        S_GCM_CONTEXT *psGCMCtx = (S_GCM_CONTEXT *)ctx->contex;
        if (psGCMCtx != RT_NULL)
        {
            if (psGCMCtx->pu8Add != RT_NULL)
            {
                rt_free(psGCMCtx->pu8Add);
                psGCMCtx->pu8Add = RT_NULL;
            }
            if (psGCMCtx->pu8Payload != RT_NULL)
            {
                rt_free(psGCMCtx->pu8Payload);
                psGCMCtx->pu8Payload = RT_NULL;
            }
            psGCMCtx->u32AddLen = 0U;
            psGCMCtx->u32PayloadLen = 0U;
            psGCMCtx->u32PayloadCap = 0U;
            psGCMCtx->eMode = HWCRYPTO_MODE_UNKNOWN;
            psGCMCtx->bHasTag = RT_FALSE;
            rt_memset(psGCMCtx->au8Tag, 0, sizeof(psGCMCtx->au8Tag));
        }
        break;
    }
#endif

    default:
        break;
    }
}
#endif /* defined(RT_USING_HWCRYPTO) */

int rt_hw_crypto_init(void)
{
    rt_uint32_t u32ChipCfg = *((vu32 *)(rt_ubase_t)REG_SYS_CHIPCFG);
    rt_uint32_t u32ChipCfg_CRYPTODIS = u32ChipCfg & (1U << 5);
    rt_uint32_t u32ChipCfg_TSIDIS = u32ChipCfg & (1U << 8);
    rt_err_t result;

    if (u32ChipCfg_CRYPTODIS != 0U)
    {
        LOG_W("CRYPTO is disabled in Chip Configuration.");
        return -RT_ENOSYS;
    }

    if (u32ChipCfg_TSIDIS == 0U)
    {
        LOG_W("TSI owns CRYPTO peripheral; direct A35 access skipped.");
        return -RT_EBUSY;
    }

    /* Enable Crypto and TRNG peripheral clocks in TSI_CLK */
    outpw(REG_TSI_CLK_APBCLK0, inpw(REG_TSI_CLK_APBCLK0) | TSI_CLK_CRPTCKEN_Msk | TSI_CLK_TRNGCKEN_Msk);

    result = rt_sem_init(&s_sem_prng, "c_prng", 0, RT_IPC_FLAG_FIFO);
    RT_ASSERT(result == RT_EOK);

    result = rt_sem_init(&s_sem_aes, "c_aes", 0, RT_IPC_FLAG_FIFO);
    RT_ASSERT(result == RT_EOK);

    result = rt_sem_init(&s_sem_hmac, "c_hmac", 0, RT_IPC_FLAG_FIFO);
    RT_ASSERT(result == RT_EOK);

    CRYPTO->INTSTS = CRYPTO->INTSTS;
    rt_hw_interrupt_install(CRYPTO_IRQn, nu_crypto_isr, RT_NULL, "crypto");
    rt_hw_interrupt_umask(CRYPTO_IRQn);

    PRNG_ENABLE_INT(CRYPTO);
    AES_ENABLE_INT(CRYPTO);
    SHA_ENABLE_INT(CRYPTO);

    s_bCryptoHwReady = RT_TRUE;

#if defined(RT_USING_HWCRYPTO)
#if defined(RT_HWCRYPTO_USING_AES) || defined(RT_HWCRYPTO_USING_GCM)
    result = rt_mutex_init(&s_aes_mutex, "nu_aes", RT_IPC_FLAG_PRIO);
    RT_ASSERT(result == RT_EOK);
#endif

#if defined(RT_HWCRYPTO_USING_SHA1) || defined(RT_HWCRYPTO_USING_SHA2)
    result = rt_mutex_init(&s_sha_mutex, "nu_sha", RT_IPC_FLAG_PRIO);
    RT_ASSERT(result == RT_EOK);
#endif

#if defined(RT_HWCRYPTO_USING_RNG)
    result = rt_mutex_init(&s_prng_mutex, "nu_prng", RT_IPC_FLAG_PRIO);
    RT_ASSERT(result == RT_EOK);
    (void)nu_prng_seed_init();
#endif

    s_nu_hwcrypto_dev.ops = &nu_hwcrypto_ops;
    s_nu_hwcrypto_dev.id = 0ULL;
    s_nu_hwcrypto_dev.user_data = &s_nu_hwcrypto_dev;

    result = rt_hwcrypto_register(&s_nu_hwcrypto_dev, RT_HWCRYPTO_DEFAULT_NAME);
    RT_ASSERT(result == RT_EOK);
#endif /* defined(RT_USING_HWCRYPTO) */

    return 0;
}
INIT_DEVICE_EXPORT(rt_hw_crypto_init);

#endif /* defined(BSP_USING_CRYPTO) */

/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(NU_PKG_USING_SPINAND) && defined(RT_USING_MTD_NAND)

#include <stdlib.h>
#include "spinand.h"
#include <board.h>
#include <rtdevice.h>
#include <rtthread.h>

#if defined(RT_USING_DFS)
#include <dfs_fs.h>
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.spinand"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define SPINAND_DUMP_MAX_BYTES 64U
#define SPINAND_QSPI_MAX_HZ    48000000U
#define SPINAND_QSPI_SAFE_HZ   20000000U

#if defined(SOC_SERIES_MA35D1) || defined(SOC_SERIES_MA35D0) || defined(SOC_SERIES_MA35H0)
#include "drv_spi.h"

#define SPINAND_TRIM_REF_LEN      768U
#define SPINAND_TRIM_QUAD_ROUNDS  2U
#define SPINAND_TRIM_MIN_EYE      2U
#define SPINAND_TRIM_PHASE_COUNT  16U
#define SPINAND_TRIM_DS_COUNT     8U
#define SPINAND_TRIM_IDEAL_DS     4U
#define SPINAND_QSPI0_PIN_MASK    (BIT0 | BIT1 | BIT2 | BIT3 | BIT4 | BIT5)

#endif

/* Static Variables ----------------------------------------------------------*/
static nu_spinand_bus_t s_default_bus = RT_NULL;

#if defined(MTD_SPINAND_PARTITION_NUM)
static struct nu_spinand_bus s_compat_bus;
#endif

/* Functions Implementation --------------------------------------------------*/
rt_err_t nu_qspi_transfer_message(struct rt_qspi_device *device, struct rt_qspi_message *message)
{
    rt_err_t result;
    struct rt_spi_message *index;

    if ((device == RT_NULL) || (message == RT_NULL))
    {
        return -RT_EINVAL;
    }

    result = rt_mutex_take(&(device->parent.bus->lock), RT_WAITING_FOREVER);
    if (result != RT_EOK)
    {
        rt_set_errno(-RT_EBUSY);
        return -RT_EBUSY;
    }

    rt_set_errno(RT_EOK);

    if (device->parent.bus->owner != &device->parent)
    {
        result = device->parent.bus->ops->configure(&device->parent, &device->parent.config);
        if (result == RT_EOK)
        {
            device->parent.bus->owner = &device->parent;
        }
        else
        {
            rt_set_errno(-RT_EIO);
            result = -RT_EIO;
            goto __exit;
        }
    }

    index = &message->parent;
    while (index != RT_NULL)
    {
        if (device->parent.bus->ops->xfer(&device->parent, index) == 0)
        {
            result = -RT_EIO;
            rt_set_errno(-RT_EIO);
            goto __exit;
        }
        index = index->next;
    }

    result = RT_EOK;

__exit:
    rt_mutex_release(&(device->parent.bus->lock));
    return result;
}

rt_err_t nu_qspi_send_then_recv(struct rt_qspi_device *device,
                                const void *send_buf,
                                rt_size_t send_length,
                                void *recv_buf,
                                rt_size_t recv_length)
{
    struct rt_qspi_message message[2];

    if ((device == RT_NULL) || (send_buf == RT_NULL) || (recv_buf == RT_NULL) || (send_length == 0U))
    {
        return -RT_EINVAL;
    }

    rt_memset(message, 0, sizeof(message));

    message[0].qspi_data_lines = 1;
    message[0].parent.recv_buf = RT_NULL;
    message[0].parent.send_buf = send_buf;
    message[0].parent.length = send_length;
    message[0].parent.cs_take = 1;
    message[0].parent.next = &message[1].parent;

    message[1].qspi_data_lines = 1;
    message[1].parent.recv_buf = recv_buf;
    message[1].parent.send_buf = RT_NULL;
    message[1].parent.length = recv_length;
    message[1].parent.cs_release = 1;

    return nu_qspi_transfer_message(device, &message[0]);
}

rt_err_t nu_qspi_send(struct rt_qspi_device *device, const void *send_buf, rt_size_t length)
{
    struct rt_qspi_message message;
    const rt_uint8_t *ptr = (const rt_uint8_t *)send_buf;

    if ((device == RT_NULL) || (send_buf == RT_NULL) || (length == 0U))
    {
        return -RT_EINVAL;
    }

    rt_memset(&message, 0, sizeof(message));

    message.instruction.content = ptr[0];
    message.instruction.qspi_lines = 1;
    message.qspi_data_lines = 1;
    message.parent.send_buf = (length > 1U) ? (ptr + 1U) : RT_NULL;
    message.parent.recv_buf = RT_NULL;
    message.parent.length = length - 1U;
    message.parent.cs_take = 1;
    message.parent.cs_release = 1;

    return nu_qspi_transfer_message(device, &message);
}

static nu_spinand_bus_t spinand_get_bus(const struct rt_mtd_nand_device *device)
{
    if ((device != RT_NULL) && (device->parent.user_data != RT_NULL))
    {
        return (nu_spinand_bus_t)device->parent.user_data;
    }

    return s_default_bus;
}

static rt_bool_t spinand_is_block_in_range(const struct rt_mtd_nand_device *device,
                                           rt_uint32_t block)
{
    if (device == RT_NULL)
    {
        return RT_FALSE;
    }

    return ((block >= device->block_start) && (block <= device->block_end)) ? RT_TRUE : RT_FALSE;
}

static rt_bool_t spinand_is_page_in_range(const struct rt_mtd_nand_device *device,
                                          rt_off_t page)
{
    rt_uint32_t block;

    if ((device == RT_NULL) || (page < 0) || (device->pages_per_block == 0U))
    {
        return RT_FALSE;
    }

    block = (rt_uint32_t)page / device->pages_per_block;
    return spinand_is_block_in_range(device, block);
}

static rt_err_t spinand_mtd_read_id(struct rt_mtd_nand_device *device)
{
    nu_spinand_bus_t bus = spinand_get_bus(device);
    rt_uint32_t id = 0U;
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL))
    {
        return -RT_EINVAL;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = nu_spinand_jedecid_get(bus->qspi_device, &id);
    rt_mutex_release(&bus->lock);

    if (ret == RT_EOK)
    {
        LOG_I("SPI-NAND JEDEC ID: [0x%06X] (%s)", id, bus->info.description);
    }

    return ret;
}

static rt_err_t spinand_mtd_read_page(struct rt_mtd_nand_device *device,
                                      rt_off_t page,
                                      rt_uint8_t *data,
                                      rt_uint32_t data_len,
                                      rt_uint8_t *spare,
                                      rt_uint32_t spare_len)
{
    nu_spinand_bus_t bus = spinand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_ret;

    if ((bus == RT_NULL) || !spinand_is_page_in_range(device, page))
    {
        LOG_E("read page out of partition range: %ld", (long)page);
        return -RT_MTD_EIO;
    }

    if (((data != RT_NULL) && (data_len > bus->info.page_size)) ||
        ((spare != RT_NULL) && (spare_len > bus->oob_free)))
    {
        return -RT_EINVAL;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_ret = nu_spinand_chip_read_page(bus, (rt_uint32_t)page, data, data_len, spare, spare_len);
    rt_mutex_release(&bus->lock);

    return hw_ret;
}

static rt_err_t spinand_mtd_write_page(struct rt_mtd_nand_device *device,
                                       rt_off_t page,
                                       const rt_uint8_t *data,
                                       rt_uint32_t data_len,
                                       const rt_uint8_t *spare,
                                       rt_uint32_t spare_len)
{
    nu_spinand_bus_t bus = spinand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_ret;

    if ((bus == RT_NULL) || !spinand_is_page_in_range(device, page))
    {
        LOG_E("write page out of partition range: %ld", (long)page);
        return -RT_MTD_EIO;
    }

    if (((data != RT_NULL) && (data_len > bus->info.page_size)) ||
        ((spare != RT_NULL) && (spare_len > bus->oob_free)))
    {
        return -RT_EINVAL;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_ret = nu_spinand_chip_write_page(bus, (rt_uint32_t)page, data, data_len, spare, spare_len);
    rt_mutex_release(&bus->lock);

    return (hw_ret == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

static rt_err_t spinand_mtd_move_page(struct rt_mtd_nand_device *device,
                                      rt_off_t src_page,
                                      rt_off_t dst_page)
{
    nu_spinand_bus_t bus = spinand_get_bus(device);
    rt_uint8_t oob_stack[SPINAND_MAX_OOB_SIZE];
    rt_uint8_t *oob_ptr = RT_NULL;
    rt_uint32_t oob_len = 0U;
    rt_size_t align = (RT_ALIGN_SIZE >= 64U) ? (rt_size_t)RT_ALIGN_SIZE : 64U;
    rt_err_t ret;
    rt_err_t hw_ret;

    if ((bus == RT_NULL) ||
        !spinand_is_page_in_range(device, src_page) ||
        !spinand_is_page_in_range(device, dst_page))
    {
        LOG_E("move page out of range: src=%ld dst=%ld", (long)src_page, (long)dst_page);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    if (bus->move_buf == RT_NULL)
    {
        bus->move_buf = (rt_uint8_t *)rt_malloc_align(bus->info.page_size, align);
        if (bus->move_buf == RT_NULL)
        {
            rt_mutex_release(&bus->lock);
            return -RT_MTD_ENOMEM;
        }
    }

    if ((bus->oob_free > 0U) && (bus->oob_free <= SPINAND_MAX_OOB_SIZE))
    {
        oob_ptr = oob_stack;
        oob_len = bus->oob_free;
    }

    hw_ret = nu_spinand_chip_read_page(bus,
                                       (rt_uint32_t)src_page,
                                       bus->move_buf,
                                       bus->info.page_size,
                                       oob_ptr,
                                       oob_len);
    if ((hw_ret == RT_EOK) || (hw_ret == -RT_MTD_EECC_CORRECT))
    {
        hw_ret = nu_spinand_chip_write_page(bus,
                                            (rt_uint32_t)dst_page,
                                            bus->move_buf,
                                            bus->info.page_size,
                                            oob_ptr,
                                            oob_len);
        ret = (hw_ret == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
    }
    else
    {
        ret = hw_ret;
    }

    rt_mutex_release(&bus->lock);
    return ret;
}

static rt_err_t spinand_mtd_erase_block(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    nu_spinand_bus_t bus = spinand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_ret;

    if ((bus == RT_NULL) || !spinand_is_block_in_range(device, block))
    {
        LOG_E("erase block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    if (nu_spinand_chip_check_bad(bus, block))
    {
        rt_mutex_release(&bus->lock);
        LOG_W("skip erasing bad block %u", block);
        return -RT_MTD_EIO;
    }

    hw_ret = nu_spinand_chip_erase_block(bus, block);
    rt_mutex_release(&bus->lock);

    return (hw_ret == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

static rt_err_t spinand_mtd_check_block(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    nu_spinand_bus_t bus = spinand_get_bus(device);
    rt_err_t ret;
    rt_bool_t is_bad;

    if ((bus == RT_NULL) || !spinand_is_block_in_range(device, block))
    {
        LOG_E("check block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    is_bad = nu_spinand_chip_check_bad(bus, block);
    rt_mutex_release(&bus->lock);

    return is_bad ? -RT_ERROR : RT_EOK;
}

static rt_err_t spinand_mtd_mark_badblock(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    nu_spinand_bus_t bus = spinand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_ret;

    if ((bus == RT_NULL) || !spinand_is_block_in_range(device, block))
    {
        LOG_E("mark bad block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_ret = nu_spinand_chip_mark_bad(bus, block);
    rt_mutex_release(&bus->lock);

    return (hw_ret == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

static const struct rt_mtd_nand_driver_ops s_spinand_mtd_ops = {
    spinand_mtd_read_id,
    spinand_mtd_read_page,
    spinand_mtd_write_page,
    spinand_mtd_move_page,
    spinand_mtd_erase_block,
    spinand_mtd_check_block,
    spinand_mtd_mark_badblock
};

rt_err_t nu_spinand_erase_block_force(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    nu_spinand_bus_t bus = spinand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_ret;

    if ((bus == RT_NULL) || !spinand_is_block_in_range(device, block))
    {
        LOG_E("force erase block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_ret = nu_spinand_chip_erase_block(bus, block);
    if (hw_ret == RT_EOK)
    {
        nu_spinand_bbt_invalidate(bus, block);
    }
    rt_mutex_release(&bus->lock);

    return (hw_ret == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

#if defined(SOC_SERIES_MA35D1) || defined(SOC_SERIES_MA35D0) || defined(SOC_SERIES_MA35H0)
static rt_bool_t spinand_has_non_ff(const rt_uint8_t *buf, rt_uint32_t len)
{
    rt_uint32_t idx;

    for (idx = 0U; idx < len; idx++)
    {
        if (buf[idx] != 0xFFU)
        {
            return RT_TRUE;
        }
    }

    return RT_FALSE;
}

static rt_uint32_t spinand_select_center_phase(
    const rt_uint8_t map[SPINAND_TRIM_PHASE_COUNT][SPINAND_TRIM_DS_COUNT],
    rt_uint32_t eye_l,
    rt_uint32_t eye_r,
    rt_uint32_t best_ds,
    rt_uint32_t ds_start,
    rt_uint32_t ds_end)
{
    rt_uint32_t ph0 = (eye_l + eye_r) / 2U;
    rt_uint32_t ph1;
    rt_uint32_t best_ph = ph0;
    rt_uint32_t best_min_side = 0U;
    rt_uint32_t best_span = 0U;
    rt_uint32_t cand[2];
    rt_uint32_t c;

    if (((eye_l + eye_r) & 1U) == 0U)
    {
        return ph0;
    }

    /* Even eye width: break tie between the two center rows using 2D horizontal DS margin */
    ph1 = ph0 + 1U;
    cand[0] = ph0;
    cand[1] = ph1;

    for (c = 0U; c < 2U; c++)
    {
        rt_uint32_t ph = cand[c];
        rt_uint32_t left_run = 0U;
        rt_uint32_t right_run = 0U;
        rt_uint32_t d;
        rt_uint32_t min_side;
        rt_uint32_t span;

        d = best_ds;
        while (map[ph][d] != 0U)
        {
            left_run++;
            if (d == ds_start)
            {
                break;
            }
            d--;
        }

        d = best_ds;
        while ((d < ds_end) && (map[ph][d] != 0U))
        {
            right_run++;
            d++;
        }

        min_side = (left_run < right_run) ? left_run : right_run;
        span = (left_run + right_run > 0U) ? (left_run + right_run - 1U) : 0U;

        if ((min_side > best_min_side) ||
            ((min_side == best_min_side) && (span > best_span)))
        {
            best_min_side = min_side;
            best_span = span;
            best_ph = ph;
        }
    }

    return best_ph;
}

static rt_err_t nu_spinand_qspi_trim(nu_spinand_bus_t bus, rt_uint32_t max_hz, rt_bool_t verbose)
{
    static const rt_uint32_t s_freq_ladder[] =
    {
        90000000U, 60000000U, 45000000U, 36000000U, 30000000U, 20000000U
    };
    nu_spi_t nu_spi_bus;
    QSPI_T *qspi_base;
    rt_bool_t is_qspi0;
    rt_uint32_t orig_internal;
    rt_uint32_t orig_ds = SPINAND_TRIM_IDEAL_DS;
    rt_uint32_t orig_hz;
    rt_uint8_t orig_die = SPINAND_DIE_ID0;
    rt_uint8_t orig_cfg = 0U;
    rt_bool_t in_otp = RT_FALSE;
    rt_bool_t use_quad_check = RT_FALSE;
    rt_uint8_t *golden_buf = RT_NULL;
    rt_uint8_t *rx_buf = RT_NULL;
    rt_uint32_t target_id;
    rt_uint32_t last_actual_hz = 0U;
    rt_uint32_t best_hz = SPINAND_QSPI_MAX_HZ;
    rt_uint32_t best_ds = SPINAND_TRIM_IDEAL_DS;
    rt_uint32_t best_phase = 0U;
    rt_uint32_t best_eye_l = 0U;
    rt_uint32_t best_eye_r = 0U;
    rt_uint32_t best_eye_w = 0U;
    rt_bool_t found = RT_FALSE;
    rt_uint32_t f_idx;
    rt_err_t ret = RT_EOK;

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL) || (bus->ops == RT_NULL))
    {
        return -RT_EINVAL;
    }

    if (max_hz == 0U)
    {
        max_hz = s_freq_ladder[0];
    }

    nu_spi_bus = (nu_spi_t)bus->qspi_device->parent.bus;
    if ((nu_spi_bus == RT_NULL) || (nu_spi_bus->spi_base == RT_NULL))
    {
        return -RT_EINVAL;
    }

    qspi_base = (QSPI_T *)nu_spi_bus->spi_base;
    is_qspi0 = (qspi_base == QSPI0) ? RT_TRUE : RT_FALSE;
    target_id = bus->info.jedec_id;

    golden_buf = (rt_uint8_t *)rt_malloc_align(SPINAND_TRIM_REF_LEN, RT_ALIGN_SIZE);
    rx_buf = (rt_uint8_t *)rt_malloc_align(SPINAND_TRIM_REF_LEN, RT_ALIGN_SIZE);
    if ((golden_buf == RT_NULL) || (rx_buf == RT_NULL))
    {
        if (golden_buf != RT_NULL)
        {
            rt_free_align(golden_buf);
        }
        if (rx_buf != RT_NULL)
        {
            rt_free_align(rx_buf);
        }
        return -RT_ENOMEM;
    }

    rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);

    orig_hz = bus->qspi_device->config.parent.max_hz;
    orig_die = bus->active_die;
    orig_internal = qspi_base->INTERNAL;
    if (is_qspi0)
    {
        orig_ds = GPIO_GetDrivingCtl(PD, 0U);
    }

    /* Step 1: Capture golden reference at safe low clock (always on Die 0) */
    QSPI_SET_MRXPHASE(qspi_base, 0U);
    if (is_qspi0)
    {
        GPIO_SetDrivingCtl(PD, SPINAND_QSPI0_PIN_MASK, SPINAND_TRIM_IDEAL_DS);
    }
    (void)QSPI_SetBusClock(qspi_base, SPINAND_QSPI_SAFE_HZ);

    if ((bus->info.die_count > 1U) && (bus->ops->die_select != RT_NULL))
    {
        (void)bus->ops->die_select(bus, SPINAND_DIE_ID0);
    }

    /* Prefer ONFI OTP parameter page in cache (guaranteed rich non-0xFF pattern) */
    if (nu_spinand_param_page_enter(bus->qspi_device, &orig_cfg) == RT_EOK)
    {
        in_otp = RT_TRUE;
        if ((bus->ops->read_normal(bus, 0U, rx_buf, SPINAND_TRIM_REF_LEN) == RT_EOK) &&
            (bus->ops->read_quadoutput(bus, 0U, golden_buf, SPINAND_TRIM_REF_LEN) == RT_EOK) &&
            (rt_memcmp(rx_buf, golden_buf, SPINAND_TRIM_REF_LEN) == 0) &&
            spinand_has_non_ff(golden_buf, SPINAND_TRIM_REF_LEN))
        {
            use_quad_check = RT_TRUE;
        }
        else
        {
            (void)nu_spinand_param_page_exit(bus->qspi_device, orig_cfg);
            in_otp = RT_FALSE;
        }
    }

    /* Fallback: load page 0 into cache and capture Quad Read reference if non-blank */
    if (!use_quad_check)
    {
        if ((bus->ops->read_dataload(bus, 0U) == RT_EOK) &&
            (bus->ops->read_normal(bus, 0U, rx_buf, SPINAND_TRIM_REF_LEN) == RT_EOK) &&
            (bus->ops->read_quadoutput(bus, 0U, golden_buf, SPINAND_TRIM_REF_LEN) == RT_EOK) &&
            (rt_memcmp(rx_buf, golden_buf, SPINAND_TRIM_REF_LEN) == 0) &&
            spinand_has_non_ff(golden_buf, SPINAND_TRIM_REF_LEN))
        {
            use_quad_check = RT_TRUE;
        }
    }

    /* Step 2: Sweep candidate bus clocks from high to low; stop at first stable eye */
    for (f_idx = 0U; f_idx < (sizeof(s_freq_ladder) / sizeof(s_freq_ladder[0])); f_idx++)
    {
        rt_uint32_t req_hz = s_freq_ladder[f_idx];
        rt_uint32_t actual_hz;
        rt_uint32_t ds_start = is_qspi0 ? 0U : orig_ds;
        rt_uint32_t ds_end = is_qspi0 ? SPINAND_TRIM_DS_COUNT : (orig_ds + 1U);
        rt_uint32_t freq_best_w = 0U;
        rt_uint32_t freq_best_ds = SPINAND_TRIM_IDEAL_DS;
        rt_uint32_t freq_best_l = 0U;
        rt_uint32_t freq_best_r = 0U;
        rt_uint8_t map[SPINAND_TRIM_PHASE_COUNT][SPINAND_TRIM_DS_COUNT];
        rt_uint32_t ds;
        rt_uint32_t ph;

        if (req_hz > max_hz)
        {
            continue;
        }

        actual_hz = QSPI_SetBusClock(qspi_base, req_hz);
        if (actual_hz == last_actual_hz)
        {
            continue;
        }
        last_actual_hz = actual_hz;
        rt_memset(map, 0, sizeof(map));

        for (ds = ds_start; ds < ds_end; ds++)
        {
            rt_uint32_t cur_l = 0U;
            rt_uint32_t cur_w = 0U;
            rt_uint32_t ds_best_l = 0U;
            rt_uint32_t ds_best_r = 0U;
            rt_uint32_t ds_best_w = 0U;

            if (is_qspi0)
            {
                GPIO_SetDrivingCtl(PD, SPINAND_QSPI0_PIN_MASK, ds);
            }

            for (ph = 0U; ph < SPINAND_TRIM_PHASE_COUNT; ph++)
            {
                rt_bool_t pass = RT_FALSE;
                rt_uint32_t id = 0U;

                QSPI_SET_MRXPHASE(qspi_base, ph);

                /* Fast reject: 1-bit JEDEC ID */
                if ((nu_spinand_jedecid_get(bus->qspi_device, &id) == RT_EOK) && (id == target_id))
                {
                    pass = RT_TRUE;

                    /* Strict verify: multi-round 4-bit Quad Read from cache */
                    if (use_quad_check)
                    {
                        rt_uint32_t round;
                        for (round = 0U; round < SPINAND_TRIM_QUAD_ROUNDS; round++)
                        {
                            if ((bus->ops->read_quadoutput(bus, 0U, rx_buf, SPINAND_TRIM_REF_LEN) != RT_EOK) ||
                                (rt_memcmp(rx_buf, golden_buf, SPINAND_TRIM_REF_LEN) != 0))
                            {
                                pass = RT_FALSE;
                                break;
                            }
                        }
                    }
                }

                map[ph][ds] = pass ? 1U : 0U;
                if (pass)
                {
                    if (cur_w == 0U)
                    {
                        cur_l = ph;
                    }
                    cur_w++;
                    if (cur_w > ds_best_w)
                    {
                        ds_best_w = cur_w;
                        ds_best_l = cur_l;
                        ds_best_r = ph;
                    }
                }
                else
                {
                    cur_w = 0U;
                }
            }

            if (ds_best_w > 0U)
            {
                rt_uint32_t cur_dist = (ds >= SPINAND_TRIM_IDEAL_DS) ?
                                       (ds - SPINAND_TRIM_IDEAL_DS) : (SPINAND_TRIM_IDEAL_DS - ds);
                rt_uint32_t best_dist = (freq_best_ds >= SPINAND_TRIM_IDEAL_DS) ?
                                        (freq_best_ds - SPINAND_TRIM_IDEAL_DS) : (SPINAND_TRIM_IDEAL_DS - freq_best_ds);

                if ((ds_best_w > freq_best_w) ||
                    ((ds_best_w == freq_best_w) && (cur_dist < best_dist)))
                {
                    freq_best_w = ds_best_w;
                    freq_best_ds = ds;
                    freq_best_l = ds_best_l;
                    freq_best_r = ds_best_r;
                }
            }
        }

        rt_uint32_t sel_ph = (freq_best_w > 0U) ?
                             spinand_select_center_phase(map, freq_best_l, freq_best_r,
                                                         freq_best_ds, ds_start, ds_end) : 0U;

        if (verbose)
        {
            rt_kprintf("[%s] %u Hz (%s, eye=%u, best DS=%u, MRXPHASE=[%X..%X]):\n",
                       nu_spi_bus->name, actual_hz,
                       use_quad_check ? "JEDEC+Quad4x" : "JEDEC",
                       freq_best_w, freq_best_ds, freq_best_l, freq_best_r);
            rt_kprintf("  Y-Axis (Rows): MRXPHASE (0..F)  |  X-Axis (Cols): %s\n",
                       is_qspi0 ? "GPIO Driving Strength PD0..PD5 (0..7)" : "GPIO Driving Strength (fixed)");
            if (freq_best_w > 0U)
            {
                rt_kprintf("  Legend       : O=Pass, X=Fail, *=Selected (DS=%u, MRXPHASE=%X)\n",
                           freq_best_ds, sel_ph);
            }
            else
            {
                rt_kprintf("  Legend       : O=Pass, X=Fail\n");
            }
            rt_kprintf("     DS: ");
            for (ds = ds_start; ds < ds_end; ds++)
            {
                rt_kprintf("%u ", ds);
            }
            rt_kprintf("\n");
            for (ph = 0U; ph < SPINAND_TRIM_PHASE_COUNT; ph++)
            {
                rt_kprintf("  PH %X : ", ph);
                for (ds = ds_start; ds < ds_end; ds++)
                {
                    char mark = map[ph][ds] ? 'O' : 'X';
                    if ((freq_best_w > 0U) && (ds == freq_best_ds) && (ph == sel_ph) && map[ph][ds])
                    {
                        mark = '*';
                    }
                    rt_kprintf("%c ", mark);
                }
                rt_kprintf("\n");
            }
        }

        /* Keep best fallback candidate even if below MIN_EYE */
        if (!found && (freq_best_w > best_eye_w))
        {
            best_hz = actual_hz;
            best_ds = freq_best_ds;
            best_eye_l = freq_best_l;
            best_eye_r = freq_best_r;
            best_eye_w = freq_best_w;
            best_phase = sel_ph;
        }

        if (freq_best_w >= SPINAND_TRIM_MIN_EYE)
        {
            best_hz = actual_hz;
            best_ds = freq_best_ds;
            best_eye_l = freq_best_l;
            best_eye_r = freq_best_r;
            best_eye_w = freq_best_w;
            best_phase = sel_ph;
            found = RT_TRUE;
            break;
        }
    }

    /* Exit OTP mode and restore active die at safe clock before locking final high-speed parameters */
    QSPI_SET_MRXPHASE(qspi_base, 0U);
    (void)QSPI_SetBusClock(qspi_base, SPINAND_QSPI_SAFE_HZ);
    if (is_qspi0)
    {
        GPIO_SetDrivingCtl(PD, SPINAND_QSPI0_PIN_MASK, SPINAND_TRIM_IDEAL_DS);
    }
    if (in_otp)
    {
        (void)nu_spinand_param_page_exit(bus->qspi_device, orig_cfg);
    }
    if ((bus->info.die_count > 1U) && (bus->ops->die_select != RT_NULL) && (bus->active_die != orig_die))
    {
        (void)bus->ops->die_select(bus, orig_die);
    }

    if (best_eye_w > 0U)
    {
        bus->qspi_device->config.parent.max_hz = best_hz;
        (void)rt_spi_configure(&bus->qspi_device->parent, &bus->qspi_device->config.parent);
        /* Always reprogram hardware CLKDIV because rt_spi_configure skips QSPI_Open if max_hz is unchanged */
        (void)QSPI_SetBusClock(qspi_base, best_hz);
        if (is_qspi0)
        {
            GPIO_SetDrivingCtl(PD, SPINAND_QSPI0_PIN_MASK, best_ds);
        }
        QSPI_SET_MRXPHASE(qspi_base, best_phase);

        if (found)
        {
            LOG_I("[%s] QSPI trim OK: %u Hz, DS=%u, MRXPHASE=%u (eye=[%X..%X], width=%u, %s).",
                  nu_spi_bus->name, best_hz, best_ds, best_phase,
                  best_eye_l, best_eye_r, best_eye_w,
                  use_quad_check ? "JEDEC+Quad" : "JEDEC");
        }
        else
        {
            LOG_W("[%s] QSPI trim narrow eye: %u Hz, DS=%u, MRXPHASE=%u (eye=[%X..%X], width=%u).",
                  nu_spi_bus->name, best_hz, best_ds, best_phase,
                  best_eye_l, best_eye_r, best_eye_w);
        }
    }
    else
    {
        /* Restore original settings if no valid window found */
        bus->qspi_device->config.parent.max_hz = orig_hz;
        (void)rt_spi_configure(&bus->qspi_device->parent, &bus->qspi_device->config.parent);
        (void)QSPI_SetBusClock(qspi_base, orig_hz);
        qspi_base->INTERNAL = orig_internal;
        if (is_qspi0)
        {
            GPIO_SetDrivingCtl(PD, SPINAND_QSPI0_PIN_MASK, orig_ds);
        }
        LOG_W("[%s] QSPI trim failed; restored %u Hz.", nu_spi_bus->name, orig_hz);
        ret = -RT_ERROR;
    }

    rt_mutex_release(&bus->lock);
    rt_free_align(golden_buf);
    rt_free_align(rx_buf);
    return ret;
}
#endif

rt_err_t nu_spinand_mtd_register(nu_spinand_bus_t bus,
                                 const char *qspi_dev_name,
                                 struct rt_mtd_nand_device *partitions,
                                 rt_uint32_t partition_num,
                                 const char *name_prefix)
{
    rt_device_t qspi_dev;
    rt_uint32_t idx;
    char dev_name[RT_NAME_MAX];
    const char *prefix = (name_prefix != RT_NULL) ? name_prefix : "nand";
    rt_err_t ret;

    if ((bus == RT_NULL) || (qspi_dev_name == RT_NULL) ||
        (partitions == RT_NULL) || (partition_num == 0U))
    {
        return -RT_EINVAL;
    }

    if (bus->initialized)
    {
        return RT_EOK;
    }

    qspi_dev = rt_device_find(qspi_dev_name);
    if (qspi_dev == RT_NULL)
    {
        LOG_E("QSPI device '%s' not found.", qspi_dev_name);
        return -RT_ERROR;
    }

    rt_memset(bus, 0, sizeof(struct nu_spinand_bus));
    bus->qspi_device = (struct rt_qspi_device *)qspi_dev;
    bus->qspi_device->config.parent.mode = RT_SPI_MODE_0 | RT_SPI_MSB;
    bus->qspi_device->config.parent.data_width = 8;
#if defined(SOC_SERIES_MA35D1) || defined(SOC_SERIES_MA35D0) || defined(SOC_SERIES_MA35H0)
    bus->qspi_device->config.parent.max_hz = SPINAND_QSPI_SAFE_HZ;
#else
    bus->qspi_device->config.parent.max_hz = SPINAND_QSPI_MAX_HZ;
#endif
    bus->qspi_device->config.ddr_mode = 0;
    bus->qspi_device->config.qspi_dl_width = 4;

    ret = rt_spi_configure(&bus->qspi_device->parent, &bus->qspi_device->config.parent);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = rt_mutex_init(&bus->lock, prefix, RT_IPC_FLAG_PRIO);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = nu_spinand_chip_init(bus);
    if (ret != RT_EOK)
    {
        rt_mutex_detach(&bus->lock);
        return ret;
    }

#if defined(SOC_SERIES_MA35D1) || defined(SOC_SERIES_MA35D0) || defined(SOC_SERIES_MA35H0)
    (void)nu_spinand_qspi_trim(bus, 90000000U, RT_FALSE);
#endif

    ret = nu_spinand_bbt_init(bus);
    if (ret != RT_EOK)
    {
        rt_mutex_detach(&bus->lock);
        return ret;
    }

    for (idx = 0U; idx < partition_num; idx++)
    {
        struct rt_mtd_nand_device *part = &partitions[idx];

        if (part->block_end >= bus->total_blocks)
        {
            part->block_end = bus->total_blocks - 1U;
        }
        if (part->block_end >= part->block_start)
        {
            part->block_total = (rt_uint16_t)(part->block_end - part->block_start + 1U);
        }

        part->page_size = bus->info.page_size;
        part->pages_per_block = bus->info.pages_per_block;
        part->oob_size = bus->info.oob_size;
        part->oob_free = bus->oob_free;
        part->plane_num = (bus->info.die_count > 0U) ? bus->info.die_count : 1U;
        part->ops = &s_spinand_mtd_ops;
        part->priv = RT_NULL; /* Reserved for upper FS such as YAFFS2 */

        rt_snprintf(dev_name, sizeof(dev_name), "%s%u", prefix, idx);
        ret = rt_mtd_nand_register_device(dev_name, part);
        if (ret != RT_EOK)
        {
            LOG_E("failed to register %s: %d", dev_name, ret);
            while (idx > 0U)
            {
                idx--;
                rt_device_unregister(&partitions[idx].parent);
            }
            nu_spinand_bbt_deinit(bus);
            rt_mutex_detach(&bus->lock);
            return ret;
        }
        part->parent.user_data = bus;
    }

    bus->partitions = partitions;
    bus->partition_num = partition_num;
    bus->initialized = RT_TRUE;

    if (s_default_bus == RT_NULL)
    {
        s_default_bus = bus;
    }

    return RT_EOK;
}

rt_err_t rt_hw_mtd_spinand_register(const char *device_name)
{
#if defined(MTD_SPINAND_PARTITION_NUM)
    return nu_spinand_mtd_register(&s_compat_bus,
                                   device_name,
                                   mtd_partitions,
                                   MTD_SPINAND_PARTITION_NUM,
                                   "nand");
#else
    RT_UNUSED(device_name);
    return -RT_ENOSYS;
#endif
}

rt_err_t nu_spinand_mount_yaffs_partition(const char *dev_name, const char *mount_path)
{
#if defined(PKG_USING_DFS_YAFFS) && defined(RT_USING_DFS)
    extern int yaffs_start_up(rt_mtd_nand_t mtd, const char *mount_path);
    struct rt_mtd_nand_device *mtd_dev;

    if ((dev_name == RT_NULL) || (mount_path == RT_NULL))
    {
        return -RT_EINVAL;
    }

    mtd_dev = RT_MTD_NAND_DEVICE(rt_device_find(dev_name));
    if (mtd_dev == RT_NULL)
    {
        LOG_E("MTD NAND device '%s' not found.", dev_name);
        return -RT_ERROR;
    }

    if (mtd_dev->priv == RT_NULL)
    {
        if (yaffs_start_up(mtd_dev, mount_path) != 0)
        {
            LOG_E("yaffs_start_up failed for '%s'.", dev_name);
            return -RT_ERROR;
        }
    }

    if (dfs_mount(dev_name, mount_path, "yaffs", 0, RT_NULL) != 0)
    {
        LOG_E("Failed to mount yaffs [%s] on '%s'.", dev_name, mount_path);
        return -RT_ERROR;
    }

    LOG_I("Mounted yaffs [%s] on '%s'.", dev_name, mount_path);
    return RT_EOK;
#else
    RT_UNUSED(dev_name);
    RT_UNUSED(mount_path);
    return -RT_ENOSYS;
#endif
}

/* Other Implementations (MSH commands) --------------------------------------*/
#ifdef FINSH_USING_MSH
static void spinand_dump_hex(rt_uint32_t page,
                             const rt_uint8_t *buf,
                             rt_uint32_t len,
                             const char *title)
{
    rt_uint32_t i;

    if (buf == RT_NULL)
    {
        return;
    }

    if (len > SPINAND_DUMP_MAX_BYTES)
    {
        len = SPINAND_DUMP_MAX_BYTES;
    }

    rt_kprintf("[%s-Page-%u]\n", title, page);
    for (i = 0U; i < len; i++)
    {
        rt_kprintf("%02X ", buf[i]);
        if ((i % 32U) == 31U)
        {
            rt_kprintf("\n");
        }
    }
    if ((len % 32U) != 0U)
    {
        rt_kprintf("\n");
    }
}

static struct rt_mtd_nand_device *spinand_get_part(int argc, char **argv, int min_args)
{
    rt_uint32_t part_idx;

    if ((s_default_bus == RT_NULL) || (argc < min_args))
    {
        return RT_NULL;
    }

    part_idx = (rt_uint32_t)atoi(argv[1]);
    if (part_idx >= s_default_bus->partition_num)
    {
        return RT_NULL;
    }

    return &s_default_bus->partitions[part_idx];
}

static int nid(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    return (spinand_mtd_read_id(RT_NULL) == RT_EOK) ? 0 : -1;
}

static int nonfi(int argc, char **argv)
{
    struct nu_spinand_onfi_params onfi;
    rt_err_t ret;

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if ((s_default_bus == RT_NULL) || (s_default_bus->qspi_device == RT_NULL))
    {
        rt_kprintf("SPI-NAND bus not initialized.\n");
        return -1;
    }

    ret = rt_mutex_take(&s_default_bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return -1;
    }

    ret = nu_spinand_onfi_read(s_default_bus->qspi_device, &onfi);
    rt_mutex_release(&s_default_bus->lock);

    if (ret != RT_EOK)
    {
        rt_kprintf("ONFI parameter page not found or CRC mismatch (err=%d).\n", ret);
        return -1;
    }

    rt_kprintf("[SPI-NAND ONFI Parameter Page] (copy #%u, CRC=0x%04X OK)\n", onfi.copy_index, onfi.crc);
    rt_kprintf("  Manufacturer    : %s (JEDEC MFR: 0x%02X)\n", onfi.manufacturer, onfi.jedec_mfr_id);
    rt_kprintf("  Model           : %s\n", onfi.model);
    rt_kprintf("  ONFI Revision   : 0x%04X\n", onfi.revision);
    rt_kprintf("  Page + OOB      : %u + %u bytes\n", onfi.page_size, onfi.oob_size);
    rt_kprintf("  Pages / Block   : %u\n", onfi.pages_per_block);
    rt_kprintf("  Blocks / LUN    : %u (LUNs: %u, max bad/LUN: %u)\n",
               onfi.blocks_per_lun, onfi.lun_count, onfi.max_bad_blocks_per_lun);
    rt_kprintf("  Bits/Cell / ECC : %u-bit/cell, %u-bit ECC\n", onfi.bits_per_cell, onfi.ecc_bits);

    return 0;
}

static int nlist(int argc, char **argv)
{
    rt_uint32_t idx;

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (s_default_bus == RT_NULL)
    {
        return -1;
    }

    rt_kprintf("\n[SPI-NAND Chip] %s (ID: 0x%06X)\n",
               s_default_bus->info.description,
               s_default_bus->info.jedec_id);

    for (idx = 0U; idx < s_default_bus->partition_num; idx++)
    {
        const struct rt_mtd_nand_device *dev = &s_default_bus->partitions[idx];
        rt_uint32_t total_kb = dev->block_total * dev->pages_per_block * (dev->page_size / 1024U);

        rt_kprintf("\n[Partition #%u] %s\n", idx, dev->parent.parent.name);
        rt_kprintf("  Blocks         : %u .. %u (%u blocks)\n",
                   dev->block_start, dev->block_end, dev->block_total);
        rt_kprintf("  Pages / Block  : %u\n", dev->pages_per_block);
        rt_kprintf("  Page + OOB     : %u + %u bytes (free OOB: %u bytes)\n",
                   dev->page_size, dev->oob_size, dev->oob_free);
        rt_kprintf("  Total Capacity : %u KB\n", total_kb);
    }

    return 0;
}

static int nread(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint8_t *data_buf = RT_NULL;
    rt_uint8_t *spare_buf = RT_NULL;
    rt_uint32_t phys_page;
    rt_err_t ret = -RT_ERROR;

    dev = spinand_get_part(argc, argv, 3);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_page>\n", argv[0]);
        return -1;
    }

    phys_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[2]);
    data_buf = (rt_uint8_t *)rt_malloc_align(dev->page_size,
                                             (RT_ALIGN_SIZE >= 64U) ? (rt_size_t)RT_ALIGN_SIZE : 64U);
    if (dev->oob_free > 0U)
    {
        spare_buf = (rt_uint8_t *)rt_malloc(dev->oob_free);
    }
    if ((data_buf == RT_NULL) || ((dev->oob_free > 0U) && (spare_buf == RT_NULL)))
    {
        goto exit_nread;
    }

    ret = spinand_mtd_read_page(dev, (rt_off_t)phys_page, data_buf, dev->page_size, spare_buf, dev->oob_free);
    if ((ret == RT_EOK) || (ret == -RT_MTD_EECC_CORRECT))
    {
        spinand_dump_hex(phys_page, data_buf, dev->page_size, "Read Data");
        spinand_dump_hex(phys_page, spare_buf, dev->oob_free, "Read OOB");
        ret = RT_EOK;
    }
    else
    {
        rt_uint8_t pr = 0U, cfg = 0U, sr = 0U;
        rt_uint8_t cmd_pr[2]  = { 0x0FU, 0xA0U };
        rt_uint8_t cmd_cfg[2] = { 0x0FU, 0xB0U };
        rt_uint8_t cmd_sr[2]  = { 0x0FU, 0xC0U };

        if ((s_default_bus != RT_NULL) && (s_default_bus->qspi_device != RT_NULL))
        {
            (void)nu_qspi_send_then_recv(s_default_bus->qspi_device, cmd_pr, 2U, &pr, 1U);
            (void)nu_qspi_send_then_recv(s_default_bus->qspi_device, cmd_cfg, 2U, &cfg, 1U);
            (void)nu_qspi_send_then_recv(s_default_bus->qspi_device, cmd_sr, 2U, &sr, 1U);
        }
        rt_kprintf("nread failed: phys_page=%u ret=%d (A0=0x%02X B0=0x%02X C0=0x%02X)\n",
                   phys_page, (int)ret, pr, cfg, sr);
    }

exit_nread:
    if (data_buf != RT_NULL)
    {
        rt_free_align(data_buf);
    }
    if (spare_buf != RT_NULL)
    {
        rt_free(spare_buf);
    }

    return (ret == RT_EOK) ? 0 : -1;
}

static int nwrite(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint8_t *data_buf;
    rt_uint32_t phys_page;
    rt_uint32_t i;
    rt_err_t ret;

    dev = spinand_get_part(argc, argv, 3);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_page>\n", argv[0]);
        return -1;
    }

    phys_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[2]);
    data_buf = (rt_uint8_t *)rt_malloc_align(dev->page_size,
                                             (RT_ALIGN_SIZE >= 64U) ? (rt_size_t)RT_ALIGN_SIZE : 64U);
    if (data_buf == RT_NULL)
    {
        return -1;
    }

    for (i = 0U; i < dev->page_size; i++)
    {
        data_buf[i] = (rt_uint8_t)((i / 5U) - i);
    }

    ret = spinand_mtd_write_page(dev, (rt_off_t)phys_page, data_buf, dev->page_size, RT_NULL, 0U);
    if (ret == RT_EOK)
    {
        spinand_dump_hex(phys_page, data_buf, dev->page_size, "Write Data");
    }

    rt_free_align(data_buf);
    return (ret == RT_EOK) ? 0 : -1;
}

static int nmove(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t src_page;
    rt_uint32_t dst_page;

    dev = spinand_get_part(argc, argv, 4);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <src_rel_page> <dst_rel_page>\n", argv[0]);
        return -1;
    }

    src_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[2]);
    dst_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[3]);

    if (spinand_mtd_move_page(dev, (rt_off_t)src_page, (rt_off_t)dst_page) != RT_EOK)
    {
        return -1;
    }

    rt_kprintf("Moved page %u -> %u.\n", src_page, dst_page);
    return 0;
}

static int nerase(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t phys_blk;

    dev = spinand_get_part(argc, argv, 3);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_block>\n", argv[0]);
        return -1;
    }

    phys_blk = dev->block_start + (rt_uint32_t)atoi(argv[2]);
    if (spinand_mtd_erase_block(dev, phys_blk) != RT_EOK)
    {
        return -1;
    }

    rt_kprintf("Erased block %u.\n", phys_blk);
    return 0;
}

static int nerase_force(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t phys_blk;

    dev = spinand_get_part(argc, argv, 3);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_block>\n", argv[0]);
        return -1;
    }

    phys_blk = dev->block_start + (rt_uint32_t)atoi(argv[2]);
    if (nu_spinand_erase_block_force(dev, phys_blk) != RT_EOK)
    {
        return -1;
    }

    rt_kprintf("Force-erased block %u.\n", phys_blk);
    return 0;
}

static int nerase_all(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t idx;
    rt_uint32_t skipped = 0U;

    dev = spinand_get_part(argc, argv, 2);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no>\n", argv[0]);
        return -1;
    }

    for (idx = 0U; idx < dev->block_total; idx++)
    {
        rt_uint32_t phys_blk = dev->block_start + idx;
        if (spinand_mtd_erase_block(dev, phys_blk) != RT_EOK)
        {
            skipped++;
        }
    }

    rt_kprintf("Erased partition %s (%u blocks, %u skipped).\n",
               dev->parent.parent.name, dev->block_total, skipped);
    return 0;
}

static int ncheck_all(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t idx;
    rt_uint32_t bad_cnt = 0U;

    dev = spinand_get_part(argc, argv, 2);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no>\n", argv[0]);
        return -1;
    }

    for (idx = 0U; idx < dev->block_total; idx++)
    {
        rt_uint32_t phys_blk = dev->block_start + idx;
        if (spinand_mtd_check_block(dev, phys_blk) != RT_EOK)
        {
            if (bad_cnt < 16U)
            {
                rt_kprintf("Block-%u (phys %u) is bad\n", idx, phys_blk);
            }
            bad_cnt++;
        }
    }

    rt_kprintf("Checked %u blocks in %s: %u bad.\n",
               dev->block_total, dev->parent.parent.name, bad_cnt);
    return 0;
}

static int nmarkbad(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t phys_blk;

    dev = spinand_get_part(argc, argv, 3);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_block>\n", argv[0]);
        return -1;
    }

    phys_blk = dev->block_start + (rt_uint32_t)atoi(argv[2]);
    if (spinand_mtd_mark_badblock(dev, phys_blk) != RT_EOK)
    {
        return -1;
    }

    rt_kprintf("Marked block %u as bad.\n", phys_blk);
    return 0;
}

#if defined(SOC_SERIES_MA35D1) || defined(SOC_SERIES_MA35D0) || defined(SOC_SERIES_MA35H0)
static int qspi0_trim(int argc, char **argv)
{
    rt_device_t rt_dev;
    rt_uint32_t max_hz = 90000000U;

    if (argc < 2)
    {
        rt_kprintf("Usage: %s <spi_dev> [max_mhz]\n", argv[0]);
        rt_kprintf("  e.g: %s qspi01\n", argv[0]);
        rt_kprintf("       %s qspi01 60\n", argv[0]);
        return -1;
    }

    rt_dev = rt_device_find(argv[1]);
    if ((rt_dev == RT_NULL) || (rt_dev->type != RT_Device_Class_SPIDevice))
    {
        LOG_E("SPI slave device '%s' not found.", argv[1]);
        return -1;
    }

    if ((s_default_bus == RT_NULL) || (s_default_bus->qspi_device != (struct rt_qspi_device *)rt_dev))
    {
        LOG_E("SPI slave device '%s' is not bound to an initialized SPI-NAND bus.", argv[1]);
        return -1;
    }

    if (argc >= 3)
    {
        rt_uint32_t mhz = (rt_uint32_t)atoi(argv[2]);
        if (mhz > 0U)
        {
            max_hz = mhz * 1000000U;
        }
        else
        {
            rt_kprintf("Usage: %s <spi_dev> [max_mhz]\n", argv[0]);
            return -1;
        }
    }

    return (nu_spinand_qspi_trim(s_default_bus, max_hz, RT_TRUE) == RT_EOK) ? 0 : -1;
}

MSH_CMD_EXPORT_ALIAS(qspi0_trim, nu_qspi0_trim, trim QSPI0 clock/drive/phase: nu_qspi0_trim <spi_dev> [max_mhz]);
#endif

MSH_CMD_EXPORT_ALIAS(nid, nu_spinand_id, read SPI-NAND JEDEC ID);
MSH_CMD_EXPORT_ALIAS(nonfi, nu_spinand_onfi, dump SPI-NAND ONFI parameter page);
MSH_CMD_EXPORT_ALIAS(nlist, nu_spinand_list, list all SPI-NAND partitions);
MSH_CMD_EXPORT_ALIAS(nread, nu_spinand_read, read SPI-NAND page: nu_spinand_read <part> <page>);
MSH_CMD_EXPORT_ALIAS(nwrite, nu_spinand_write, write SPI-NAND page: nu_spinand_write <part> <page>);
MSH_CMD_EXPORT_ALIAS(nmove, nu_spinand_move, copy SPI-NAND page: nu_spinand_move <part> <src_page> <dst_page>);
MSH_CMD_EXPORT_ALIAS(nerase, nu_spinand_erase, erase SPI-NAND block: nu_spinand_erase <part> <block>);
MSH_CMD_EXPORT_ALIAS(nerase_force, nu_spinand_erase_force, force-erase SPI-NAND block: nu_spinand_erase_force <part> <block>);
MSH_CMD_EXPORT_ALIAS(nerase_all, nu_spinand_erase_all, erase all SPI-NAND blocks: nu_spinand_erase_all <part>);
MSH_CMD_EXPORT_ALIAS(ncheck_all, nu_spinand_check_all, check SPI-NAND bad blocks: nu_spinand_check_all <part>);
MSH_CMD_EXPORT_ALIAS(nmarkbad, nu_spinand_markbad, mark SPI-NAND block bad: nu_spinand_markbad <part> <block>);
#endif /* FINSH_USING_MSH */

#endif /* defined(NU_PKG_USING_SPINAND) && defined(RT_USING_MTD_NAND) */

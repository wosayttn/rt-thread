/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(BSP_USING_FMINAND) && defined(RT_USING_MTD_NAND)

#include <stdlib.h>
#include "board.h"
#include "drv_fminand.h"
#include "nu_fminand.h"
#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.fminand"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define FMINAND_DUMP_MAX_BYTES 64U

/* Types / Structures --------------------------------------------------------*/
struct nu_fminand_dev
{
    struct nu_fminand_chip chip;
    struct rt_mutex lock;
    rt_bool_t initialized;
};
typedef struct nu_fminand_dev *nu_fminand_dev_t;

/* Static Variables ----------------------------------------------------------*/
static struct nu_fminand_dev s_fminand_dev;

/* Functions Implementation --------------------------------------------------*/
static nu_fminand_dev_t fminand_get_dev(const struct rt_mtd_nand_device *device)
{
    if ((device != RT_NULL) && (device->priv != RT_NULL))
    {
        return (nu_fminand_dev_t)device->priv;
    }

    return &s_fminand_dev;
}

static rt_bool_t fminand_is_block_in_range(const struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    if (device == RT_NULL)
    {
        return RT_FALSE;
    }

    return ((block >= device->block_start) && (block <= device->block_end)) ? RT_TRUE : RT_FALSE;
}

static rt_bool_t fminand_is_page_in_range(const struct rt_mtd_nand_device *device, rt_off_t page)
{
    rt_uint32_t block;

    if ((device == RT_NULL) || (page < 0) || (device->pages_per_block == 0U))
    {
        return RT_FALSE;
    }

    block = (rt_uint32_t)page / device->pages_per_block;
    return fminand_is_block_in_range(device, block);
}

static rt_err_t fminand_read_id(struct rt_mtd_nand_device *device)
{
    nu_fminand_dev_t dev = fminand_get_dev(device);
    rt_uint8_t id[FMINAND_ID_LEN] = { 0 };
    rt_err_t ret;

    ret = rt_mutex_take(&dev->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = nu_fminand_hw_read_id(id, FMINAND_ID_LEN);
    rt_mutex_release(&dev->lock);

    if (ret == RT_EOK)
    {
        LOG_I("FMI NAND ID: %02x %02x %02x %02x %02x",
              id[0], id[1], id[2], id[3], id[4]);
    }

    return ret;
}

static rt_err_t fminand_read_page(struct rt_mtd_nand_device *device,
                                  rt_off_t page,
                                  rt_uint8_t *data,
                                  rt_uint32_t data_len,
                                  rt_uint8_t *spare,
                                  rt_uint32_t spare_len)
{
    nu_fminand_dev_t dev = fminand_get_dev(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if (!fminand_is_page_in_range(device, page))
    {
        LOG_E("read page out of partition range: %ld", (long)page);
        return -RT_MTD_EIO;
    }

    if (((data != RT_NULL) && (data_len > dev->chip.page_size)) ||
        ((spare != RT_NULL) && (spare_len > dev->chip.oob_size)))
    {
        return -RT_EINVAL;
    }

    ret = rt_mutex_take(&dev->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_err = nu_fminand_hw_read_page(&dev->chip,
                                     (rt_uint32_t)page,
                                     data,
                                     data_len,
                                     spare,
                                     spare_len);
    rt_mutex_release(&dev->lock);

    if (hw_err == RT_EOK)
    {
        return RT_EOK;
    }
    if (hw_err == -RT_EIO)
    {
        return -RT_MTD_EECC;
    }

    return -RT_MTD_EIO;
}

static rt_err_t fminand_write_page(struct rt_mtd_nand_device *device,
                                   rt_off_t page,
                                   const rt_uint8_t *data,
                                   rt_uint32_t data_len,
                                   const rt_uint8_t *spare,
                                   rt_uint32_t spare_len)
{
    nu_fminand_dev_t dev = fminand_get_dev(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if (!fminand_is_page_in_range(device, page))
    {
        LOG_E("write page out of partition range: %ld", (long)page);
        return -RT_MTD_EIO;
    }

    if (((data != RT_NULL) && (data_len > dev->chip.page_size)) ||
        ((spare != RT_NULL) && (spare_len > dev->chip.oob_size)))
    {
        return -RT_EINVAL;
    }

    ret = rt_mutex_take(&dev->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_err = nu_fminand_hw_write_page(&dev->chip,
                                      (rt_uint32_t)page,
                                      data,
                                      data_len,
                                      spare,
                                      spare_len);
    rt_mutex_release(&dev->lock);

    return (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

rt_err_t nu_fminand_write_page_raw(struct rt_mtd_nand_device *device,
                                   rt_off_t page,
                                   const rt_uint8_t *data,
                                   rt_uint32_t data_len)
{
    nu_fminand_dev_t dev = fminand_get_dev(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if (!fminand_is_page_in_range(device, page))
    {
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&dev->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_err = nu_fminand_hw_write_page_raw(&dev->chip, (rt_uint32_t)page, data, data_len);
    rt_mutex_release(&dev->lock);

    return (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

static rt_err_t fminand_move_page(struct rt_mtd_nand_device *device,
                                  rt_off_t src_page,
                                  rt_off_t dst_page)
{
    nu_fminand_dev_t dev = fminand_get_dev(device);
    rt_uint8_t *page_buf = RT_NULL;
    rt_uint8_t *oob_buf = RT_NULL;
    rt_err_t ret;

    if (!fminand_is_page_in_range(device, src_page) || !fminand_is_page_in_range(device, dst_page))
    {
        LOG_E("move page out of range: src=%ld dst=%ld", (long)src_page, (long)dst_page);
        return -RT_MTD_EIO;
    }

    page_buf = (rt_uint8_t *)rt_malloc_align(dev->chip.page_size, 32);
    oob_buf  = (rt_uint8_t *)rt_malloc(dev->chip.oob_free);
    if ((page_buf == RT_NULL) || (oob_buf == RT_NULL))
    {
        if (page_buf != RT_NULL)
        {
            rt_free_align(page_buf);
        }
        if (oob_buf != RT_NULL)
        {
            rt_free(oob_buf);
        }
        return -RT_MTD_ENOMEM;
    }

    ret = fminand_read_page(device, src_page, page_buf, dev->chip.page_size, oob_buf, dev->chip.oob_free);
    if (ret == RT_EOK)
    {
        ret = fminand_write_page(device, dst_page, page_buf, dev->chip.page_size, oob_buf, dev->chip.oob_free);
    }

    rt_free_align(page_buf);
    rt_free(oob_buf);

    return ret;
}

rt_err_t nu_fminand_erase_block_force(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    nu_fminand_dev_t dev = fminand_get_dev(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if (!fminand_is_block_in_range(device, block))
    {
        LOG_E("force erase block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&dev->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_err = nu_fminand_hw_erase_block(&dev->chip, block);
    rt_mutex_release(&dev->lock);

    return (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

static rt_err_t fminand_erase_block(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    nu_fminand_dev_t dev = fminand_get_dev(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if (!fminand_is_block_in_range(device, block))
    {
        LOG_E("erase block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&dev->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    if (nu_fminand_hw_check_bad(&dev->chip, block))
    {
        rt_mutex_release(&dev->lock);
        LOG_W("skip erasing bad block %u", block);
        return -RT_MTD_EIO;
    }

    hw_err = nu_fminand_hw_erase_block(&dev->chip, block);
    rt_mutex_release(&dev->lock);

    return (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

static rt_err_t fminand_check_block(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    nu_fminand_dev_t dev = fminand_get_dev(device);
    rt_err_t ret;
    rt_bool_t is_bad;

    if (!fminand_is_block_in_range(device, block))
    {
        LOG_E("check block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&dev->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    is_bad = nu_fminand_hw_check_bad(&dev->chip, block);
    rt_mutex_release(&dev->lock);

    return is_bad ? -RT_ERROR : RT_EOK;
}

static rt_err_t fminand_mark_badblock(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    nu_fminand_dev_t dev = fminand_get_dev(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if (!fminand_is_block_in_range(device, block))
    {
        LOG_E("mark bad block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&dev->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_err = nu_fminand_hw_mark_badblock(&dev->chip, block);
    rt_mutex_release(&dev->lock);

    return (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

static const struct rt_mtd_nand_driver_ops s_fminand_mtd_ops =
{
    fminand_read_id,
    fminand_read_page,
    fminand_write_page,
    fminand_move_page,
    fminand_erase_block,
    fminand_check_block,
    fminand_mark_badblock
};

static rt_err_t fminand_register_partitions(nu_fminand_dev_t dev)
{
    rt_uint32_t idx;
    char dev_name[8];
    rt_err_t ret = RT_EOK;

    for (idx = 0U; idx < MTD_FMINAND_PARTITION_NUM; idx++)
    {
        struct rt_mtd_nand_device *part = &mtd_partitions[idx];

        if (part->block_end >= dev->chip.total_blocks)
        {
            part->block_end = dev->chip.total_blocks - 1U;
        }
        if (part->block_end >= part->block_start)
        {
            part->block_total = (rt_uint16_t)(part->block_end - part->block_start + 1U);
        }

        part->page_size       = (rt_uint16_t)dev->chip.page_size;
        part->pages_per_block = dev->chip.pages_per_block;
        part->oob_size        = (rt_uint16_t)dev->chip.oob_size;
        part->oob_free        = (rt_uint16_t)dev->chip.oob_free;
        part->plane_num       = 1U;
        part->ops             = &s_fminand_mtd_ops;
        part->priv            = dev;

        rt_snprintf(dev_name, sizeof(dev_name), "nand%u", idx);
        ret = rt_mtd_nand_register_device(dev_name, part);
        if (ret != RT_EOK)
        {
            LOG_E("failed to register %s: %d", dev_name, ret);
            while (idx > 0U)
            {
                idx--;
                rt_device_unregister(&mtd_partitions[idx].parent);
            }
            return ret;
        }
    }

    return RT_EOK;
}

int rt_hw_mtd_fminand_init(void)
{
    rt_err_t ret;

    if (s_fminand_dev.initialized)
    {
        return RT_EOK;
    }

    ret = rt_mutex_init(&s_fminand_dev.lock, "fminand", RT_IPC_FLAG_PRIO);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = nu_fminand_hw_init(&s_fminand_dev.chip);
    if (ret != RT_EOK)
    {
        rt_mutex_detach(&s_fminand_dev.lock);
        return ret;
    }

    LOG_I("FMI NAND ID [%02x %02x %02x %02x]: %u MB, page=%u+%u B, block=%u pages, blocks=%u",
          s_fminand_dev.chip.id[0],
          s_fminand_dev.chip.id[1],
          s_fminand_dev.chip.id[2],
          s_fminand_dev.chip.id[3],
          (rt_uint32_t)(s_fminand_dev.chip.total_size >> 20),
          s_fminand_dev.chip.page_size,
          s_fminand_dev.chip.oob_size,
          s_fminand_dev.chip.pages_per_block,
          s_fminand_dev.chip.total_blocks);

    ret = fminand_register_partitions(&s_fminand_dev);
    if (ret != RT_EOK)
    {
        rt_mutex_detach(&s_fminand_dev.lock);
        return ret;
    }

    s_fminand_dev.initialized = RT_TRUE;
    return RT_EOK;
}
INIT_DEVICE_EXPORT(rt_hw_mtd_fminand_init);

/* Other Implementations (MSH commands) --------------------------------------*/
#ifdef FINSH_USING_MSH
static void fminand_dump_hex(rt_uint32_t page, const rt_uint8_t *buf, rt_uint32_t len, const char *title)
{
    rt_uint32_t i;

    if (buf == RT_NULL)
    {
        return;
    }

    if (len > FMINAND_DUMP_MAX_BYTES)
    {
        len = FMINAND_DUMP_MAX_BYTES;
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

static int nid(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    return (fminand_read_id(RT_NULL) == RT_EOK) ? 0 : -1;
}

static int nlist(int argc, char **argv)
{
    rt_uint32_t idx;

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    for (idx = 0U; idx < MTD_FMINAND_PARTITION_NUM; idx++)
    {
        const struct rt_mtd_nand_device *dev = &mtd_partitions[idx];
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
    rt_uint32_t part_idx;
    rt_uint32_t phys_page;
    rt_err_t ret = -RT_ERROR;

    if (argc != 3)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_page>\n", argv[0]);
        return -1;
    }

    part_idx = (rt_uint32_t)atoi(argv[1]);
    if (part_idx >= MTD_FMINAND_PARTITION_NUM)
    {
        return -1;
    }

    dev       = &mtd_partitions[part_idx];
    phys_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[2]);
    data_buf  = (rt_uint8_t *)rt_malloc_align(dev->page_size, 32);
    spare_buf = (rt_uint8_t *)rt_malloc(dev->oob_size);
    if ((data_buf == RT_NULL) || (spare_buf == RT_NULL))
    {
        goto exit_nread;
    }

    ret = fminand_read_page(dev, (rt_off_t)phys_page, data_buf, dev->page_size, spare_buf, dev->oob_size);
    if (ret == RT_EOK)
    {
        fminand_dump_hex(phys_page, data_buf, dev->page_size, "Read Data");
        fminand_dump_hex(phys_page, spare_buf, dev->oob_size, "Read Spare");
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
    rt_uint32_t part_idx;
    rt_uint32_t phys_page;
    rt_uint32_t i;
    rt_err_t ret;

    if (argc != 3)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_page>\n", argv[0]);
        return -1;
    }

    part_idx = (rt_uint32_t)atoi(argv[1]);
    if (part_idx >= MTD_FMINAND_PARTITION_NUM)
    {
        return -1;
    }

    dev       = &mtd_partitions[part_idx];
    phys_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[2]);
    data_buf  = (rt_uint8_t *)rt_malloc_align(dev->page_size, 32);
    if (data_buf == RT_NULL)
    {
        return -1;
    }

    for (i = 0U; i < dev->page_size; i++)
    {
        data_buf[i] = (rt_uint8_t)((i / 5U) - i);
    }

    ret = fminand_write_page(dev, (rt_off_t)phys_page, data_buf, dev->page_size, RT_NULL, 0U);
    if (ret == RT_EOK)
    {
        fminand_dump_hex(phys_page, data_buf, dev->page_size, "Write Data");
    }

    rt_free_align(data_buf);
    return (ret == RT_EOK) ? 0 : -1;
}

static int nmove(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t part_idx;
    rt_uint32_t src_page;
    rt_uint32_t dst_page;

    if (argc != 4)
    {
        rt_kprintf("Usage: %s <partition_no> <src_rel_page> <dst_rel_page>\n", argv[0]);
        return -1;
    }

    part_idx = (rt_uint32_t)atoi(argv[1]);
    if (part_idx >= MTD_FMINAND_PARTITION_NUM)
    {
        return -1;
    }

    dev      = &mtd_partitions[part_idx];
    src_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[2]);
    dst_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[3]);

    if (fminand_move_page(dev, (rt_off_t)src_page, (rt_off_t)dst_page) != RT_EOK)
    {
        return -1;
    }

    rt_kprintf("Moved page %u -> %u in partition %u.\n", src_page, dst_page, part_idx);
    return 0;
}

static int nerase(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t part_idx;
    rt_uint32_t phys_blk;

    if (argc != 3)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_block>\n", argv[0]);
        return -1;
    }

    part_idx = (rt_uint32_t)atoi(argv[1]);
    if (part_idx >= MTD_FMINAND_PARTITION_NUM)
    {
        return -1;
    }

    dev      = &mtd_partitions[part_idx];
    phys_blk = dev->block_start + (rt_uint32_t)atoi(argv[2]);
    if (fminand_erase_block(dev, phys_blk) != RT_EOK)
    {
        return -1;
    }

    rt_kprintf("Erased block %u in partition %u.\n", phys_blk, part_idx);
    return 0;
}

static int nerase_force(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t part_idx;
    rt_uint32_t phys_blk;

    if (argc != 3)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_block>\n", argv[0]);
        return -1;
    }

    part_idx = (rt_uint32_t)atoi(argv[1]);
    if (part_idx >= MTD_FMINAND_PARTITION_NUM)
    {
        return -1;
    }

    dev      = &mtd_partitions[part_idx];
    phys_blk = dev->block_start + (rt_uint32_t)atoi(argv[2]);
    if (nu_fminand_erase_block_force(dev, phys_blk) != RT_EOK)
    {
        return -1;
    }

    rt_kprintf("Force-erased block %u in partition %u.\n", phys_blk, part_idx);
    return 0;
}

static int ncheck_all(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t part_idx;
    rt_uint32_t idx;
    rt_uint32_t bad_cnt = 0U;

    if (argc != 2)
    {
        rt_kprintf("Usage: %s <partition_no>\n", argv[0]);
        return -1;
    }

    part_idx = (rt_uint32_t)atoi(argv[1]);
    if (part_idx >= MTD_FMINAND_PARTITION_NUM)
    {
        return -1;
    }

    dev = &mtd_partitions[part_idx];
    for (idx = 0U; idx < dev->block_total; idx++)
    {
        rt_uint32_t phys_blk = dev->block_start + idx;
        if (fminand_check_block(dev, phys_blk) != RT_EOK)
        {
            rt_kprintf("Partition:%u Block-%u (phys %u) is bad\n", part_idx, idx, phys_blk);
            bad_cnt++;
        }
    }

    rt_kprintf("Partition:%u checked %u blocks, bad=%u\n", part_idx, dev->block_total, bad_cnt);
    return 0;
}

MSH_CMD_EXPORT(nid, read fminand manufacturer and device id);
MSH_CMD_EXPORT(nlist, list all partition information on fminand);
MSH_CMD_EXPORT(nread, read fminand page);
MSH_CMD_EXPORT(nwrite, write fminand page);
MSH_CMD_EXPORT(nmove, copy fminand page);
MSH_CMD_EXPORT(nerase, erase a block in fminand partition);
MSH_CMD_EXPORT(nerase_force, force erase a block in fminand partition);
MSH_CMD_EXPORT(ncheck_all, check all blocks in fminand partition);
#endif /* FINSH_USING_MSH */

#endif /* defined(BSP_USING_FMINAND) && defined(RT_USING_MTD_NAND) */

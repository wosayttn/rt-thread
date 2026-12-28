/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(NU_PKG_USING_RAWNAND) || defined(BSP_USING_FMINAND) || defined(BSP_USING_NFI)

#include <stdlib.h>
#include "rawnand.h"
#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>

#if defined(RT_USING_DFS)
#include <dfs_fs.h>
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.rawnand"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define RAWNAND_DUMP_MAX_BYTES 64U

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/

/* Static Variables ----------------------------------------------------------*/
static nu_rawnand_bus_t s_default_bus = RT_NULL;

/* Functions Implementation --------------------------------------------------*/
static nu_rawnand_bus_t rawnand_get_bus(const struct rt_mtd_nand_device *device)
{
    if ((device != RT_NULL) && (device->parent.user_data != RT_NULL))
    {
        return (nu_rawnand_bus_t)device->parent.user_data;
    }

    return s_default_bus;
}

static rt_bool_t rawnand_is_block_in_range(const struct rt_mtd_nand_device *device,
                                           rt_uint32_t block)
{
    if (device == RT_NULL)
    {
        return RT_FALSE;
    }

    return ((block >= device->block_start) && (block <= device->block_end)) ? RT_TRUE : RT_FALSE;
}

static rt_bool_t rawnand_is_page_in_range(const struct rt_mtd_nand_device *device,
                                          rt_off_t page)
{
    rt_uint32_t block;

    if ((device == RT_NULL) || (page < 0) || (device->pages_per_block == 0U))
    {
        return RT_FALSE;
    }

    block = (rt_uint32_t)page / device->pages_per_block;
    return rawnand_is_block_in_range(device, block);
}

static rt_err_t rawnand_mtd_read_id(struct rt_mtd_nand_device *device)
{
    nu_rawnand_bus_t bus = rawnand_get_bus(device);
    rt_uint8_t id[RAWNAND_ID_LEN] = { 0 };
    rt_err_t ret;

    if (bus == RT_NULL)
    {
        return -RT_EINVAL;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = nu_rawnand_chip_read_id(bus, id, RAWNAND_ID_LEN);
    rt_mutex_release(&bus->lock);

    if (ret == RT_EOK)
    {
        LOG_I("Raw NAND ID: %02x %02x %02x %02x %02x (%s%s%s%s)",
              id[0],
              id[1],
              id[2],
              id[3],
              id[4],
              bus->chip.is_onfi ? "ONFI: " : "JEDEC: ",
              bus->chip.vendor,
              (bus->chip.model[0] != '\0') ? " " : "",
              bus->chip.model);
    }

    return ret;
}

static rt_err_t rawnand_mtd_read_page(struct rt_mtd_nand_device *device,
                                      rt_off_t page,
                                      rt_uint8_t *data,
                                      rt_uint32_t data_len,
                                      rt_uint8_t *spare,
                                      rt_uint32_t spare_len)
{
    nu_rawnand_bus_t bus = rawnand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if ((bus == RT_NULL) || !rawnand_is_page_in_range(device, page))
    {
        LOG_E("read page out of partition range: %ld", (long)page);
        return -RT_MTD_EIO;
    }

    if (((data != RT_NULL) && (data_len > bus->chip.page_size)) ||
        ((spare != RT_NULL) && (spare_len > bus->chip.oob_size)))
    {
        return -RT_EINVAL;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_err = bus->ops->read_page_hwecc(bus,
                                       (rt_uint32_t)page,
                                       data,
                                       data_len,
                                       spare,
                                       spare_len);
    rt_mutex_release(&bus->lock);

    if (hw_err == RT_EOK)
    {
        return RT_EOK;
    }
    if ((hw_err == -RT_MTD_EECC_CORRECT) || (hw_err == RT_MTD_EECC_CORRECT))
    {
        return -RT_MTD_EECC_CORRECT;
    }
    if ((hw_err == -RT_EIO) || (hw_err == -RT_MTD_EECC) || (hw_err == RT_MTD_EECC))
    {
        return -RT_MTD_EECC;
    }

    return -RT_MTD_EIO;
}

static rt_err_t rawnand_mtd_write_page(struct rt_mtd_nand_device *device,
                                       rt_off_t page,
                                       const rt_uint8_t *data,
                                       rt_uint32_t data_len,
                                       const rt_uint8_t *spare,
                                       rt_uint32_t spare_len)
{
    nu_rawnand_bus_t bus = rawnand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if ((bus == RT_NULL) || !rawnand_is_page_in_range(device, page))
    {
        LOG_E("write page out of partition range: %ld", (long)page);
        return -RT_MTD_EIO;
    }

    if (((data != RT_NULL) && (data_len > bus->chip.page_size)) ||
        ((spare != RT_NULL) && (spare_len > bus->chip.oob_size)))
    {
        return -RT_EINVAL;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_err = bus->ops->write_page_hwecc(bus,
                                        (rt_uint32_t)page,
                                        data,
                                        data_len,
                                        spare,
                                        spare_len);
    rt_mutex_release(&bus->lock);

    return (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

static rt_err_t rawnand_mtd_move_page(struct rt_mtd_nand_device *device,
                                      rt_off_t src_page,
                                      rt_off_t dst_page)
{
    nu_rawnand_bus_t bus = rawnand_get_bus(device);
    rt_uint8_t oob_stack[RAWNAND_MAX_OOB_SIZE];
    rt_uint8_t *oob_ptr = RT_NULL;
    rt_uint32_t oob_len = 0U;
    rt_size_t align = (RT_ALIGN_SIZE >= 64U) ? (rt_size_t)RT_ALIGN_SIZE : 64U;
    rt_err_t ret;
    rt_err_t hw_err;

    if ((bus == RT_NULL) ||
        !rawnand_is_page_in_range(device, src_page) ||
        !rawnand_is_page_in_range(device, dst_page))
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
        bus->move_buf = (rt_uint8_t *)rt_malloc_align(bus->chip.page_size, align);
        if (bus->move_buf == RT_NULL)
        {
            rt_mutex_release(&bus->lock);
            return -RT_MTD_ENOMEM;
        }
    }

    if ((bus->chip.oob_free > 0U) && (bus->chip.oob_free <= RAWNAND_MAX_OOB_SIZE))
    {
        oob_ptr = oob_stack;
        oob_len = bus->chip.oob_free;
    }

    hw_err = bus->ops->read_page_hwecc(bus,
                                       (rt_uint32_t)src_page,
                                       bus->move_buf,
                                       bus->chip.page_size,
                                       oob_ptr,
                                       oob_len);
    if ((hw_err == RT_EOK) || (hw_err == -RT_MTD_EECC_CORRECT) || (hw_err == RT_MTD_EECC_CORRECT))
    {
        hw_err = bus->ops->write_page_hwecc(bus,
                                            (rt_uint32_t)dst_page,
                                            bus->move_buf,
                                            bus->chip.page_size,
                                            oob_ptr,
                                            oob_len);
        ret = (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
    }
    else if (hw_err == -RT_EIO)
    {
        ret = -RT_MTD_EECC;
    }
    else
    {
        ret = -RT_MTD_EIO;
    }

    rt_mutex_release(&bus->lock);
    return ret;
}

static rt_err_t rawnand_mtd_erase_block(struct rt_mtd_nand_device *device,
                                        rt_uint32_t block)
{
    nu_rawnand_bus_t bus = rawnand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if ((bus == RT_NULL) || !rawnand_is_block_in_range(device, block))
    {
        LOG_E("erase block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    if (nu_rawnand_chip_check_bad(bus, block))
    {
        rt_mutex_release(&bus->lock);
        LOG_W("skip erasing bad block %u", block);
        return -RT_MTD_EIO;
    }

    hw_err = nu_rawnand_chip_erase_block(bus, block);
    rt_mutex_release(&bus->lock);

    return (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

static rt_err_t rawnand_mtd_check_block(struct rt_mtd_nand_device *device,
                                        rt_uint32_t block)
{
    nu_rawnand_bus_t bus = rawnand_get_bus(device);
    rt_err_t ret;
    rt_bool_t is_bad;

    if ((bus == RT_NULL) || !rawnand_is_block_in_range(device, block))
    {
        LOG_E("check block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    is_bad = nu_rawnand_chip_check_bad(bus, block);
    rt_mutex_release(&bus->lock);

    return is_bad ? -RT_ERROR : RT_EOK;
}

static rt_err_t rawnand_mtd_mark_badblock(struct rt_mtd_nand_device *device,
                                          rt_uint32_t block)
{
    nu_rawnand_bus_t bus = rawnand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if ((bus == RT_NULL) || !rawnand_is_block_in_range(device, block))
    {
        LOG_E("mark bad block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_err = nu_rawnand_chip_mark_bad(bus, block);
    rt_mutex_release(&bus->lock);

    return (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

static const struct rt_mtd_nand_driver_ops s_rawnand_mtd_ops =
{
    rawnand_mtd_read_id,
    rawnand_mtd_read_page,
    rawnand_mtd_write_page,
    rawnand_mtd_move_page,
    rawnand_mtd_erase_block,
    rawnand_mtd_check_block,
    rawnand_mtd_mark_badblock
};

rt_err_t nu_rawnand_erase_block_force(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    nu_rawnand_bus_t bus = rawnand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if ((bus == RT_NULL) || !rawnand_is_block_in_range(device, block))
    {
        LOG_E("force erase block out of range: %u", block);
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_err = nu_rawnand_chip_erase_block(bus, block);
    if (hw_err == RT_EOK)
    {
        nu_rawnand_bbt_invalidate(bus, block);
    }
    rt_mutex_release(&bus->lock);

    return (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

rt_err_t nu_rawnand_write_page_raw(struct rt_mtd_nand_device *device,
                                   rt_off_t page,
                                   const rt_uint8_t *data,
                                   rt_uint32_t data_len)
{
    nu_rawnand_bus_t bus = rawnand_get_bus(device);
    rt_err_t ret;
    rt_err_t hw_err;

    if ((bus == RT_NULL) || !rawnand_is_page_in_range(device, page))
    {
        return -RT_MTD_EIO;
    }

    ret = rt_mutex_take(&bus->lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    hw_err = nu_rawnand_chip_write_page_raw(bus, (rt_uint32_t)page, data, data_len);
    rt_mutex_release(&bus->lock);

    return (hw_err == RT_EOK) ? RT_EOK : -RT_MTD_EIO;
}

rt_err_t nu_rawnand_mtd_register(nu_rawnand_bus_t bus,
                                 struct rt_mtd_nand_device *partitions,
                                 rt_uint32_t partition_num,
                                 const char *name_prefix)
{
    rt_uint32_t idx;
    char dev_name[RT_NAME_MAX];
    const char *prefix = (name_prefix != RT_NULL) ? name_prefix : "nand";
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->ops == RT_NULL) ||
        (partitions == RT_NULL) || (partition_num == 0U))
    {
        return -RT_EINVAL;
    }

    if (bus->initialized)
    {
        return RT_EOK;
    }

    ret = rt_mutex_init(&bus->lock, prefix, RT_IPC_FLAG_PRIO);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = nu_rawnand_chip_detect(bus);
    if (ret != RT_EOK)
    {
        rt_mutex_detach(&bus->lock);
        return ret;
    }

    ret = nu_rawnand_bbt_init(bus);
    if (ret != RT_EOK)
    {
        rt_mutex_detach(&bus->lock);
        return ret;
    }

    LOG_I("Raw NAND ID [%02x %02x %02x %02x] %s%s%s%s: %u MB, page=%u+%u B (free=%u), ppb=%u, blocks=%u",
          bus->chip.id[0],
          bus->chip.id[1],
          bus->chip.id[2],
          bus->chip.id[3],
          bus->chip.is_onfi ? "ONFI " : "",
          bus->chip.vendor,
          (bus->chip.model[0] != '\0') ? " " : "",
          bus->chip.model,
          (rt_uint32_t)(bus->chip.total_size >> 20),
          bus->chip.page_size,
          bus->chip.oob_size,
          bus->chip.oob_free,
          bus->chip.pages_per_block,
          bus->chip.total_blocks);

    for (idx = 0U; idx < partition_num; idx++)
    {
        struct rt_mtd_nand_device *part = &partitions[idx];

        if (part->block_end >= bus->chip.total_blocks)
        {
            part->block_end = bus->chip.total_blocks - 1U;
        }
        if (part->block_end >= part->block_start)
        {
            part->block_total = (rt_uint16_t)(part->block_end - part->block_start + 1U);
        }

        part->page_size       = (rt_uint16_t)bus->chip.page_size;
        part->pages_per_block = bus->chip.pages_per_block;
        part->oob_size        = (rt_uint16_t)bus->chip.oob_size;
        part->oob_free        = (rt_uint16_t)bus->chip.oob_free;
        part->plane_num       = 1U;
        part->ops             = &s_rawnand_mtd_ops;
        part->priv            = RT_NULL; /* Reserved for upper FS such as YAFFS2 */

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
            nu_rawnand_bbt_deinit(bus);
            rt_mutex_detach(&bus->lock);
            return ret;
        }
        /* Store controller bus in rt_device::user_data after register */
        part->parent.user_data = bus;
    }

    bus->partitions    = partitions;
    bus->partition_num = partition_num;
    bus->initialized   = RT_TRUE;

    if (s_default_bus == RT_NULL)
    {
        s_default_bus = bus;
    }

    return RT_EOK;
}

rt_err_t nu_rawnand_mount_yaffs_partition(const char *dev_name, const char *mount_path)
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
        yaffs_start_up(mtd_dev, mount_path);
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
static void rawnand_dump_hex(rt_uint32_t page,
                             const rt_uint8_t *buf,
                             rt_uint32_t len,
                             const char *title)
{
    rt_uint32_t i;

    if (buf == RT_NULL)
    {
        return;
    }

    if (len > RAWNAND_DUMP_MAX_BYTES)
    {
        len = RAWNAND_DUMP_MAX_BYTES;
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

static struct rt_mtd_nand_device *rawnand_get_part(int argc, char **argv, int min_args)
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

    return (rawnand_mtd_read_id(RT_NULL) == RT_EOK) ? 0 : -1;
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

    rt_kprintf("\n[Raw NAND Chip] %s%s%s (%s, ID: %02X %02X %02X %02X)\n",
               s_default_bus->chip.vendor,
               (s_default_bus->chip.model[0] != '\0') ? " " : "",
               s_default_bus->chip.model,
               s_default_bus->chip.is_onfi ? "ONFI" : "JEDEC",
               s_default_bus->chip.id[0],
               s_default_bus->chip.id[1],
               s_default_bus->chip.id[2],
               s_default_bus->chip.id[3]);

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

    dev = rawnand_get_part(argc, argv, 3);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_page>\n", argv[0]);
        return -1;
    }

    phys_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[2]);
    data_buf  = (rt_uint8_t *)rt_malloc_align(dev->page_size, RT_ALIGN_SIZE);
    spare_buf = (rt_uint8_t *)rt_malloc(dev->oob_size);
    if ((data_buf == RT_NULL) || (spare_buf == RT_NULL))
    {
        goto exit_nread;
    }

    ret = rawnand_mtd_read_page(dev, (rt_off_t)phys_page, data_buf, dev->page_size, spare_buf, dev->oob_size);
    if ((ret == RT_EOK) || (ret == -RT_MTD_EECC_CORRECT))
    {
        rawnand_dump_hex(phys_page, data_buf, dev->page_size, "Read Data");
        rawnand_dump_hex(phys_page, spare_buf, dev->oob_size, "Read Spare");
        ret = RT_EOK;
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

    dev = rawnand_get_part(argc, argv, 3);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_page>\n", argv[0]);
        return -1;
    }

    phys_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[2]);
    data_buf  = (rt_uint8_t *)rt_malloc_align(dev->page_size, RT_ALIGN_SIZE);
    if (data_buf == RT_NULL)
    {
        return -1;
    }

    for (i = 0U; i < dev->page_size; i++)
    {
        data_buf[i] = (rt_uint8_t)((i / 5U) - i);
    }

    ret = rawnand_mtd_write_page(dev, (rt_off_t)phys_page, data_buf, dev->page_size, RT_NULL, 0U);
    if (ret == RT_EOK)
    {
        rawnand_dump_hex(phys_page, data_buf, dev->page_size, "Write Data");
    }

    rt_free_align(data_buf);
    return (ret == RT_EOK) ? 0 : -1;
}

static int nmove(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t src_page;
    rt_uint32_t dst_page;

    dev = rawnand_get_part(argc, argv, 4);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <src_rel_page> <dst_rel_page>\n", argv[0]);
        return -1;
    }

    src_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[2]);
    dst_page = (dev->block_start * dev->pages_per_block) + (rt_uint32_t)atoi(argv[3]);

    if (rawnand_mtd_move_page(dev, (rt_off_t)src_page, (rt_off_t)dst_page) != RT_EOK)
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

    dev = rawnand_get_part(argc, argv, 3);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_block>\n", argv[0]);
        return -1;
    }

    phys_blk = dev->block_start + (rt_uint32_t)atoi(argv[2]);
    if (rawnand_mtd_erase_block(dev, phys_blk) != RT_EOK)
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

    dev = rawnand_get_part(argc, argv, 3);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no> <rel_block>\n", argv[0]);
        return -1;
    }

    phys_blk = dev->block_start + (rt_uint32_t)atoi(argv[2]);
    if (nu_rawnand_erase_block_force(dev, phys_blk) != RT_EOK)
    {
        return -1;
    }

    rt_kprintf("Force-erased block %u.\n", phys_blk);
    return 0;
}

static int ncheck_all(int argc, char **argv)
{
    struct rt_mtd_nand_device *dev;
    rt_uint32_t idx;
    rt_uint32_t bad_cnt = 0U;

    dev = rawnand_get_part(argc, argv, 2);
    if (dev == RT_NULL)
    {
        rt_kprintf("Usage: %s <partition_no>\n", argv[0]);
        return -1;
    }

    for (idx = 0U; idx < dev->block_total; idx++)
    {
        rt_uint32_t phys_blk = dev->block_start + idx;
        if (rawnand_mtd_check_block(dev, phys_blk) != RT_EOK)
        {
            rt_kprintf("Block-%u (phys %u) is bad\n", idx, phys_blk);
            bad_cnt++;
        }
    }

    rt_kprintf("Checked %u blocks, bad=%u\n", dev->block_total, bad_cnt);
    return 0;
}

#if defined(NU_PKG_USING_SPINAND)
MSH_CMD_EXPORT_ALIAS(nid, rnid, read rawnand manufacturer and device id);
MSH_CMD_EXPORT_ALIAS(nlist, rnlist, list all partition information on rawnand);
MSH_CMD_EXPORT_ALIAS(nread, rnread, read rawnand page);
MSH_CMD_EXPORT_ALIAS(nwrite, rnwrite, write rawnand page);
MSH_CMD_EXPORT_ALIAS(nmove, rnmove, copy rawnand page);
MSH_CMD_EXPORT_ALIAS(nerase, rnerase, erase a block in rawnand partition);
MSH_CMD_EXPORT_ALIAS(nerase_force, rnerase_force, force erase a block in rawnand partition);
MSH_CMD_EXPORT_ALIAS(ncheck_all, rncheck_all, check all blocks in rawnand partition);
#else
MSH_CMD_EXPORT(nid, read rawnand manufacturer and device id);
MSH_CMD_EXPORT(nlist, list all partition information on rawnand);
MSH_CMD_EXPORT(nread, read rawnand page);
MSH_CMD_EXPORT(nwrite, write rawnand page);
MSH_CMD_EXPORT(nmove, copy rawnand page);
MSH_CMD_EXPORT(nerase, erase a block in rawnand partition);
MSH_CMD_EXPORT(nerase_force, force erase a block in rawnand partition);
MSH_CMD_EXPORT(ncheck_all, check all blocks in rawnand partition);
#endif
#endif /* FINSH_USING_MSH */

#endif /* defined(NU_PKG_USING_RAWNAND) || defined(BSP_USING_FMINAND) || defined(BSP_USING_NFI) */

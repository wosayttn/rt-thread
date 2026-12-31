/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if (defined(NU_PKG_USING_DHARA) || defined(PKG_USING_DHARA)) && defined(PKG_DHARA_USING_SAMPLE)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nu_dhara.h"
#include <drivers/mtd_nand.h>
#include <rtdevice.h>
#include <rtthread.h>

#if defined(RT_USING_FINSH)
#include <finsh.h>
#endif

#if defined(RT_USING_DFS)
#include <dfs_fs.h>
#include <dfs_file.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "dhara.cmd"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define DHARA_TEST_CHUNK_BYTES      4096U
#define DHARA_TEST_SMALL_BYTES      337U
#define DHARA_TEST_MEDIUM_BYTES     12288U
#define DHARA_TEST_OVERWRITE_OFS    2300U
#define DHARA_TEST_OVERWRITE_LEN    3100U
#define DHARA_TEST_HW_LARGE_BYTES   131072U
#define DHARA_TEST_SIM_LARGE_BYTES  163840U
#define DHARA_TEST_TAIL_BLOCKS      128U

/* Types / Structures ---------------------------------------------------------*/
struct dhara_sim_mtd
{
    struct rt_mtd_nand_device mtd;
    rt_uint8_t *chip_mem;
    rt_uint8_t *bad_tbl;
    rt_uint32_t *erase_cnt;
    rt_size_t alloc_bytes;
    rt_uint32_t total_blocks;
    rt_uint32_t part_start;
    rt_uint32_t part_blocks;
    rt_uint32_t page_size;
    rt_uint32_t ppb;
    rt_uint32_t read_calls;
    rt_uint32_t ecc_correct_cnt;
    rt_uint32_t marked_bad_cnt;
    rt_uint32_t move_cnt;
    rt_uint32_t fail_once_block;
    rt_bool_t fail_once_armed;
};

/* Static Variables ----------------------------------------------------------*/
static const char *const s_known_blks[] =
{
    "blk_rawnd1",
    "blk_nand1",
    "blk_rawnd0",
    "blk_nand0",
    "dhara0"
};

/* Functions Implementation --------------------------------------------------*/
static rt_uint32_t test_crc32_update(rt_uint32_t crc, const rt_uint8_t *buf, rt_size_t len)
{
    rt_size_t i;
    rt_uint32_t bit;

    crc = ~crc;
    for (i = 0U; i < len; i++)
    {
        crc ^= buf[i];
        for (bit = 0U; bit < 8U; bit++)
        {
            crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
        }
    }
    return ~crc;
}

static void test_fill_prng(rt_uint8_t *buf, rt_size_t len, rt_uint32_t seed, rt_uint32_t offset)
{
    rt_size_t i;

    /*
     * Pure stateless byte-indexed hash of (seed, offset + i) so chunked
     * streaming writes and single-buffer reference checks match bit-for-bit.
     */
    for (i = 0U; i < len; i++)
    {
        rt_uint32_t h = seed ^ ((offset + (rt_uint32_t)i) * 0x9E3779B1UL);
        h ^= h >> 16;
        h *= 0x85EBCA6BUL;
        h ^= h >> 13;
        h *= 0xC2B2AE35UL;
        h ^= h >> 16;
        buf[i] = (rt_uint8_t)(h ^ (h >> 8));
    }
}

static void print_one_dhara_info(const char *blk_name)
{
    rt_device_t blk_dev = rt_device_find(blk_name);
    struct dhara_rt_device *ddev = nu_dhara_find_by_blk(blk_name);
    const char *mtd_name = nu_dhara_get_mtd_name(blk_name);
    struct rt_device_blk_geometry geom;

    if (blk_dev == RT_NULL)
    {
        rt_kprintf("  %-12s : not registered\n", blk_name);
        return;
    }

    if (rt_device_control(blk_dev, RT_DEVICE_CTRL_BLK_GETGEOME, &geom) != RT_EOK)
    {
        rt_kprintf("  %-12s : GETGEOME failed\n", blk_name);
        return;
    }

    rt_kprintf("\n[Dhara Block Device: %s]\n", blk_name);
    rt_kprintf("  Logical Geometry : %lu sectors x %u B (%lu KB, trim unit=%u B)\n",
               (unsigned long)geom.sector_count,
               geom.bytes_per_sector,
               (unsigned long)((geom.sector_count * geom.bytes_per_sector) >> 10),
               geom.block_size);

    if (ddev != RT_NULL)
    {
        rt_uint32_t mapped = dhara_rt_mapped_pages(blk_dev);
        rt_uint32_t cap_pages = (rt_uint32_t)dhara_map_capacity(&ddev->map);

        rt_kprintf("  Dhara NFTL State : mapped=%u / %u pages, gc_ratio=%u, bb_reserve=%d%%\n",
                   mapped,
                   cap_pages,
                   ddev->map.gc_ratio,
                   PKG_DHARA_BAD_BLOCK_ALLOWANCE_PERCENT);
    }

    if (mtd_name != RT_NULL)
    {
        struct rt_mtd_nand_device *mtd = RT_MTD_NAND_DEVICE(rt_device_find(mtd_name));
        if (mtd != RT_NULL)
        {
            rt_kprintf("  Backing MTD      : %s (blocks %u..%u [%u], page=%u+%u B, ppb=%u)\n",
                       mtd_name,
                       mtd->block_start,
                       mtd->block_end,
                       mtd->block_total,
                       mtd->page_size,
                       mtd->oob_size,
                       mtd->pages_per_block);
        }
    }

#if defined(RT_USING_DFS)
    {
        const char *mnt = dfs_filesystem_get_mounted_path(blk_dev);
        rt_kprintf("  Mounted Path     : %s\n", (mnt != RT_NULL) ? mnt : "(unmounted)");
    }
#endif
}

/* MSH Management Commands ---------------------------------------------------*/
static int dhara_info(int argc, char **argv)
{
    rt_size_t i;
    rt_bool_t any = RT_FALSE;

    if (argc >= 2)
    {
        print_one_dhara_info(argv[1]);
        return 0;
    }

    for (i = 0U; i < sizeof(s_known_blks) / sizeof(s_known_blks[0]); i++)
    {
        if (rt_device_find(s_known_blks[i]) != RT_NULL)
        {
            print_one_dhara_info(s_known_blks[i]);
            any = RT_TRUE;
        }
    }

    if (!any)
    {
        rt_kprintf("No active Dhara block devices found. Usage: nu_dhara_info [blk_name]\n");
    }
    return 0;
}
MSH_CMD_EXPORT_ALIAS(dhara_info, nu_dhara_info, show Dhara NFTL status and geometry: nu_dhara_info [blk_name]);

static int dhara_sync(int argc, char **argv)
{
    rt_device_t dev;
    rt_err_t ret;

    if (argc != 2)
    {
        rt_kprintf("Usage: nu_dhara_sync <blk_name>\n");
        return -RT_EINVAL;
    }

    dev = rt_device_find(argv[1]);
    if (dev == RT_NULL)
    {
        rt_kprintf("%s: not found\n", argv[1]);
        return -RT_ENOENT;
    }

    ret = dhara_rt_sync(dev);
    rt_kprintf("nu_dhara_sync %s: %s (%d)\n", argv[1], (ret == RT_EOK) ? "OK" : "FAIL", ret);
    return (int)ret;
}
MSH_CMD_EXPORT_ALIAS(dhara_sync, nu_dhara_sync, flush Dhara NFTL journal to NAND: nu_dhara_sync <blk_name>);

static int dhara_format(int argc, char **argv)
{
    rt_device_t dev;
    rt_err_t ret;

    if ((argc != 3) || (rt_strcmp(argv[2], "yes") != 0))
    {
        rt_kprintf("Usage: nu_dhara_format <blk_name> yes  (destroys all data on device)\n");
        return -RT_EINVAL;
    }

    dev = rt_device_find(argv[1]);
    if (dev == RT_NULL)
    {
        rt_kprintf("%s: not found\n", argv[1]);
        return -RT_ENOENT;
    }

#if defined(RT_USING_DFS)
    {
        const char *mnt = dfs_filesystem_get_mounted_path(dev);
        if (mnt != RT_NULL)
        {
            rt_kprintf("Unmounting %s from %s before format...\n", argv[1], mnt);
            if (dfs_unmount(mnt) != 0)
            {
                rt_kprintf("Failed to unmount %s; close open files first.\n", mnt);
                return -RT_EBUSY;
            }
        }
    }
#endif

    ret = dhara_rt_format(dev);
    rt_kprintf("nu_dhara_format %s: %s (%d)\n", argv[1], (ret == RT_EOK) ? "OK" : "FAIL", ret);
    return (int)ret;
}
MSH_CMD_EXPORT_ALIAS(dhara_format, nu_dhara_format, clear and sync Dhara block device: nu_dhara_format <blk_name> yes);

static int dhara_mtd_init(int argc, char **argv)
{
    rt_uint8_t gc_ratio = (rt_uint8_t)PKG_DHARA_GC_RATIO;
    rt_err_t ret;

    if ((argc < 3) || (argc > 4))
    {
        rt_kprintf("Usage: nu_dhara_mtd_init <blk_name> <mtd_name> [gc_ratio]\n");
        return -RT_EINVAL;
    }

    if (argc == 4)
    {
        int parsed = atoi(argv[3]);
        if ((parsed < 1) || (parsed > 255))
        {
            rt_kprintf("Invalid gc_ratio: %s (expected 1..255)\n", argv[3]);
            return -RT_EINVAL;
        }
        gc_ratio = (rt_uint8_t)parsed;
    }

    ret = nu_dhara_register_mtd(argv[1], argv[2], gc_ratio);
    if (ret == RT_EOK)
    {
        print_one_dhara_info(argv[1]);
    }
    else
    {
        rt_kprintf("nu_dhara_mtd_init %s -> %s failed (%d)\n", argv[1], argv[2], ret);
    }
    return (int)ret;
}
MSH_CMD_EXPORT_ALIAS(dhara_mtd_init, nu_dhara_mtd_init, attach Dhara NFTL onto MTD NAND: nu_dhara_mtd_init <blk> <mtd> [gc_ratio]);

static int dhara_mtd_deinit(int argc, char **argv)
{
    rt_device_t dev;
    rt_err_t ret;

    if (argc != 2)
    {
        rt_kprintf("Usage: nu_dhara_mtd_deinit <blk_name>\n");
        return -RT_EINVAL;
    }

    dev = rt_device_find(argv[1]);
#if defined(RT_USING_DFS)
    if (dev != RT_NULL)
    {
        const char *mnt = dfs_filesystem_get_mounted_path(dev);
        if (mnt != RT_NULL)
        {
            (void)dfs_unmount(mnt);
        }
    }
#endif

    ret = nu_dhara_unregister_blk(argv[1]);
    rt_kprintf("nu_dhara_mtd_deinit %s: %s (%d)\n", argv[1], (ret == RT_EOK) ? "OK" : "FAIL", ret);
    return (int)ret;
}
MSH_CMD_EXPORT_ALIAS(dhara_mtd_deinit, nu_dhara_mtd_deinit, sync and unregister Dhara device: nu_dhara_mtd_deinit <blk_name>);

/* Simulated MTD-NAND Driver (SPINAND + RAWNAND Contract Verification) -------*/
#if defined(RT_USING_DFS) && defined(RT_USING_DFS_ELMFAT)

static struct dhara_sim_mtd *sim_from_mtd(struct rt_mtd_nand_device *device)
{
    return (struct dhara_sim_mtd *)device->parent.user_data;
}

static rt_bool_t sim_page_in_part(const struct dhara_sim_mtd *sim, rt_off_t page)
{
    rt_uint32_t blk;

    if ((sim == RT_NULL) || (page < 0) || (sim->ppb == 0U))
    {
        return RT_FALSE;
    }
    blk = (rt_uint32_t)page / sim->ppb;
    return ((blk >= sim->mtd.block_start) && (blk <= sim->mtd.block_end)) ? RT_TRUE : RT_FALSE;
}

static rt_err_t sim_mtd_read_page(struct rt_mtd_nand_device *device,
                                  rt_off_t page,
                                  rt_uint8_t *data,
                                  rt_uint32_t data_len,
                                  rt_uint8_t *spare,
                                  rt_uint32_t spare_len)
{
    struct dhara_sim_mtd *sim = sim_from_mtd(device);

    if (!sim_page_in_part(sim, page) || (data == RT_NULL) ||
        (data_len != sim->page_size) || (spare != RT_NULL) || (spare_len != 0U))
    {
        return -RT_MTD_EIO;
    }

    rt_memcpy(data, sim->chip_mem + ((rt_size_t)page * sim->page_size), sim->page_size);
    sim->read_calls++;

    /* Periodically return signed -RT_MTD_EECC_CORRECT (SPINAND bitflip contract) */
    if ((sim->read_calls % 7U) == 0U)
    {
        sim->ecc_correct_cnt++;
        return -RT_MTD_EECC_CORRECT;
    }

    return RT_EOK;
}

static rt_err_t sim_mtd_write_page(struct rt_mtd_nand_device *device,
                                   rt_off_t page,
                                   const rt_uint8_t *data,
                                   rt_uint32_t data_len,
                                   const rt_uint8_t *spare,
                                   rt_uint32_t spare_len)
{
    struct dhara_sim_mtd *sim = sim_from_mtd(device);
    rt_uint32_t blk;
    rt_uint8_t *dst;
    rt_uint32_t i;

    if (!sim_page_in_part(sim, page) || (data == RT_NULL) ||
        (data_len != sim->page_size) || (spare != RT_NULL) || (spare_len != 0U))
    {
        return -RT_MTD_EIO;
    }

    blk = (rt_uint32_t)page / sim->ppb;
    if (sim->bad_tbl[blk] != 0U)
    {
        return -RT_MTD_EIO;
    }

    /* Inject one mid-block program failure to exercise live Dhara recovery */
    if (sim->fail_once_armed && (blk == sim->fail_once_block) &&
        (((rt_uint32_t)page % sim->ppb) == 3U))
    {
        sim->fail_once_armed = RT_FALSE;
        return -RT_MTD_EIO;
    }

    dst = sim->chip_mem + ((rt_size_t)page * sim->page_size);
    for (i = 0U; i < sim->page_size; i++)
    {
        if (dst[i] != 0xFFU)
        {
            LOG_E("sim_mtd: illegal reprogram without erase at page %ld!", (long)page);
            return -RT_MTD_EIO;
        }
    }

    rt_memcpy(dst, data, sim->page_size);
    return RT_EOK;
}

static rt_err_t sim_mtd_move_page(struct rt_mtd_nand_device *device,
                                  rt_off_t src_page,
                                  rt_off_t dst_page)
{
    struct dhara_sim_mtd *sim = sim_from_mtd(device);
    rt_uint8_t *tmp;
    rt_err_t ret;

    if ((sim == RT_NULL) || !sim_page_in_part(sim, src_page) || !sim_page_in_part(sim, dst_page))
    {
        return -RT_MTD_EIO;
    }

    tmp = (rt_uint8_t *)rt_malloc(sim->page_size);
    if (tmp == RT_NULL)
    {
        return -RT_MTD_ENOMEM;
    }

    ret = sim_mtd_read_page(device, src_page, tmp, sim->page_size, RT_NULL, 0U);
    if ((ret == RT_EOK) || (ret == -RT_MTD_EECC_CORRECT))
    {
        ret = sim_mtd_write_page(device, dst_page, tmp, sim->page_size, RT_NULL, 0U);
        if (ret == RT_EOK)
        {
            sim->move_cnt++;
        }
    }

    rt_free(tmp);
    return ret;
}

static rt_err_t sim_mtd_erase_block(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    struct dhara_sim_mtd *sim = sim_from_mtd(device);

    if ((sim == RT_NULL) || (block < sim->mtd.block_start) || (block > sim->mtd.block_end))
    {
        return -RT_MTD_EIO;
    }
    if (sim->bad_tbl[block] != 0U)
    {
        return -RT_MTD_EIO;
    }

    sim->erase_cnt[block]++;
    rt_memset(sim->chip_mem + ((rt_size_t)block * sim->ppb * sim->page_size),
              0xFF,
              (rt_size_t)sim->ppb * sim->page_size);
    return RT_EOK;
}

static rt_err_t sim_mtd_check_block(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    struct dhara_sim_mtd *sim = sim_from_mtd(device);

    if ((sim == RT_NULL) || (block < sim->mtd.block_start) || (block > sim->mtd.block_end))
    {
        return -RT_MTD_EIO;
    }
    return (sim->bad_tbl[block] != 0U) ? -RT_ERROR : RT_EOK;
}

static rt_err_t sim_mtd_mark_badblock(struct rt_mtd_nand_device *device, rt_uint32_t block)
{
    struct dhara_sim_mtd *sim = sim_from_mtd(device);

    if ((sim == RT_NULL) || (block < sim->mtd.block_start) || (block > sim->mtd.block_end))
    {
        return -RT_MTD_EIO;
    }
    sim->bad_tbl[block] = 1U;
    sim->marked_bad_cnt++;
    return RT_EOK;
}

static const struct rt_mtd_nand_driver_ops s_sim_mtd_ops =
{
    RT_NULL,
    sim_mtd_read_page,
    sim_mtd_write_page,
    sim_mtd_move_page,
    sim_mtd_erase_block,
    sim_mtd_check_block,
    sim_mtd_mark_badblock
};

static rt_err_t write_stream_file(const char *path,
                                  rt_size_t total_len,
                                  rt_uint32_t seed,
                                  rt_uint32_t *out_crc)
{
    rt_uint8_t *buf;
    int fd;
    rt_size_t written = 0U;
    rt_uint32_t crc = 0U;
    rt_err_t ret = RT_EOK;

    buf = (rt_uint8_t *)rt_malloc(DHARA_TEST_CHUNK_BYTES);
    if (buf == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
    {
        rt_free(buf);
        return -RT_EIO;
    }

    while (written < total_len)
    {
        rt_size_t chunk = total_len - written;
        int n;

        if (chunk > DHARA_TEST_CHUNK_BYTES)
        {
            chunk = DHARA_TEST_CHUNK_BYTES;
        }
        test_fill_prng(buf, chunk, seed, (rt_uint32_t)written);
        crc = test_crc32_update(crc, buf, chunk);

        n = write(fd, buf, chunk);
        if (n != (int)chunk)
        {
            ret = -RT_EIO;
            break;
        }
        written += chunk;
    }

    if ((ret == RT_EOK) && (fsync(fd) != 0))
    {
        ret = -RT_EIO;
    }
    close(fd);
    rt_free(buf);

    if ((ret == RT_EOK) && (out_crc != RT_NULL))
    {
        *out_crc = crc;
    }
    return ret;
}

static rt_err_t verify_stream_file(const char *path,
                                   rt_size_t expect_len,
                                   rt_uint32_t expect_crc)
{
    rt_uint8_t *buf;
    struct stat st;
    int fd;
    rt_size_t total = 0U;
    rt_uint32_t crc = 0U;
    rt_err_t ret = RT_EOK;

    if ((stat(path, &st) != 0) || ((rt_size_t)st.st_size != expect_len))
    {
        LOG_E("verify %s: size mismatch (got %ld, expected %lu)",
              path, (long)st.st_size, (unsigned long)expect_len);
        return -RT_EIO;
    }

    buf = (rt_uint8_t *)rt_malloc(DHARA_TEST_CHUNK_BYTES);
    if (buf == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    fd = open(path, O_RDONLY, 0);
    if (fd < 0)
    {
        rt_free(buf);
        return -RT_EIO;
    }

    while (total < expect_len)
    {
        int n = read(fd, buf, DHARA_TEST_CHUNK_BYTES);
        if (n <= 0)
        {
            ret = -RT_EIO;
            break;
        }
        crc = test_crc32_update(crc, buf, (rt_size_t)n);
        total += (rt_size_t)n;
    }

    close(fd);
    rt_free(buf);

    if ((ret != RT_EOK) || (total != expect_len) || (crc != expect_crc))
    {
        LOG_E("verify %s: CRC mismatch (got 0x%08X, expected 0x%08X)",
              path, crc, expect_crc);
        return -RT_EIO;
    }
    return RT_EOK;
}

static rt_err_t run_fatfs_workload_and_cold_resume(const char *blk_name,
                                                   const char *mtd_name,
                                                   const char *mnt_path,
                                                   rt_size_t large_bytes)
{
    char mtd_copy[RT_NAME_MAX];
    char dir_path[96];
    char p_small[128];
    char p_med[128];
    char p_large_tmp[128];
    char p_large[128];
    char p_ephem[128];
    struct statfs sfs;
    rt_uint8_t *med_expect = RT_NULL;
    rt_uint32_t crc_small = 0U;
    rt_uint32_t crc_med = 0U;
    rt_uint32_t crc_large = 0U;
    int fd;
    DIR *dp;
    struct dirent *de;
    rt_uint32_t found_mask = 0U;
    rt_err_t ret = -RT_ERROR;

    if ((blk_name == RT_NULL) || (mtd_name == RT_NULL) || (mnt_path == RT_NULL))
    {
        return -RT_EINVAL;
    }
    rt_strncpy(mtd_copy, mtd_name, sizeof(mtd_copy) - 1U);
    mtd_copy[sizeof(mtd_copy) - 1U] = '\0';

    rt_snprintf(dir_path, sizeof(dir_path), "%s%s_dhara_t",
                mnt_path, (rt_strcmp(mnt_path, "/") == 0) ? "" : "/");
    rt_snprintf(p_small, sizeof(p_small), "%s/small.bin", dir_path);
    rt_snprintf(p_med, sizeof(p_med), "%s/medium.bin", dir_path);
    rt_snprintf(p_large_tmp, sizeof(p_large_tmp), "%s/large_tmp.bin", dir_path);
    rt_snprintf(p_large, sizeof(p_large), "%s/large.bin", dir_path);
    rt_snprintf(p_ephem, sizeof(p_ephem), "%s/ephem.bin", dir_path);

    if ((statfs(mnt_path, &sfs) != 0) || (sfs.f_blocks == 0))
    {
        LOG_E("statfs(%s) failed", mnt_path);
        return -RT_EIO;
    }

    (void)unlink(p_small);
    (void)unlink(p_med);
    (void)unlink(p_large_tmp);
    (void)unlink(p_large);
    (void)unlink(p_ephem);
    (void)rmdir(dir_path);

    if (mkdir(dir_path, 0777) != 0)
    {
        LOG_E("mkdir(%s) failed", dir_path);
        return -RT_EIO;
    }

    /* 1. Small partial-sector (<512B) RMW file */
    ret = write_stream_file(p_small, DHARA_TEST_SMALL_BYTES, 0x13572468UL, &crc_small);
    if ((ret != RT_EOK) ||
        (verify_stream_file(p_small, DHARA_TEST_SMALL_BYTES, crc_small) != RT_EOK))
    {
        LOG_E("small RMW file check failed");
        ret = -RT_EIO;
        goto cleanup;
    }

    /* 2. Medium file + unaligned middle CoW overwrite */
    med_expect = (rt_uint8_t *)rt_malloc(DHARA_TEST_MEDIUM_BYTES);
    if (med_expect == RT_NULL)
    {
        ret = -RT_ENOMEM;
        goto cleanup;
    }
    test_fill_prng(med_expect, DHARA_TEST_MEDIUM_BYTES, 0x2468ACE0UL, 0U);
    ret = write_stream_file(p_med, DHARA_TEST_MEDIUM_BYTES, 0x2468ACE0UL, &crc_med);
    if (ret != RT_EOK)
    {
        goto cleanup;
    }

    test_fill_prng(med_expect + DHARA_TEST_OVERWRITE_OFS,
                   DHARA_TEST_OVERWRITE_LEN,
                   0xCAFEBABEUL,
                   DHARA_TEST_OVERWRITE_OFS);
    crc_med = test_crc32_update(0U, med_expect, DHARA_TEST_MEDIUM_BYTES);

    fd = open(p_med, O_RDWR, 0666);
    if (fd < 0)
    {
        ret = -RT_EIO;
        goto cleanup;
    }
    if ((lseek(fd, DHARA_TEST_OVERWRITE_OFS, SEEK_SET) != (off_t)DHARA_TEST_OVERWRITE_OFS) ||
        (write(fd, med_expect + DHARA_TEST_OVERWRITE_OFS, DHARA_TEST_OVERWRITE_LEN) !=
         (int)DHARA_TEST_OVERWRITE_LEN) ||
        (fsync(fd) != 0))
    {
        close(fd);
        ret = -RT_EIO;
        goto cleanup;
    }
    close(fd);
    rt_free(med_expect);
    med_expect = RT_NULL;

    if (verify_stream_file(p_med, DHARA_TEST_MEDIUM_BYTES, crc_med) != RT_EOK)
    {
        LOG_E("medium CoW overwrite verification failed");
        ret = -RT_EIO;
        goto cleanup;
    }

    /* 3. Ephemeral create+unlink + multi-block large file + rename */
    ret = write_stream_file(p_ephem, 16384U, 0xDEAD1234UL, RT_NULL);
    if ((ret != RT_EOK) || (unlink(p_ephem) != 0))
    {
        ret = -RT_EIO;
        goto cleanup;
    }

    ret = write_stream_file(p_large_tmp, large_bytes, 0x89ABCDEFUL, &crc_large);
    if ((ret != RT_EOK) || (rename(p_large_tmp, p_large) != 0))
    {
        LOG_E("large file write/rename failed");
        ret = -RT_EIO;
        goto cleanup;
    }

    dp = opendir(dir_path);
    if (dp == RT_NULL)
    {
        ret = -RT_EIO;
        goto cleanup;
    }
    while ((de = readdir(dp)) != RT_NULL)
    {
        if (rt_strcmp(de->d_name, "small.bin") == 0)
        {
            found_mask |= 0x01U;
        }
        else if (rt_strcmp(de->d_name, "medium.bin") == 0)
        {
            found_mask |= 0x02U;
        }
        else if (rt_strcmp(de->d_name, "large.bin") == 0)
        {
            found_mask |= 0x04U;
        }
        else if ((rt_strcmp(de->d_name, "ephem.bin") == 0) ||
                 (rt_strcmp(de->d_name, "large_tmp.bin") == 0))
        {
            found_mask |= 0x80U;
        }
    }
    closedir(dp);
    if (found_mask != 0x07U)
    {
        LOG_E("readdir entry mismatch: mask=0x%02X", found_mask);
        ret = -RT_EIO;
        goto cleanup;
    }

    /* 4. Cold Journal Resume: unmount -> unregister -> mount_fatfs (resume) */
    if (dfs_unmount(mnt_path) != 0)
    {
        LOG_E("dfs_unmount(%s) failed", mnt_path);
        return -RT_EIO;
    }
    ret = nu_dhara_unregister_blk(blk_name);
    if (ret != RT_EOK)
    {
        LOG_E("nu_dhara_unregister_blk(%s) failed (%d)", blk_name, ret);
        return ret;
    }
    ret = nu_dhara_mount_fatfs(mtd_copy, blk_name, mnt_path, RT_FALSE);
    if (ret != RT_EOK)
    {
        LOG_E("cold resume nu_dhara_mount_fatfs(%s -> %s) failed (%d)",
              blk_name, mnt_path, ret);
        return ret;
    }

    if ((verify_stream_file(p_small, DHARA_TEST_SMALL_BYTES, crc_small) != RT_EOK) ||
        (verify_stream_file(p_med, DHARA_TEST_MEDIUM_BYTES, crc_med) != RT_EOK) ||
        (verify_stream_file(p_large, large_bytes, crc_large) != RT_EOK))
    {
        LOG_E("post-cold-resume CRC verification failed");
        ret = -RT_EIO;
        goto cleanup;
    }

    ret = RT_EOK;

cleanup:
    if (med_expect != RT_NULL)
    {
        rt_free(med_expect);
    }
    (void)unlink(p_small);
    (void)unlink(p_med);
    (void)unlink(p_large_tmp);
    (void)unlink(p_large);
    (void)unlink(p_ephem);
    (void)rmdir(dir_path);
    return ret;
}

static rt_err_t find_temp_mountpoint(char *out_path,
                                     rt_size_t out_size,
                                     rt_bool_t *out_created_dir)
{
    static const char *const s_rom_dirs[] =
    {
        "/spinand", "/udisk", "/rawnand", "/sd0", "/sd1", "/spinor", "/nand", "/nfi", "/sf"
    };
    rt_size_t i;

    *out_created_dir = RT_FALSE;

    for (i = 0U; i < sizeof(s_rom_dirs) / sizeof(s_rom_dirs[0]); i++)
    {
        struct stat st;
        struct dfs_filesystem *fs;

        if ((stat(s_rom_dirs[i], &st) == 0) && S_ISDIR(st.st_mode))
        {
            fs = dfs_filesystem_lookup(s_rom_dirs[i]);
            if ((fs == RT_NULL) || (rt_strcmp(fs->path, s_rom_dirs[i]) != 0))
            {
                rt_strncpy(out_path, s_rom_dirs[i], out_size - 1U);
                out_path[out_size - 1U] = '\0';
                return RT_EOK;
            }
        }
    }

    for (i = 0U; i < sizeof(s_rom_dirs) / sizeof(s_rom_dirs[0]); i++)
    {
        struct dfs_filesystem *fs = dfs_filesystem_lookup(s_rom_dirs[i]);
        if ((fs != RT_NULL) && (rt_strcmp(fs->path, s_rom_dirs[i]) == 0))
        {
            rt_snprintf(out_path, out_size, "%s/_dhara_sim", s_rom_dirs[i]);
            (void)rmdir(out_path);
            if (mkdir(out_path, 0777) == 0)
            {
                *out_created_dir = RT_TRUE;
                return RT_EOK;
            }
        }
    }

    return -RT_ENOENT;
}

static rt_err_t run_virtual_mtd_selftest(void)
{
    struct dhara_sim_mtd *sim;
    rt_size_t total_heap = 0U;
    rt_size_t used_before = 0U;
    rt_size_t used_after = 0U;
    rt_size_t max_used = 0U;
    rt_size_t large_sz;
    char mnt_path[64];
    rt_bool_t created_dir = RT_FALSE;
    rt_bool_t mtd_registered = RT_FALSE;
    rt_bool_t blk_mounted = RT_FALSE;
    rt_uint32_t blk;
    rt_uint32_t round;
    rt_err_t ret = -RT_ERROR;

    rt_kprintf("\n=== [Stage 1] Virtual MTD-NAND (SPINAND/RAWNAND Contract + Bad-Block + FatFs) ===\n");

    ret = find_temp_mountpoint(mnt_path, sizeof(mnt_path), &created_dir);
    if (ret != RT_EOK)
    {
        rt_kprintf("[Stage 1] No available mountpoint directory found.\n");
        return ret;
    }

    rt_memory_info(&total_heap, &used_before, &max_used);

    sim = (struct dhara_sim_mtd *)rt_calloc(1U, sizeof(*sim));
    if (sim == RT_NULL)
    {
        ret = -RT_ENOMEM;
        goto out;
    }

    if (total_heap >= (2UL * 1024UL * 1024UL))
    {
        sim->page_size = 2048U;
        sim->ppb = 16U;
        sim->total_blocks = 32U;
        sim->part_start = 4U;
        sim->part_blocks = 28U;
        large_sz = DHARA_TEST_SIM_LARGE_BYTES;
    }
    else
    {
        sim->page_size = 2048U;
        sim->ppb = 8U;
        sim->total_blocks = 28U;
        sim->part_start = 4U;
        sim->part_blocks = 24U;
        large_sz = 32768U;
    }

    sim->alloc_bytes = (rt_size_t)sim->total_blocks * sim->ppb * sim->page_size;
    sim->chip_mem = (rt_uint8_t *)rt_malloc(sim->alloc_bytes);
    sim->bad_tbl = (rt_uint8_t *)rt_calloc(sim->total_blocks, 1U);
    sim->erase_cnt = (rt_uint32_t *)rt_calloc(sim->total_blocks, sizeof(rt_uint32_t));
    if ((sim->chip_mem == RT_NULL) || (sim->bad_tbl == RT_NULL) || (sim->erase_cnt == RT_NULL))
    {
        ret = -RT_ENOMEM;
        goto out;
    }
    rt_memset(sim->chip_mem, 0xFF, sim->alloc_bytes);

    /* Factory bad block inside partition + guard bad block outside partition */
    sim->bad_tbl[1] = 1U;
    sim->bad_tbl[sim->part_start + 2U] = 1U;
    sim->fail_once_block = sim->part_start + 1U;
    sim->fail_once_armed = RT_TRUE;

    sim->mtd.page_size = (rt_uint16_t)sim->page_size;
    sim->mtd.oob_size = 64U;
    sim->mtd.oob_free = 0U;
    sim->mtd.plane_num = 1U;
    sim->mtd.pages_per_block = sim->ppb;
    sim->mtd.block_start = sim->part_start;
    sim->mtd.block_end = sim->part_start + sim->part_blocks - 1U;
    sim->mtd.block_total = (rt_uint16_t)sim->part_blocks;
    sim->mtd.ops = &s_sim_mtd_ops;

    ret = rt_mtd_nand_register_device("simnd0", &sim->mtd);
    if (ret != RT_EOK)
    {
        goto out;
    }
    sim->mtd.parent.user_data = sim;
    mtd_registered = RT_TRUE;

    ret = nu_dhara_register_mtd("blk_sim0", "simnd0", (rt_uint8_t)PKG_DHARA_GC_RATIO);
    if (ret != RT_EOK)
    {
        goto out;
    }

    if (dfs_mkfs("elm", "blk_sim0") != 0)
    {
        LOG_E("dfs_mkfs(blk_sim0) failed");
        ret = -RT_EIO;
        goto out;
    }
    if (dfs_mount("blk_sim0", mnt_path, "elm", 0, RT_NULL) != 0)
    {
        LOG_E("dfs_mount(blk_sim0 -> %s) failed", mnt_path);
        ret = -RT_EIO;
        goto out;
    }
    blk_mounted = RT_TRUE;

    /* Run 3 rounds to force GC rollover, move_page, and block recycling */
    for (round = 0U; round < 3U; round++)
    {
        ret = run_fatfs_workload_and_cold_resume("blk_sim0", "simnd0", mnt_path, large_sz);
        if (ret != RT_EOK)
        {
            goto out;
        }
    }

    /* Verify blocks outside [part_start .. block_end] were untouched */
    for (blk = 0U; blk < sim->part_start; blk++)
    {
        if (sim->erase_cnt[blk] != 0U)
        {
            LOG_E("partition isolation violated at block %u!", blk);
            ret = -RT_EIO;
            goto out;
        }
    }

    if ((sim->ecc_correct_cnt == 0U) || (sim->marked_bad_cnt == 0U) || (sim->move_cnt == 0U))
    {
        LOG_E("expected ECC-correct (%u), bad-block (%u), and GC move (%u) events!",
              sim->ecc_correct_cnt, sim->marked_bad_cnt, sim->move_cnt);
        ret = -RT_EIO;
        goto out;
    }

    rt_kprintf("[Stage 1] ECC-corrected=%u, bad-relocated=%u, GC-moves=%u, mount=%s\n",
               sim->ecc_correct_cnt, sim->marked_bad_cnt, sim->move_cnt, mnt_path);
    ret = RT_EOK;

out:
    if (blk_mounted)
    {
        (void)dfs_unmount(mnt_path);
    }
    (void)nu_dhara_unregister_blk("blk_sim0");
    if (mtd_registered)
    {
        (void)rt_device_unregister(&sim->mtd.parent);
    }
    if (sim != RT_NULL)
    {
        rt_free(sim->chip_mem);
        rt_free(sim->bad_tbl);
        rt_free(sim->erase_cnt);
        rt_free(sim);
    }
    if (created_dir)
    {
        (void)rmdir(mnt_path);
    }

    rt_memory_info(&total_heap, &used_after, &max_used);
    rt_kprintf("[Stage 1] Heap used before=%lu B, after=%lu B -> %s\n",
               (unsigned long)used_before,
               (unsigned long)used_after,
               (ret == RT_EOK) ? "PASS" : "FAIL");
    return ret;
}

static rt_uint32_t count_root_entries(const char *mnt_path, rt_bool_t verbose)
{
    DIR *dp;
    struct dirent *de;
    rt_uint32_t count = 0U;

    dp = opendir(mnt_path);
    if (dp == RT_NULL)
    {
        return 0U;
    }

    while ((de = readdir(dp)) != RT_NULL)
    {
        if ((rt_strcmp(de->d_name, ".") == 0) ||
            (rt_strcmp(de->d_name, "..") == 0) ||
            (rt_strcmp(de->d_name, "_dhara_t") == 0))
        {
            continue;
        }
        if (verbose)
        {
            rt_kprintf("  [preserved] %s/%s\n", mnt_path, de->d_name);
        }
        count++;
    }

    closedir(dp);
    return count;
}

static rt_err_t run_physical_nand_test(const char *mtd_name,
                                       const char *blk_name,
                                       const char *mnt_path,
                                       rt_bool_t force_format)
{
    char mtd_copy[RT_NAME_MAX];
    char mnt_copy[64];
    rt_device_t blk_dev;
    const char *cur_mnt;
    rt_uint32_t entries_before;
    rt_uint32_t entries_after;
    rt_err_t ret;

    rt_strncpy(mtd_copy, mtd_name, sizeof(mtd_copy) - 1U);
    mtd_copy[sizeof(mtd_copy) - 1U] = '\0';
    rt_strncpy(mnt_copy, mnt_path, sizeof(mnt_copy) - 1U);
    mnt_copy[sizeof(mnt_copy) - 1U] = '\0';

    rt_kprintf("\n=== [Stage 2] Physical Hardware NAND FatFs Test (%s -> %s -> %s, format=%s) ===\n",
               mtd_copy, blk_name, mnt_copy, force_format ? "yes" : "preserve");

    ret = nu_dhara_register_mtd(blk_name, mtd_copy, (rt_uint8_t)PKG_DHARA_GC_RATIO);
    if (ret != RT_EOK)
    {
        rt_kprintf("[Stage 2] Failed to register %s on %s (%d)\n", blk_name, mtd_copy, ret);
        return ret;
    }

    blk_dev = rt_device_find(blk_name);
    if (blk_dev == RT_NULL)
    {
        return -RT_ENOENT;
    }

    cur_mnt = dfs_filesystem_get_mounted_path(blk_dev);
    if (cur_mnt != RT_NULL)
    {
        rt_strncpy(mnt_copy, cur_mnt, sizeof(mnt_copy) - 1U);
        mnt_copy[sizeof(mnt_copy) - 1U] = '\0';
        if (force_format)
        {
            if (dfs_unmount(mnt_copy) != 0)
            {
                return -RT_EBUSY;
            }
            cur_mnt = RT_NULL;
        }
    }

    if (cur_mnt == RT_NULL)
    {
        if (force_format)
        {
            (void)dhara_rt_format(blk_dev);
            if ((dfs_mkfs("elm", blk_name) != 0) ||
                (dfs_mount(blk_name, mnt_copy, "elm", 0, RT_NULL) != 0))
            {
                rt_kprintf("[Stage 2] forced mkfs/mount failed on %s (%s)\n", blk_name, mnt_copy);
                return -RT_EIO;
            }
        }
        else if (nu_dhara_mount_fatfs(mtd_copy, blk_name, mnt_copy, RT_FALSE) != RT_EOK)
        {
            rt_kprintf("[Stage 2] %s unformatted; running initial mkfs -t elm %s...\n",
                       blk_name, blk_name);
            if ((dfs_mkfs("elm", blk_name) != 0) ||
                (dfs_mount(blk_name, mnt_copy, "elm", 0, RT_NULL) != 0))
            {
                rt_kprintf("[Stage 2] mkfs/mount failed on %s (%s)\n", blk_name, mnt_copy);
                return -RT_EIO;
            }
        }
    }

    print_one_dhara_info(blk_name);
    entries_before = count_root_entries(mnt_copy, RT_TRUE);

    ret = run_fatfs_workload_and_cold_resume(blk_name,
                                             mtd_copy,
                                             mnt_copy,
                                             DHARA_TEST_HW_LARGE_BYTES);
    if (ret == RT_EOK)
    {
        entries_after = count_root_entries(mnt_copy, RT_FALSE);
        if (entries_after != entries_before)
        {
            LOG_E("pre-existing root entry count changed (%u -> %u)!",
                  entries_before, entries_after);
            ret = -RT_EIO;
        }
    }

    rt_kprintf("[Stage 2] Physical %s (%s, preserved_entries=%u) cold-resume + CRC32 -> %s\n",
               blk_name, mnt_copy, entries_before, (ret == RT_EOK) ? "PASS" : "FAIL");
    return ret;
}

static rt_err_t run_physical_tail_mkfs_test(const char *mtd_name)
{
    struct rt_mtd_nand_device *mtd;
    struct dhara_rt_device *main_dev;
    rt_uint32_t range_start;
    rt_uint32_t rel_range_start;
    char mnt_path[64];
    char p_small[96];
    char p_data[96];
    rt_uint32_t crc_small = 0U;
    rt_uint32_t crc_data = 0U;
    rt_bool_t created_dir = RT_FALSE;
    rt_bool_t mounted = RT_FALSE;
    rt_err_t ret;

    mtd = RT_MTD_NAND_DEVICE(rt_device_find(mtd_name));
    if ((mtd == RT_NULL) || (mtd->block_end <= mtd->block_start) ||
        ((mtd->block_end - mtd->block_start + 1U) < 512U))
    {
        return RT_EOK;
    }

    if ((mtd->block_start <= 8000U) && (mtd->block_end >= (8000U + DHARA_TEST_TAIL_BLOCKS - 1U)))
    {
        range_start = 8000U;
    }
    else
    {
        range_start = mtd->block_end - DHARA_TEST_TAIL_BLOCKS + 1U;
    }
    rel_range_start = range_start - mtd->block_start;

    /* Guard against overlapping an already-wrapped main volume journal */
    main_dev = nu_dhara_find_by_blk("blk_rawnd1");
    if (main_dev != RT_NULL)
    {
        rt_uint32_t head_blk = main_dev->map.journal.head >> main_dev->nand->log2_ppb;
        if ((main_dev->map.journal.epoch != 0U) || ((head_blk + 64U) >= rel_range_start))
        {
            rt_kprintf("\n=== [Stage 3] Skipping tail mkfs test (main journal near block %u) ===\n",
                       mtd->block_start + head_blk);
            return RT_EOK;
        }
    }

    ret = find_temp_mountpoint(mnt_path, sizeof(mnt_path), &created_dir);
    if (ret != RT_EOK)
    {
        return ret;
    }

    rt_kprintf("\n=== [Stage 3] Physical NAND Sub-Range mkfs + Cold Resume (%s [%u..%u] -> blk_nfitst -> %s) ===\n",
               mtd_name, range_start, range_start + DHARA_TEST_TAIL_BLOCKS - 1U, mnt_path);

    ret = nu_dhara_register_mtd_range("blk_nfitst",
                                      mtd_name,
                                      range_start,
                                      DHARA_TEST_TAIL_BLOCKS,
                                      (rt_uint8_t)PKG_DHARA_GC_RATIO);
    if (ret != RT_EOK)
    {
        goto out;
    }

    ret = dhara_rt_format(rt_device_find("blk_nfitst"));
    if (ret != RT_EOK)
    {
        goto out;
    }

    if ((dfs_mkfs("elm", "blk_nfitst") != 0) ||
        (dfs_mount("blk_nfitst", mnt_path, "elm", 0, RT_NULL) != 0))
    {
        LOG_E("[Stage 3] dfs_mkfs/dfs_mount failed on blk_nfitst");
        ret = -RT_EIO;
        goto out;
    }
    mounted = RT_TRUE;

    rt_snprintf(p_small, sizeof(p_small), "%s/rmw.bin", mnt_path);
    rt_snprintf(p_data, sizeof(p_data), "%s/mkfs32k.bin", mnt_path);

    ret = write_stream_file(p_small, DHARA_TEST_SMALL_BYTES, 0x55AA1234UL, &crc_small);
    if (ret != RT_EOK)
    {
        goto out;
    }
    ret = write_stream_file(p_data, 32768U, 0xA55A9876UL, &crc_data);
    if (ret != RT_EOK)
    {
        goto out;
    }

    /* Unmount + unregister + cold-resume range + remount + verify */
    if (dfs_unmount(mnt_path) != 0)
    {
        ret = -RT_EIO;
        goto out;
    }
    mounted = RT_FALSE;

    ret = nu_dhara_unregister_blk("blk_nfitst");
    if (ret != RT_EOK)
    {
        goto out;
    }
    ret = nu_dhara_register_mtd_range("blk_nfitst",
                                      mtd_name,
                                      range_start,
                                      DHARA_TEST_TAIL_BLOCKS,
                                      (rt_uint8_t)PKG_DHARA_GC_RATIO);
    if (ret != RT_EOK)
    {
        goto out;
    }
    if (dfs_mount("blk_nfitst", mnt_path, "elm", 0, RT_NULL) != 0)
    {
        ret = -RT_EIO;
        goto out;
    }
    mounted = RT_TRUE;

    if ((verify_stream_file(p_small, DHARA_TEST_SMALL_BYTES, crc_small) != RT_EOK) ||
        (verify_stream_file(p_data, 32768U, crc_data) != RT_EOK))
    {
        ret = -RT_EIO;
        goto out;
    }

    (void)unlink(p_small);
    (void)unlink(p_data);
    ret = RT_EOK;

out:
    if (mounted)
    {
        (void)dfs_unmount(mnt_path);
    }
    (void)nu_dhara_unregister_blk("blk_nfitst");
    if (created_dir)
    {
        (void)rmdir(mnt_path);
    }
    rt_kprintf("[Stage 3] Physical tail-range mkfs + cold-resume -> %s\n",
               (ret == RT_EOK) ? "PASS" : "FAIL");
    return ret;
}

static int dhara_fatfs_test(int argc, char **argv)
{
    rt_err_t ret;
    rt_uint32_t hw_tested = 0U;
    rt_bool_t force_format = RT_FALSE;
    const char *target_blk = RT_NULL;
    const char *target_mnt = RT_NULL;
    int i;

    for (i = 1; i < argc; i++)
    {
        if (rt_strcmp(argv[i], "--format") == 0)
        {
            force_format = RT_TRUE;
        }
        else if (target_blk == RT_NULL)
        {
            target_blk = argv[i];
        }
        else if (target_mnt == RT_NULL)
        {
            target_mnt = argv[i];
        }
    }

    /* Explicit 'sim' mode runs Stage 1 only */
    if ((target_blk != RT_NULL) && (rt_strcmp(target_blk, "sim") == 0))
    {
        ret = run_virtual_mtd_selftest();
        rt_kprintf("\n[%s] (mode=sim)\n", (ret == RT_EOK) ? "DHARA FATFS PASS" : "DHARA FATFS FAIL");
        return (int)ret;
    }

    ret = run_virtual_mtd_selftest();
    if (ret != RT_EOK)
    {
        rt_kprintf("\n[DHARA FATFS FAIL] Stage 1 failed (%d)\n", ret);
        return (int)ret;
    }

    if (target_blk != RT_NULL)
    {
        const char *mtd_name = nu_dhara_get_mtd_name(target_blk);
        struct stat mnt_st;
        const char *default_mnt = (dfs_file_stat("/rawnand", &mnt_st) == 0) ? "/rawnand" : "/nfi";
        const char *mnt_path = (target_mnt != RT_NULL) ? target_mnt : default_mnt;

        if (mtd_name == RT_NULL)
        {
            rt_kprintf("Block device '%s' is not registered via nu_dhara.\n", target_blk);
            return -RT_ENOENT;
        }
        ret = run_physical_nand_test(mtd_name, target_blk, mnt_path, force_format);
        rt_kprintf("\n[%s]\n", (ret == RT_EOK) ? "DHARA FATFS PASS" : "DHARA FATFS FAIL");
        return (int)ret;
    }

    if (rt_device_find("nand1") != RT_NULL)
    {
        struct stat mnt_st;
        const char *spinand_mnt = (dfs_file_stat("/spinand", &mnt_st) == 0) ? "/spinand" : "/nand";

        ret = run_physical_nand_test("nand1", "blk_nand1", spinand_mnt, force_format);
        if (ret != RT_EOK)
        {
            rt_kprintf("\n[DHARA FATFS FAIL] nand1 failed (%d)\n", ret);
            return (int)ret;
        }
        hw_tested++;
    }

    if (rt_device_find("rawnd1") != RT_NULL)
    {
        struct stat mnt_st;
        const char *rawnand_mnt = (dfs_file_stat("/rawnand", &mnt_st) == 0) ? "/rawnand" : "/nfi";

        ret = run_physical_nand_test("rawnd1", "blk_rawnd1", rawnand_mnt, force_format);
        if (ret != RT_EOK)
        {
            rt_kprintf("\n[DHARA FATFS FAIL] rawnd1 failed (%d)\n", ret);
            return (int)ret;
        }
        hw_tested++;

        ret = run_physical_tail_mkfs_test("rawnd1");
        if (ret != RT_EOK)
        {
            rt_kprintf("\n[DHARA FATFS FAIL] rawnd1 tail mkfs failed (%d)\n", ret);
            return (int)ret;
        }
    }

    rt_kprintf("\n[DHARA FATFS PASS] (sim=PASS, physical_volumes_tested=%u)\n", hw_tested);
    return 0;
}
MSH_CMD_EXPORT_ALIAS(dhara_fatfs_test, nu_dhara_fatfs_test, run Dhara NFTL + FatFs test: nu_dhara_fatfs_test [sim|blk] [mnt]);

#endif /* defined(RT_USING_DFS) && defined(RT_USING_DFS_ELMFAT) */

#endif /* (defined(NU_PKG_USING_DHARA) || defined(PKG_USING_DHARA)) && defined(PKG_DHARA_USING_SAMPLE) */

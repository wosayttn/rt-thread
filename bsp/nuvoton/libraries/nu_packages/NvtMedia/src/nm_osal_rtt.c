/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(NU_PKG_USING_NVTMEDIA)

#include "drv_common.h"
#include "nm_osal_rtt.h"
#include "nm_player_app.h"

#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>
#include <string.h>

#if defined(RT_USING_DFS) && defined(DFS_USING_POSIX)
#include <dfs_file.h>
#include <unistd.h>
#endif

#undef LOG_TAG
#define LOG_TAG                 "nm.osal"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#include "NVTMedia_Log.h"

#define NM_RTT_THREAD_SLICE     10U
#define NM_RTT_PRIO_HIGH        12U
#define NM_RTT_PRIO_NORMAL      15U
#define NM_RTT_PRIO_LOW         20U

struct nm_rtt_thread
{
    void    (*entry)(void *arg);
    void     *arg;
    rt_sem_t  done_sem;
};

static rt_bool_t s_osal_inited = RT_FALSE;

/* -------------------------------------------------------------------------- */
/* Memory                                                                     */
/* -------------------------------------------------------------------------- */

static void *nm_rtt_malloc_align(size_t size, size_t align)
{
    rt_size_t eff_align = (align >= RT_ALIGN_SIZE) ? (rt_size_t)align : (rt_size_t)RT_ALIGN_SIZE;
    rt_size_t eff_size  = RT_ALIGN((size > 0U) ? (rt_size_t)size : 1U, eff_align);

    return rt_malloc_align(eff_size, eff_align);
}

static void nm_rtt_free_align(void *ptr)
{
    if (ptr != RT_NULL)
    {
        rt_free_align(ptr);
    }
}

/* -------------------------------------------------------------------------- */
/* Threading (Completion-Semaphore Joinable Wrapper)                          */
/* -------------------------------------------------------------------------- */

static rt_uint8_t nm_rtt_map_prio(uint32_t priority)
{
    rt_uint8_t prio = NM_RTT_PRIO_NORMAL;

    if (priority == NM_THREAD_PRIO_HIGH)
    {
        prio = NM_RTT_PRIO_HIGH;
    }
    else if (priority == NM_THREAD_PRIO_LOW)
    {
        prio = NM_RTT_PRIO_LOW;
    }

    if (prio >= RT_THREAD_PRIORITY_MAX)
    {
        prio = (rt_uint8_t)(RT_THREAD_PRIORITY_MAX - 2U);
    }

    return prio;
}

static void nm_rtt_thread_trampoline(void *param)
{
    struct nm_rtt_thread *th = (struct nm_rtt_thread *)param;
    void (*entry)(void *)    = th->entry;
    void *arg                = th->arg;
    rt_sem_t done_sem        = th->done_sem;

    entry(arg);
    (void)rt_sem_release(done_sem);
}

static void *nm_rtt_thread_create(const char *name,
                                  void (*entry)(void *arg),
                                  void *arg,
                                  uint32_t stack_size,
                                  uint32_t priority)
{
    struct nm_rtt_thread *th;
    rt_thread_t tid;
    rt_uint32_t eff_stack = (stack_size >= 4096U) ? stack_size : 4096U;

    if (entry == RT_NULL)
    {
        return RT_NULL;
    }

    th = (struct nm_rtt_thread *)rt_malloc(sizeof(*th));
    if (th == RT_NULL)
    {
        return RT_NULL;
    }

    th->entry    = entry;
    th->arg      = arg;
    th->done_sem = rt_sem_create("nm_join", 0, RT_IPC_FLAG_PRIO);
    if (th->done_sem == RT_NULL)
    {
        rt_free(th);
        return RT_NULL;
    }

    tid = rt_thread_create((name != RT_NULL) ? name : "nm_wrk",
                           nm_rtt_thread_trampoline,
                           th,
                           eff_stack,
                           nm_rtt_map_prio(priority),
                           NM_RTT_THREAD_SLICE);
    if (tid == RT_NULL)
    {
        (void)rt_sem_delete(th->done_sem);
        rt_free(th);
        return RT_NULL;
    }

    (void)rt_thread_startup(tid);
    return th;
}

static int nm_rtt_thread_join(void *thread)
{
    struct nm_rtt_thread *th = (struct nm_rtt_thread *)thread;

    if (th == RT_NULL)
    {
        return -1;
    }

    (void)rt_sem_take(th->done_sem, RT_WAITING_FOREVER);
    rt_thread_mdelay(2);
    (void)rt_sem_delete(th->done_sem);
    rt_free(th);
    return 0;
}

static void nm_rtt_sleep_ms(uint32_t ms)
{
    rt_thread_mdelay((rt_int32_t)ms);
}

/* -------------------------------------------------------------------------- */
/* Mutex & Semaphore                                                          */
/* -------------------------------------------------------------------------- */

static rt_int32_t nm_rtt_ms_to_ticks(uint32_t timeout_ms)
{
    rt_int32_t ticks;

    if (timeout_ms == NM_WAIT_FOREVER)
    {
        return RT_WAITING_FOREVER;
    }

    ticks = (rt_int32_t)rt_tick_from_millisecond((rt_int32_t)timeout_ms);
    if ((ticks <= 0) && (timeout_ms > 0U))
    {
        ticks = 1;
    }

    return ticks;
}

static void *nm_rtt_mutex_create(void)
{
    return (void *)rt_mutex_create("nm_mtx", RT_IPC_FLAG_PRIO);
}

static void nm_rtt_mutex_destroy(void *mutex)
{
    if (mutex != RT_NULL)
    {
        (void)rt_mutex_delete((rt_mutex_t)mutex);
    }
}

static int nm_rtt_mutex_lock(void *mutex, uint32_t timeout_ms)
{
    if (mutex == RT_NULL)
    {
        return -1;
    }

    return (rt_mutex_take((rt_mutex_t)mutex, nm_rtt_ms_to_ticks(timeout_ms)) == RT_EOK) ? 0 : -1;
}

static void nm_rtt_mutex_unlock(void *mutex)
{
    if (mutex != RT_NULL)
    {
        (void)rt_mutex_release((rt_mutex_t)mutex);
    }
}

static void *nm_rtt_sem_create(uint32_t init_count)
{
    return (void *)rt_sem_create("nm_sem", (rt_uint32_t)init_count, RT_IPC_FLAG_PRIO);
}

static void nm_rtt_sem_destroy(void *sem)
{
    if (sem != RT_NULL)
    {
        (void)rt_sem_delete((rt_sem_t)sem);
    }
}

static int nm_rtt_sem_wait(void *sem, uint32_t timeout_ms)
{
    if (sem == RT_NULL)
    {
        return -1;
    }

    return (rt_sem_take((rt_sem_t)sem, nm_rtt_ms_to_ticks(timeout_ms)) == RT_EOK) ? 0 : -1;
}

static void nm_rtt_sem_post(void *sem)
{
    if (sem != RT_NULL)
    {
        (void)rt_sem_release((rt_sem_t)sem);
    }
}

/* -------------------------------------------------------------------------- */
/* Time & Logging                                                             */
/* -------------------------------------------------------------------------- */

static uint64_t nm_rtt_get_tick_ms(void)
{
    return ((uint64_t)rt_tick_get() * 1000ULL) / (uint64_t)RT_TICK_PER_SECOND;
}

static void nm_rtt_log(int level, const char *msg)
{
    char clean_msg[256];
    rt_size_t len;

    if (msg == RT_NULL)
    {
        return;
    }

    rt_strncpy(clean_msg, msg, sizeof(clean_msg) - 1U);
    clean_msg[sizeof(clean_msg) - 1U] = '\0';
    len = rt_strlen(clean_msg);
    while ((len > 0U) && ((clean_msg[len - 1U] == '\n') || (clean_msg[len - 1U] == '\r')))
    {
        clean_msg[len - 1U] = '\0';
        len--;
    }

    if (level <= DEF_NM_MSG_ERROR)
    {
        LOG_E("%s", clean_msg);
    }
    else if (level == DEF_NM_MSG_WARNING)
    {
        LOG_W("%s", clean_msg);
    }
    else if (level == DEF_NM_MSG_INFO)
    {
        LOG_I("%s", clean_msg);
    }
    else
    {
        LOG_D("%s", clean_msg);
    }
}

/* -------------------------------------------------------------------------- */
/* Unified Cache Coherence (Principle VIII) & DMA Address Translation         */
/* -------------------------------------------------------------------------- */

static void nm_rtt_dcache_clean(void *addr, size_t size)
{
#if defined(RT_USING_CACHE)
    if ((addr != RT_NULL) && (size > 0U))
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, addr, (int)size);
    }
#else
    RT_UNUSED(addr);
    RT_UNUSED(size);
#endif
}

static void nm_rtt_dcache_invalidate(void *addr, size_t size)
{
#if defined(RT_USING_CACHE)
    if ((addr != RT_NULL) && (size > 0U))
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, addr, (int)size);
    }
#else
    RT_UNUSED(addr);
    RT_UNUSED(size);
#endif
}

static void nm_rtt_dcache_clean_invalidate(void *addr, size_t size)
{
#if defined(RT_USING_CACHE)
    if ((addr != RT_NULL) && (size > 0U))
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, addr, (int)size);
    }
#else
    RT_UNUSED(addr);
    RT_UNUSED(size);
#endif
}

static uintptr_t nm_rtt_va_to_pa(const void *vaddr)
{
    return (uintptr_t)VA2PA(vaddr);
}

static void *nm_rtt_pa_to_va(uintptr_t paddr)
{
    return (void *)PA2VA(paddr);
}

/* -------------------------------------------------------------------------- */
/* DFS File & Directory I/O                                                   */
/* -------------------------------------------------------------------------- */

#if defined(RT_USING_DFS) && defined(DFS_USING_POSIX)

static int nm_rtt_map_open_flags(uint32_t flags)
{
    int oflags;
    uint32_t acc = flags & NM_O_ACCMODE;

    if (acc == NM_O_RDONLY)
    {
        oflags = O_RDONLY;
    }
    else if (acc == NM_O_WRONLY)
    {
        oflags = O_WRONLY;
    }
    else
    {
        oflags = O_RDWR;
    }

    if ((flags & NM_O_CREAT) != 0U)
    {
        oflags |= O_CREAT;
    }
    if ((flags & NM_O_TRUNC) != 0U)
    {
        oflags |= O_TRUNC;
    }

    return oflags;
}

static int nm_rtt_file_open(const char *path, uint32_t flags)
{
    if (path == RT_NULL)
    {
        return -1;
    }

    return open(path, nm_rtt_map_open_flags(flags));
}

static int nm_rtt_file_close(int fd)
{
    return (fd >= 0) ? close(fd) : -1;
}

static int64_t nm_rtt_file_read(int fd, void *buf, size_t count)
{
    if ((fd < 0) || (buf == RT_NULL))
    {
        return -1;
    }

    return (int64_t)read(fd, buf, count);
}

static int64_t nm_rtt_file_write(int fd, const void *buf, size_t count)
{
    if ((fd < 0) || (buf == RT_NULL))
    {
        return -1;
    }

    return (int64_t)write(fd, buf, count);
}

static int64_t nm_rtt_file_seek(int fd, int64_t offset, int whence)
{
    int sys_whence;

    if (fd < 0)
    {
        return -1;
    }

    if (whence == NM_SEEK_SET)
    {
        sys_whence = SEEK_SET;
    }
    else if (whence == NM_SEEK_CUR)
    {
        sys_whence = SEEK_CUR;
    }
    else if (whence == NM_SEEK_END)
    {
        sys_whence = SEEK_END;
    }
    else
    {
        return -1;
    }

    return (int64_t)lseek(fd, (off_t)offset, sys_whence);
}

static int64_t nm_rtt_file_size(int fd)
{
    struct stat st;
    off_t cur;
    off_t end;

    if (fd < 0)
    {
        return -1;
    }

    if (fstat(fd, &st) == 0)
    {
        return (int64_t)st.st_size;
    }

    cur = lseek(fd, 0, SEEK_CUR);
    if (cur < 0)
    {
        return -1;
    }
    end = lseek(fd, 0, SEEK_END);
    (void)lseek(fd, cur, SEEK_SET);
    return (int64_t)end;
}

static int nm_rtt_file_stat(const char *path, uint64_t *size_out, bool *is_dir_out)
{
    struct stat st;

    if (path == RT_NULL)
    {
        return -1;
    }

    if (stat(path, &st) != 0)
    {
        return -1;
    }

    if (size_out != RT_NULL)
    {
        *size_out = (uint64_t)st.st_size;
    }
    if (is_dir_out != RT_NULL)
    {
        *is_dir_out = S_ISDIR(st.st_mode) ? true : false;
    }

    return 0;
}

static void *nm_rtt_dir_open(const char *path)
{
    return (path != RT_NULL) ? (void *)opendir(path) : RT_NULL;
}

static int nm_rtt_dir_read(void *dir, char *name_buf, size_t buf_len)
{
    struct dirent *ent;

    if ((dir == RT_NULL) || (name_buf == RT_NULL) || (buf_len == 0U))
    {
        return -1;
    }

    ent = readdir((DIR *)dir);
    if (ent == RT_NULL)
    {
        return -1;
    }

    rt_strncpy(name_buf, ent->d_name, buf_len - 1U);
    name_buf[buf_len - 1U] = '\0';
    return 0;
}

static int nm_rtt_dir_close(void *dir)
{
    return (dir != RT_NULL) ? closedir((DIR *)dir) : -1;
}

#else /* !RT_USING_DFS */

static int nm_rtt_file_open(const char *path, uint32_t flags)
{
    RT_UNUSED(path);
    RT_UNUSED(flags);
    return -1;
}

static int nm_rtt_file_close(int fd)
{
    RT_UNUSED(fd);
    return -1;
}

static int64_t nm_rtt_file_read(int fd, void *buf, size_t count)
{
    RT_UNUSED(fd);
    RT_UNUSED(buf);
    RT_UNUSED(count);
    return -1;
}

static int64_t nm_rtt_file_write(int fd, const void *buf, size_t count)
{
    RT_UNUSED(fd);
    RT_UNUSED(buf);
    RT_UNUSED(count);
    return -1;
}

static int64_t nm_rtt_file_seek(int fd, int64_t offset, int whence)
{
    RT_UNUSED(fd);
    RT_UNUSED(offset);
    RT_UNUSED(whence);
    return -1;
}

static int64_t nm_rtt_file_size(int fd)
{
    RT_UNUSED(fd);
    return -1;
}

static int nm_rtt_file_stat(const char *path, uint64_t *size_out, bool *is_dir_out)
{
    RT_UNUSED(path);
    RT_UNUSED(size_out);
    RT_UNUSED(is_dir_out);
    return -1;
}

static void *nm_rtt_dir_open(const char *path)
{
    RT_UNUSED(path);
    return RT_NULL;
}

static int nm_rtt_dir_read(void *dir, char *name_buf, size_t buf_len)
{
    RT_UNUSED(dir);
    RT_UNUSED(name_buf);
    RT_UNUSED(buf_len);
    return -1;
}

static int nm_rtt_dir_close(void *dir)
{
    RT_UNUSED(dir);
    return -1;
}

#endif /* RT_USING_DFS && DFS_USING_POSIX */

static const struct nm_osal_ops s_rtt_osal_ops =
{
    .malloc_align            = nm_rtt_malloc_align,
    .free_align              = nm_rtt_free_align,
    .thread_create           = nm_rtt_thread_create,
    .thread_join             = nm_rtt_thread_join,
    .sleep_ms                = nm_rtt_sleep_ms,
    .mutex_create            = nm_rtt_mutex_create,
    .mutex_destroy           = nm_rtt_mutex_destroy,
    .mutex_lock              = nm_rtt_mutex_lock,
    .mutex_unlock            = nm_rtt_mutex_unlock,
    .sem_create              = nm_rtt_sem_create,
    .sem_destroy             = nm_rtt_sem_destroy,
    .sem_wait                = nm_rtt_sem_wait,
    .sem_post                = nm_rtt_sem_post,
    .get_tick_ms             = nm_rtt_get_tick_ms,
    .log                     = nm_rtt_log,
    .dcache_clean            = nm_rtt_dcache_clean,
    .dcache_invalidate       = nm_rtt_dcache_invalidate,
    .dcache_clean_invalidate = nm_rtt_dcache_clean_invalidate,
    .va_to_pa                = nm_rtt_va_to_pa,
    .pa_to_va                = nm_rtt_pa_to_va,
    .file_open               = nm_rtt_file_open,
    .file_close              = nm_rtt_file_close,
    .file_read               = nm_rtt_file_read,
    .file_write              = nm_rtt_file_write,
    .file_seek               = nm_rtt_file_seek,
    .file_size               = nm_rtt_file_size,
    .file_stat               = nm_rtt_file_stat,
    .dir_open                = nm_rtt_dir_open,
    .dir_read                = nm_rtt_dir_read,
    .dir_close               = nm_rtt_dir_close,
};

const struct nm_osal_ops *nm_osal_rtt_get_ops(void)
{
    return &s_rtt_osal_ops;
}

rt_err_t nm_osal_rtt_init(void)
{
    if (!s_osal_inited)
    {
        if (NM_RegisterOSAL(&s_rtt_osal_ops) != 0)
        {
            return -RT_ERROR;
        }
        if (nm_player_app_init() != 0)
        {
            return -RT_ERROR;
        }
        s_osal_inited = RT_TRUE;
    }

    return RT_EOK;
}

static int nm_osal_rtt_auto_init(void)
{
    rt_device_t dev;

    dev = rt_device_find("sound0");
    if ((dev != RT_NULL) && ((dev->flag & RT_DEVICE_FLAG_ACTIVATED) == 0U))
    {
        (void)rt_device_init(dev);
    }

    dev = rt_device_find("lcd");
    if ((dev != RT_NULL) && ((dev->flag & RT_DEVICE_FLAG_ACTIVATED) == 0U))
    {
        (void)rt_device_init(dev);
    }

    return (int)nm_osal_rtt_init();
}
INIT_ENV_EXPORT(nm_osal_rtt_auto_init);

#endif /* defined(NU_PKG_USING_NVTMEDIA) */

/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NVTMEDIA_OSAL_H__
#define __NVTMEDIA_OSAL_H__

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Cache line & alignment helpers (64-byte for Cortex-A35 / ARMv8-A) */
#define NM_CACHE_LINE_SIZE      64U
#define NM_ALIGN(n, a)          (((size_t)(n) + ((size_t)(a) - 1U)) & ~((size_t)(a) - 1U))

/* Timeout & abstract thread priority levels */
#define NM_WAIT_FOREVER         0xFFFFFFFFU

#define NM_THREAD_PRIO_LOW      1U
#define NM_THREAD_PRIO_NORMAL   2U
#define NM_THREAD_PRIO_HIGH     3U

/* OS-neutral file open flags & seek whence */
#define NM_O_RDONLY             0x0001U
#define NM_O_WRONLY             0x0002U
#define NM_O_RDWR               0x0003U
#define NM_O_ACCMODE            0x0003U
#define NM_O_CREAT              0x0100U
#define NM_O_TRUNC              0x0200U

#define NM_SEEK_SET             0
#define NM_SEEK_CUR             1
#define NM_SEEK_END             2

/**
 * @brief Runtime OS, Cache, DMA Address Translation & File I/O Abstraction
 */
struct nm_osal_ops
{
    /* Memory */
    void *(*malloc_align)(size_t size, size_t align);
    void (*free_align)(void *ptr);

    /* Threading */
    void *(*thread_create)(const char *name,
                           void (*entry)(void *arg),
                           void *arg,
                           uint32_t stack_size,
                           uint32_t priority);
    int (*thread_join)(void *thread);
    void (*sleep_ms)(uint32_t ms);

    /* Mutex & Semaphore */
    void *(*mutex_create)(void);
    void (*mutex_destroy)(void *mutex);
    int (*mutex_lock)(void *mutex, uint32_t timeout_ms);
    void (*mutex_unlock)(void *mutex);

    void *(*sem_create)(uint32_t init_count);
    void (*sem_destroy)(void *sem);
    int (*sem_wait)(void *sem, uint32_t timeout_ms);
    void (*sem_post)(void *sem);

    /* Time & Logging */
    uint64_t (*get_tick_ms)(void);
    void (*log)(int level, const char *msg);

    /* Cache Maintenance & DMA Address Translation */
    void (*dcache_clean)(void *addr, size_t size);
    void (*dcache_invalidate)(void *addr, size_t size);
    void (*dcache_clean_invalidate)(void *addr, size_t size);
    uintptr_t (*va_to_pa)(const void *vaddr);
    void *(*pa_to_va)(uintptr_t paddr);

    /* File & Directory I/O */
    int (*file_open)(const char *path, uint32_t flags);
    int (*file_close)(int fd);
    int64_t (*file_read)(int fd, void *buf, size_t count);
    int64_t (*file_write)(int fd, const void *buf, size_t count);
    int64_t (*file_seek)(int fd, int64_t offset, int whence);
    int64_t (*file_size)(int fd);
    int (*file_stat)(const char *path, uint64_t *size_out, bool *is_dir_out);

    void *(*dir_open)(const char *path);
    int (*dir_read)(void *dir, char *name_buf, size_t buf_len);
    int (*dir_close)(void *dir);
};

/* OSAL Registration APIs */
int NM_RegisterOSAL(const struct nm_osal_ops *ops);
const struct nm_osal_ops *NM_GetOSAL(void);

/* 64-byte cache-line-safe memory helpers */
void *nm_malloc(size_t size);
void *nm_calloc(size_t nmemb, size_t size);
void *nm_realloc(void *ptr, size_t new_size);
void nm_free(void *ptr);

/* Threading helpers */
void *nm_osal_thread_create(const char *name,
                            void (*entry)(void *arg),
                            void *arg,
                            uint32_t stack_size,
                            uint32_t priority);
int nm_osal_thread_join(void *thread);
void nm_osal_sleep_ms(uint32_t ms);

/* Synchronization helpers */
void *nm_osal_mutex_create(void);
void nm_osal_mutex_destroy(void *mutex);
int nm_osal_mutex_lock(void *mutex, uint32_t timeout_ms);
void nm_osal_mutex_unlock(void *mutex);
void nm_osal_global_lock(void);
void nm_osal_global_unlock(void);

void *nm_osal_sem_create(uint32_t init_count);
void nm_osal_sem_destroy(void *sem);
int nm_osal_sem_wait(void *sem, uint32_t timeout_ms);
void nm_osal_sem_post(void *sem);

/* Time, formatting & logging helpers */
uint64_t nm_osal_get_tick_ms(void);
int nm_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
int nm_snprintf(char *buf, size_t size, const char *fmt, ...);
#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
void nm_log_printf(int level, const char *fmt, ...);

/* Cache & DMA address helpers */
void nm_osal_dcache_clean(void *addr, size_t size);
void nm_osal_dcache_invalidate(void *addr, size_t size);
void nm_osal_dcache_clean_invalidate(void *addr, size_t size);
uintptr_t nm_osal_va_to_pa(const void *vaddr);
void *nm_osal_pa_to_va(uintptr_t paddr);

/* File & Directory I/O helpers */
int nm_osal_file_open(const char *path, uint32_t flags);
int nm_osal_file_close(int fd);
int64_t nm_osal_file_read(int fd, void *buf, size_t count);
int64_t nm_osal_file_write(int fd, const void *buf, size_t count);
int64_t nm_osal_file_seek(int fd, int64_t offset, int whence);
int64_t nm_osal_file_size(int fd);
int nm_osal_file_stat(const char *path, uint64_t *size_out, bool *is_dir_out);

void *nm_osal_dir_open(const char *path);
int nm_osal_dir_read(void *dir, char *name_buf, size_t buf_len);
int nm_osal_dir_close(void *dir);

#ifdef __cplusplus
}
#endif

#endif /* __NVTMEDIA_OSAL_H__ */

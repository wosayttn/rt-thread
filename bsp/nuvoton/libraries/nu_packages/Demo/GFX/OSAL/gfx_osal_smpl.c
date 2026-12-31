/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"
#include "gfx_osal_rtt.h"

#define TILE_W 64
#define TILE_H 64

#define PANEL_A_X 40
#define PANEL_A_Y 80
#define PANEL_A_W 440
#define PANEL_A_H 440

#define PANEL_B_X 544
#define PANEL_B_Y 80
#define PANEL_B_W 440
#define PANEL_B_H 440

#define COLOR_BG 0xFF0F172AUL
#define COLOR_A0 0xFFEF4444UL
#define COLOR_A1 0xFFF59E0BUL
#define COLOR_B0 0xFF3B82F6UL
#define COLOR_B1 0xFF10B981UL

#define TILE_COLOR_0 0xFF1D4ED8UL
#define TILE_COLOR_1 0xFF22D3EEUL

#define GFX_OSAL_THREAD_STACK 8192U
#define GFX_OSAL_THREAD_PRIO (RT_THREAD_PRIORITY_MAX / 2U + 2U)
#define GFX_OSAL_THREAD_SLICE 10U
#define GFX_OSAL_DEFAULT_ROUNDS 20U
#define GFX_OSAL_BOUNDED_PERIOD_MS 20U
#define GFX_OSAL_BG_PERIOD_MS 60U

struct gfx_osal_session
{
    struct gfx_demo_fb_ctx fb_ctx;
    gfx_buf_t *tile_buf;
    rt_sem_t done_sem_a;
    rt_sem_t done_sem_b;
    rt_uint32_t max_rounds;
    rt_uint32_t period_ms;
    volatile rt_bool_t running;
    volatile rt_bool_t bg_mode;
    volatile rt_bool_t stop_req;
    volatile rt_uint32_t iter_a;
    volatile rt_uint32_t iter_b;
    volatile rt_uint32_t irq_waits_b;
    volatile rt_uint32_t readback_ok_a;
    volatile rt_uint32_t readback_ok_b;
    volatile rt_uint32_t errors_a;
    volatile rt_uint32_t errors_b;
    volatile rt_uint32_t last_color_a;
    volatile rt_uint32_t last_bg_b;
    volatile int last_ox_b;
    volatile int last_oy_b;
};

static struct gfx_osal_session s_osal_ctx;
static struct rt_mutex s_osal_lifecycle_mutex;
static volatile rt_bool_t s_osal_mutex_ready = RT_FALSE;

static int gfx_osal_lifecycle_init(void)
{
    if (!s_osal_mutex_ready)
    {
        if (rt_mutex_init(&s_osal_lifecycle_mutex, "gosal_lc", RT_IPC_FLAG_PRIO) == RT_EOK)
        {
            rt_hw_dsb();
            s_osal_mutex_ready = RT_TRUE;
        }
    }
    return 0;
}
INIT_APP_EXPORT(gfx_osal_lifecycle_init);

static rt_err_t gfx_osal_lock_lifecycle(void)
{
    if (!s_osal_mutex_ready)
    {
        rt_base_t level = rt_hw_interrupt_disable();
        if (!s_osal_mutex_ready)
        {
            if (rt_mutex_init(&s_osal_lifecycle_mutex, "gosal_lc", RT_IPC_FLAG_PRIO) == RT_EOK)
            {
                rt_hw_dsb();
                s_osal_mutex_ready = RT_TRUE;
            }
        }
        rt_hw_interrupt_enable(level);
    }

    if (!s_osal_mutex_ready)
    {
        return -RT_ERROR;
    }

    return rt_mutex_take(&s_osal_lifecycle_mutex, RT_WAITING_FOREVER);
}

static void gfx_osal_unlock_lifecycle(void)
{
    if (s_osal_mutex_ready)
    {
        (void)rt_mutex_release(&s_osal_lifecycle_mutex);
    }
}

static void fill_surface(gfx_surface_t *s, rt_uint32_t paddr, int fb_w, int fb_h, int x, int y, int w, int h,
                         rt_uint32_t color)
{
    rt_memset(s, 0, sizeof(*s));
    s->format = GFX_ARGB8888;
    s->planes[0] = (int)paddr;
    s->width = fb_w;
    s->height = fb_h;
    s->stride = fb_w * 4;
    s->clrcolor = (int)color;
    s->rot = GFX_ROTATION_0;
    s->rect.tl.x = x;
    s->rect.tl.y = y;
    s->rect.br.x = x + w;
    s->rect.br.y = y + h;
}

static void fill_tile_pattern(gfx_buf_t *buf)
{
    rt_uint32_t *p = (rt_uint32_t *)buf->buf_vaddr;
    int x;
    int y;

    for (y = 0; y < TILE_H; y++)
    {
        for (x = 0; x < TILE_W; x++)
        {
            p[y * TILE_W + x] = (((x / 8) + (y / 8)) & 1) ? TILE_COLOR_1 : TILE_COLOR_0;
        }
    }
    (void)gfx_cache_op(buf, GFX_CACHE_CLEAN);
}

static rt_bool_t verify_panel_a_pixels(const rt_uint32_t *fb, rt_uint32_t expected_color)
{
    rt_uint32_t p_tl = fb[(PANEL_A_Y + 8) * LCD_WIDTH + (PANEL_A_X + 8)];
    rt_uint32_t p_ct = fb[(PANEL_A_Y + (PANEL_A_H / 2)) * LCD_WIDTH + (PANEL_A_X + (PANEL_A_W / 2))];
    rt_uint32_t p_br = fb[(PANEL_A_Y + PANEL_A_H - 8) * LCD_WIDTH + (PANEL_A_X + PANEL_A_W - 8)];

    return ((p_tl == expected_color) && (p_ct == expected_color) && (p_br == expected_color)) ? RT_TRUE : RT_FALSE;
}

static rt_bool_t verify_panel_b_pixels(const rt_uint32_t *fb, rt_uint32_t expected_bg, int ox, int oy)
{
    rt_uint32_t p_bg = fb[(PANEL_B_Y + 8) * LCD_WIDTH + (PANEL_B_X + 8)];
    rt_uint32_t p_t0 = fb[(oy + 2) * LCD_WIDTH + (ox + 2)];
    rt_uint32_t p_t1 = fb[(oy + 2) * LCD_WIDTH + (ox + 10)];

    return ((p_bg == expected_bg) && (p_t0 == TILE_COLOR_0) && (p_t1 == TILE_COLOR_1)) ? RT_TRUE : RT_FALSE;
}

static void gfx_thread_a_entry(void *parameter)
{
    struct gfx_osal_session *ctx = (struct gfx_osal_session *)parameter;
    const rt_uint32_t *fb = (const rt_uint32_t *)ctx->fb_ctx.fb_vaddr;
    rt_sem_t done_sem = ctx->done_sem_a;
    void *handle_a = RT_NULL;
    gfx_surface_t area;
    rt_uint32_t n = 0U;

    if ((gfx_open(&handle_a) != 0) || (handle_a == RT_NULL))
    {
        ctx->errors_a++;
        rt_hw_dsb();
        if (done_sem != RT_NULL)
        {
            (void)rt_sem_release(done_sem);
        }
        return;
    }

    while (!ctx->stop_req && ((ctx->max_rounds == 0U) || (n < ctx->max_rounds)))
    {
        rt_uint32_t color = ((n & 1U) == 0U) ? COLOR_A0 : COLOR_A1;

        /* Explicit recursive lock: gfx_osal_lock nests with gfx_fill and gfx_finish */
        if (gfx_osal_lock(GFX_OSAL_WAIT_FOREVER) == 0)
        {
            int fill_ret;
            int fin_ret;

            (void)gfx_osal_rtt_wait_vsync(ctx->fb_ctx.lcd_dev, 50U);

            fill_surface(&area, ctx->fb_ctx.fb_paddr, LCD_WIDTH, LCD_HEIGHT, PANEL_A_X, PANEL_A_Y, PANEL_A_W, PANEL_A_H,
                         color);
            fill_ret = gfx_fill(handle_a, &area);
            fin_ret = gfx_finish(handle_a);

            if ((fill_ret == 0) && (fin_ret == 0) && verify_panel_a_pixels(fb, color))
            {
                ctx->readback_ok_a++;
                ctx->last_color_a = color;
            }
            else
            {
                ctx->errors_a++;
            }

            (void)gfx_osal_unlock();
        }
        else
        {
            ctx->errors_a++;
        }

        if (n == 0U)
        {
            (void)gfx_osal_rtt_lock_print(GFX_OSAL_WAIT_FOREVER);
            gfx_demo_printf("[GFXTEST] case=osal_vsync_task_a result=%s detail=recursive_lock_fill\r\n",
                            (ctx->errors_a == 0U) ? "PASS" : "FAIL");
            (void)gfx_osal_rtt_unlock_print();
        }

        n++;
        ctx->iter_a = n;
        rt_thread_mdelay((rt_int32_t)ctx->period_ms);
    }

    (void)gfx_close(handle_a);
    rt_hw_dsb();
    if (done_sem != RT_NULL)
    {
        (void)rt_sem_release(done_sem);
    }
}

static void gfx_thread_b_entry(void *parameter)
{
    struct gfx_osal_session *ctx = (struct gfx_osal_session *)parameter;
    const rt_uint32_t *fb = (const rt_uint32_t *)ctx->fb_ctx.fb_vaddr;
    rt_sem_t done_sem = ctx->done_sem_b;
    void *handle_b = RT_NULL;
    gfx_surface_t bg;
    gfx_surface_t src;
    gfx_surface_t dst;
    rt_uint32_t n = 0U;

    if ((gfx_open(&handle_b) != 0) || (handle_b == RT_NULL))
    {
        ctx->errors_b++;
        rt_hw_dsb();
        if (done_sem != RT_NULL)
        {
            (void)rt_sem_release(done_sem);
        }
        return;
    }

    /* Allocate tile buffer from thread context to exercise lock_mem under RTOS */
    ctx->tile_buf = gfx_alloc(GFX_ALIGN64(TILE_W * TILE_H * 4), 0);
    if (ctx->tile_buf == RT_NULL)
    {
        ctx->errors_b++;
        (void)gfx_close(handle_b);
        rt_hw_dsb();
        if (done_sem != RT_NULL)
        {
            (void)rt_sem_release(done_sem);
        }
        return;
    }
    fill_tile_pattern(ctx->tile_buf);

    while (!ctx->stop_req && ((ctx->max_rounds == 0U) || (n < ctx->max_rounds)))
    {
        int ox = PANEL_B_X + 40 + (int)((n * 17U) % (unsigned int)(PANEL_B_W - TILE_W - 80));
        int oy = PANEL_B_Y + 40 + (int)((n * 11U) % (unsigned int)(PANEL_B_H - TILE_H - 80));
        rt_uint32_t bgc = ((n & 1U) == 0U) ? COLOR_B0 : COLOR_B1;

        if (gfx_osal_lock(GFX_OSAL_WAIT_FOREVER) == 0)
        {
            int fill_ret;
            int blt_ret;
            int fin_ret;
            rt_err_t wait_err;

            (void)gfx_osal_rtt_wait_vsync(ctx->fb_ctx.lcd_dev, 50U);

            fill_surface(&bg, ctx->fb_ctx.fb_paddr, LCD_WIDTH, LCD_HEIGHT, PANEL_B_X, PANEL_B_Y, PANEL_B_W, PANEL_B_H,
                         bgc);
            fill_ret = gfx_fill(handle_b, &bg);
            (void)gfx_finish(handle_b);
            (void)gfx_osal_rtt_wait_gpu_sync(20U);
            (void)gfx_osal_rtt_drain_gpu_sync();

            fill_surface(&src, (rt_uint32_t)ctx->tile_buf->buf_paddr, TILE_W, TILE_H, 0, 0, TILE_W, TILE_H, 0U);
            fill_surface(&dst, ctx->fb_ctx.fb_paddr, LCD_WIDTH, LCD_HEIGHT, ox, oy, TILE_W, TILE_H, 0U);
            blt_ret = gfx_blt(handle_b, &src, &dst);
            wait_err = gfx_osal_rtt_wait_gpu_sync(500U);
            fin_ret = gfx_finish(handle_b);

            if (wait_err == RT_EOK)
            {
                ctx->irq_waits_b++;
            }

            if ((fill_ret == 0) && (blt_ret == 0) && (wait_err == RT_EOK) && (fin_ret == 0) &&
                verify_panel_b_pixels(fb, bgc, ox, oy))
            {
                ctx->readback_ok_b++;
                ctx->last_bg_b = bgc;
                ctx->last_ox_b = ox;
                ctx->last_oy_b = oy;
            }
            else
            {
                ctx->errors_b++;
            }

            if (!ctx->fb_ctx.direct_lcd)
            {
                gfx_demo_fb_present(&ctx->fb_ctx);
            }

            (void)gfx_osal_unlock();
        }
        else
        {
            ctx->errors_b++;
        }

        if (n == 0U)
        {
            (void)gfx_osal_rtt_lock_print(GFX_OSAL_WAIT_FOREVER);
            gfx_demo_printf("[GFXTEST] case=osal_vsync_task_b result=%s detail=irq_sync_blit\r\n",
                            (ctx->errors_b == 0U) ? "PASS" : "FAIL");
            (void)gfx_osal_rtt_unlock_print();
        }

        n++;
        ctx->iter_b = n;
        rt_thread_mdelay((rt_int32_t)ctx->period_ms);
    }

    (void)gfx_close(handle_b);
    rt_hw_dsb();
    if (done_sem != RT_NULL)
    {
        (void)rt_sem_release(done_sem);
    }
}

static void gfx_osal_cleanup_resources(struct gfx_osal_session *ctx)
{
    if (ctx->tile_buf != RT_NULL)
    {
        (void)gfx_free(ctx->tile_buf);
        ctx->tile_buf = RT_NULL;
    }
    if (ctx->done_sem_a != RT_NULL)
    {
        rt_sem_delete(ctx->done_sem_a);
        ctx->done_sem_a = RT_NULL;
    }
    if (ctx->done_sem_b != RT_NULL)
    {
        rt_sem_delete(ctx->done_sem_b);
        ctx->done_sem_b = RT_NULL;
    }
    gfx_demo_fb_release(&ctx->fb_ctx);
    ctx->running = RT_FALSE;
    ctx->bg_mode = RT_FALSE;

    /* Allow RT-Thread idle thread to reap exited dynamic thread TCBs and stacks */
    rt_thread_mdelay(10);
}

static rt_err_t gfx_osal_start_workers(struct gfx_osal_session *ctx, rt_uint32_t rounds, rt_bool_t bg_mode)
{
    void *boot_handle = RT_NULL;
    gfx_surface_t bg;
    rt_thread_t tid_a;
    rt_thread_t tid_b;

    if (gfx_osal_rtt_init() != RT_EOK)
    {
        gfx_demo_printf("[GFX OSAL FAIL] drv_gfx RT-Thread OSAL is not initialized!\r\n");
        return -RT_ERROR;
    }

    rt_memset(ctx, 0, sizeof(*ctx));
    ctx->max_rounds = rounds;
    ctx->period_ms = bg_mode ? GFX_OSAL_BG_PERIOD_MS : GFX_OSAL_BOUNDED_PERIOD_MS;
    ctx->bg_mode = bg_mode;
    ctx->stop_req = RT_FALSE;

    if (gfx_demo_fb_acquire(&ctx->fb_ctx) != RT_EOK)
    {
        gfx_demo_printf("[GFX OSAL FAIL] Failed to acquire framebuffer!\r\n");
        return -RT_ENOMEM;
    }

    ctx->done_sem_a = rt_sem_create("gosal_a", 0, RT_IPC_FLAG_PRIO);
    ctx->done_sem_b = rt_sem_create("gosal_b", 0, RT_IPC_FLAG_PRIO);
    if ((ctx->done_sem_a == RT_NULL) || (ctx->done_sem_b == RT_NULL))
    {
        gfx_osal_cleanup_resources(ctx);
        return -RT_ENOMEM;
    }

    if ((gfx_open(&boot_handle) != 0) || (boot_handle == RT_NULL))
    {
        gfx_osal_cleanup_resources(ctx);
        return -RT_ERROR;
    }

    fill_surface(&bg, ctx->fb_ctx.fb_paddr, LCD_WIDTH, LCD_HEIGHT, 0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
    (void)gfx_fill(boot_handle, &bg);
    (void)gfx_finish(boot_handle);
    (void)gfx_close(boot_handle);
    gfx_demo_fb_present(&ctx->fb_ctx);

    (void)nu_gfx_reset_irq_stat();
    (void)gfx_osal_rtt_drain_gpu_sync();

    tid_a = rt_thread_create("gfx_ta", gfx_thread_a_entry, ctx, GFX_OSAL_THREAD_STACK, GFX_OSAL_THREAD_PRIO,
                             GFX_OSAL_THREAD_SLICE);
    if (tid_a == RT_NULL)
    {
        gfx_osal_cleanup_resources(ctx);
        return -RT_ENOMEM;
    }

    tid_b = rt_thread_create("gfx_tb", gfx_thread_b_entry, ctx, GFX_OSAL_THREAD_STACK, GFX_OSAL_THREAD_PRIO,
                             GFX_OSAL_THREAD_SLICE);
    if (tid_b == RT_NULL)
    {
        rt_thread_delete(tid_a);
        gfx_osal_cleanup_resources(ctx);
        return -RT_ENOMEM;
    }

    ctx->running = RT_TRUE;
    rt_hw_dsb();
    (void)rt_thread_startup(tid_a);
    (void)rt_thread_startup(tid_b);

    return RT_EOK;
}

static int gfx_osal_stop_bg_locked(struct gfx_osal_session *ctx)
{
    if (!ctx->running || !ctx->bg_mode)
    {
        return 0;
    }

    ctx->stop_req = RT_TRUE;
    rt_hw_dsb();
    (void)rt_sem_take(ctx->done_sem_a, RT_WAITING_FOREVER);
    (void)rt_sem_take(ctx->done_sem_b, RT_WAITING_FOREVER);
    gfx_osal_cleanup_resources(ctx);
    gfx_demo_printf("[GFX OSAL] Background threads stopped cleanly.\r\n");

    return 0;
}

int gfx_osal_start_bg(void)
{
    int ret = 0;

    if (gfx_osal_lock_lifecycle() != RT_EOK)
    {
        return -1;
    }

    if (s_osal_ctx.running)
    {
        gfx_osal_unlock_lifecycle();
        gfx_demo_printf("[GFX OSAL] Already running.\r\n");
        return 0;
    }

    if (gfx_osal_start_workers(&s_osal_ctx, 0U, RT_TRUE) != RT_EOK)
    {
        ret = -1;
    }
    else
    {
        gfx_demo_printf("[GFX OSAL] Background two-thread visual demo started (use 'nu_gfx_osal_stop' to stop).\r\n");
    }

    gfx_osal_unlock_lifecycle();
    return ret;
}

int gfx_osal_stop_bg(void)
{
    int ret;

    if (gfx_osal_lock_lifecycle() != RT_EOK)
    {
        return -1;
    }

    ret = gfx_osal_stop_bg_locked(&s_osal_ctx);
    gfx_osal_unlock_lifecycle();

    return ret;
}

int gfx_osal_run(rt_uint32_t rounds)
{
    struct nu_gfx_irq_stat irq_stat;
    const rt_uint32_t *fb;
    rt_int32_t wait_ticks;
    rt_err_t join_a;
    rt_err_t join_b;
    rt_bool_t final_a_ok;
    rt_bool_t final_b_ok;
    rt_uint32_t iter_a;
    rt_uint32_t iter_b;
    rt_uint32_t irq_waits_b;
    rt_uint32_t readback_total;
    rt_uint32_t total_errors;

    if (rounds == 0U)
    {
        rounds = GFX_OSAL_DEFAULT_ROUNDS;
    }

    if (gfx_osal_lock_lifecycle() != RT_EOK)
    {
        return -1;
    }

    (void)gfx_osal_stop_bg_locked(&s_osal_ctx);
    if (s_osal_ctx.running)
    {
        gfx_osal_unlock_lifecycle();
        gfx_demo_printf("[GFX OSAL FAIL] Another GFX OSAL session is currently running!\r\n");
        return -1;
    }

    gfx_demo_printf("\r\n=====================================================\r\n");
    gfx_demo_printf("  MA35 GFX_OSAL: RT-Thread Two-Thread GC520L Demo    \r\n");
    gfx_demo_printf("  libgfx Build Date: %s (rounds=%u)\r\n", gfx_get_build_date(), (unsigned int)rounds);
    gfx_demo_printf("=====================================================\r\n");

    if (gfx_osal_start_workers(&s_osal_ctx, rounds, RT_FALSE) != RT_EOK)
    {
        gfx_osal_unlock_lifecycle();
        return -1;
    }

    wait_ticks = rt_tick_from_millisecond((rt_int32_t)(rounds * 200U + 3000U));
    join_a = rt_sem_take(s_osal_ctx.done_sem_a, wait_ticks);
    join_b = rt_sem_take(s_osal_ctx.done_sem_b, wait_ticks);

    if ((join_a != RT_EOK) || (join_b != RT_EOK))
    {
        s_osal_ctx.stop_req = RT_TRUE;
        rt_hw_dsb();
        if (join_a != RT_EOK)
        {
            (void)rt_sem_take(s_osal_ctx.done_sem_a, RT_WAITING_FOREVER);
        }
        if (join_b != RT_EOK)
        {
            (void)rt_sem_take(s_osal_ctx.done_sem_b, RT_WAITING_FOREVER);
        }
    }

    fb = (const rt_uint32_t *)s_osal_ctx.fb_ctx.fb_vaddr;
    final_a_ok = (s_osal_ctx.iter_a > 0U) && verify_panel_a_pixels(fb, s_osal_ctx.last_color_a);
    final_b_ok = (s_osal_ctx.iter_b > 0U) &&
                 verify_panel_b_pixels(fb, s_osal_ctx.last_bg_b, s_osal_ctx.last_ox_b, s_osal_ctx.last_oy_b);

    gfx_demo_fb_present(&s_osal_ctx.fb_ctx);

    rt_memset(&irq_stat, 0, sizeof(irq_stat));
    (void)nu_gfx_get_irq_stat(&irq_stat);

    iter_a = s_osal_ctx.iter_a;
    iter_b = s_osal_ctx.iter_b;
    irq_waits_b = s_osal_ctx.irq_waits_b;
    readback_total = s_osal_ctx.readback_ok_a + s_osal_ctx.readback_ok_b;
    total_errors = s_osal_ctx.errors_a + s_osal_ctx.errors_b;
    if ((join_a != RT_EOK) || (join_b != RT_EOK) || !final_a_ok || !final_b_ok || (iter_a != rounds) ||
        (iter_b != rounds) || (irq_waits_b != rounds) || (irq_stat.irq_count == 0U))
    {
        total_errors++;
    }

    gfx_osal_cleanup_resources(&s_osal_ctx);
    gfx_osal_unlock_lifecycle();

    if (total_errors == 0U)
    {
        gfx_demo_printf("[GFXTEST] case=osal_multi_thread result=PASS detail=ta=%u,tb=%u,irq_waits=%u,hw_irqs=%u\r\n",
                        (unsigned int)iter_a, (unsigned int)iter_b, (unsigned int)irq_waits_b,
                        (unsigned int)irq_stat.irq_count);
        gfx_demo_printf(
            "[GFX OSAL PASS] rounds=%u ta_iter=%u tb_iter=%u irq_waits=%u hw_irqs=%u readback=%u/%u errors=0\r\n",
            (unsigned int)rounds, (unsigned int)iter_a, (unsigned int)iter_b, (unsigned int)irq_waits_b,
            (unsigned int)irq_stat.irq_count, (unsigned int)readback_total, (unsigned int)(rounds * 2U));
        return 0;
    }

    gfx_demo_printf("[GFXTEST] case=osal_multi_thread result=FAIL detail=err=%u,ta=%u,tb=%u,irq_waits=%u\r\n",
                    (unsigned int)total_errors, (unsigned int)iter_a, (unsigned int)iter_b, (unsigned int)irq_waits_b);
    gfx_demo_printf("[GFX OSAL FAIL] rounds=%u ta_iter=%u tb_iter=%u irq_waits=%u errors=%u\r\n", (unsigned int)rounds,
                    (unsigned int)iter_a, (unsigned int)iter_b, (unsigned int)irq_waits_b, (unsigned int)total_errors);
    return -1;
}

static int gfx_osal_demo(int argc, char **argv)
{
    rt_uint32_t rounds = GFX_OSAL_DEFAULT_ROUNDS;

    if (argc >= 2)
    {
        long val = strtol(argv[1], RT_NULL, 0);
        if (val > 0)
        {
            rounds = (rt_uint32_t)val;
        }
    }

    return gfx_osal_run(rounds);
}
MSH_CMD_EXPORT_ALIAS(gfx_osal_demo, nu_gfx_osal_demo, run MA35 GC520L RT-Thread two-thread OSAL test: nu_gfx_osal_demo [rounds]);

static int gfx_osal_start(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    return gfx_osal_start_bg();
}
MSH_CMD_EXPORT_ALIAS(gfx_osal_start, nu_gfx_osal_start, start continuous background GFX OSAL dual-panel demo);

static int gfx_osal_stop(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    return gfx_osal_stop_bg();
}
MSH_CMD_EXPORT_ALIAS(gfx_osal_stop, nu_gfx_osal_stop, stop background GFX OSAL dual-panel demo);

static int gfx_demo(int argc, char **argv)
{
    rt_uint32_t rounds = GFX_OSAL_DEFAULT_ROUNDS;
    int ret_2dop;
    int ret_osal;

    if (argc >= 2)
    {
        long val = strtol(argv[1], RT_NULL, 0);
        if (val > 0)
        {
            rounds = (rt_uint32_t)val;
        }
    }

    ret_2dop = gfx_2dop_run();
    ret_osal = gfx_osal_run(rounds);

    if ((ret_2dop == 0) && (ret_osal == 0))
    {
        gfx_demo_printf("\r\n[GFX DEMO PASS] 2dop=PASS osal=PASS\r\n");
        return 0;
    }

    gfx_demo_printf("\r\n[GFX DEMO FAIL] 2dop=%s osal=%s\r\n", (ret_2dop == 0) ? "PASS" : "FAIL",
                    (ret_osal == 0) ? "PASS" : "FAIL");
    return -1;
}
MSH_CMD_EXPORT_ALIAS(gfx_demo, nu_gfx_demo, run full MA35 GC520L 2DOP + OSAL verification: nu_gfx_demo [rounds]);

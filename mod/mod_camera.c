#include "FreeRTOS.h"
#include "task.h"
#include "dcmi.h"
#include "mod_camera.h"
#include "mod_vision.h"

/* ============================================================
 * mod_camera.c  ---  DCMI 采图 + 推屏 + 任务
 *
 * 两个必踩的坑，先讲清楚：
 *
 * 1) DCMI 送进来的是 8 位数据流，但 DMA 搬的是 32 位字，
 *    所以一个 32 位字里装的是两个像素。
 *    这就是 CAM_WORDS = 像素数 / 2 的原因。
 *    如果照着字节数 38400 传给 HAL_DCMI_Start_DMA，
 *    DMA 会写溢出缓冲区，现象是"偶尔 HardFault"或画面撕裂。
 *
 * 2) 用 DCMI_MODE_SNAPSHOT（单帧快照）模式：
 *    每采一帧就停一次，我们显式调 HAL_DCMI_Stop 收尾，
 *    然后再启动下一帧。这样推屏的时候 DMA 不会偷偷改缓冲区，
 *    不会撕裂。代价是帧率低一点，预览够用。
 * ============================================================ */

extern DCMI_HandleTypeDef hdcmi;

/* 唯一的帧缓冲区：9600 个 32 位字 = 38400 字节，放在 .bss 里，不占任务栈 */
static uint32_t s_cam_buf[CAM_WORDS];

static volatile uint8_t  s_frame_done = 0U;
static volatile uint32_t s_frame_cnt  = 0U;

/* byte order in use: bit0 = swap halfwords, bit1 = swap bytes */
static volatile uint8_t  s_order = (uint8_t)((CAM_SWAP_HALFWORDS ? 1 : 0) |
                                             (CAM_SWAP_BYTES     ? 2 : 0));

/*
 * 帧结束中断回调。HAL 里这个是 __weak 的，在这里重定义就行。
 * 注意：全工程只能有一份，如果 CubeMX 在 main.c 里也生成了一份，
 * 编译会报 L6200E: multiply defined，把 main.c 那份删掉。
 */
void HAL_DCMI_FrameEventCallback(DCMI_HandleTypeDef *hdcmi_ptr)
{
    (void)hdcmi_ptr;
    s_frame_done = 1U;
    s_frame_cnt++;
}

void mod_camera_init(void)
{
    s_frame_done = 0U;
    s_frame_cnt  = 0U;
}

/* 按开关修正字节序，就地改帧缓冲区 */
static void mod_camera_fix_order(uint32_t words)
{
    uint16_t *p = (uint16_t *)s_cam_buf;
    uint32_t  i;
    uint32_t  n = words * 2U;           /* 半字个数 */
    (void)p; (void)i; (void)n;   /* 两个 SWAP 都是 0 时避免 unused 警告 */

    if ((s_order & 0x01U) != 0U)
    {
        /* swap the two pixels that share one 32-bit word */
        for (i = 0U; i + 1U < n; i += 2U)
        {
            uint16_t t = p[i];
            p[i]      = p[i + 1U];
            p[i + 1U] = t;
        }
    }

    if ((s_order & 0x02U) != 0U)
    {
        /* swap the high and low byte of every pixel */
        for (i = 0U; i < n; i++)
        {
            p[i] = (uint16_t)(((p[i] & 0x00FFU) << 8) | ((p[i] & 0xFF00U) >> 8));
        }
    }
}

/* 采一帧 */
/* 给视觉层（mod_vision.c）读像素用。返回的就是 DMA 写的那块内存，
 * 不要在 DMA 正在写的时候读 —— 采完图再读。 */
const uint16_t *mod_camera_frame(void)
{
    return (const uint16_t *)s_cam_buf;
}
uint8_t mod_camera_grab(uint32_t timeout_ms)
{
    uint32_t start;

    s_frame_done = 0U;

    if (HAL_DCMI_Start_DMA(&hdcmi, DCMI_MODE_SNAPSHOT,
                           (uint32_t)s_cam_buf, CAM_WORDS) != HAL_OK)
    {
        return 2U;
    }

    /*
     * 两个完成条件，任意一个成立就认为这一帧收完了：
     *   1) DCMI 帧中断回调把 s_frame_done 置 1（最准）
     *   2) DMA 传输计数减到 0（兜底：万一 DCMI_IRQn 没使能也不会一直卡死）
     * 只靠 2) 也能工作，这就是为什么即使中断没配对也能出图。
     */
    start = HAL_GetTick();
    while ((s_frame_done == 0U) && (__HAL_DMA_GET_COUNTER(hdcmi.DMA_Handle) != 0U))
    {
        if ((HAL_GetTick() - start) > timeout_ms)
        {
            (void)HAL_DCMI_Stop(&hdcmi);
            return 1U;
        }
        taskYIELD();                    /* DMA 在搬，让别的任务跑一下 */
    }

    /* 显式停掉，保证后面推屏时缓冲区不会再被改 */
    (void)HAL_DCMI_Stop(&hdcmi);

    mod_camera_fix_order(CAM_WORDS);
    return 0U;
}

/* 把这一帧推上屏 */
void mod_camera_show(uint16_t x0, uint16_t y0)
{
    mod_st7789_show_frame(x0, y0, CAM_W, CAM_H,
                          (const uint8_t *)s_cam_buf);
}

void mod_camera_set_order(uint8_t order)
{
    s_order = (uint8_t)(order & 0x03U);
}

uint8_t mod_camera_get_order(void)
{
    return s_order;
}

#if (CAM_AUTO_SWEEP != 0U)
/* 24x24 marker in the top-left corner; its colour tells the current order */
static void mod_camera_draw_marker(void)
{
    uint16_t c;

    switch (s_order & 0x03U)
    {
        case 0U:  c = ST7789_RED;     break;
        case 1U:  c = ST7789_GREEN;   break;
        case 2U:  c = ST7789_BLUE;    break;
        default:  c = ST7789_WHITE;   break;
    }
    mod_st7789_fill_rect(0U, 0U, 24U, 24U, c);
}
#endif

void mod_camera_show_centre(void)
{
    mod_camera_show(CAM_POS_X, CAM_POS_Y);
}

uint32_t mod_camera_frame_count(void)
{
    return s_frame_cnt;
}

/* ============================================================
 * 任务入口
 *
 * 屏幕各种颜色的含义（没串口，只能靠颜色）：
 *   纯红  -> mod_ov2640_init() 失败，SCCB 或 XCLK 有问题
 *   纯蓝  -> DCMI 采不到一帧，多半是 PCLK/HSYNC/VSYNC 接线或极性
 *   有画面 -> 全通了
 * ============================================================ */
void camera_task(void *params)
{
    uint8_t ret;

    (void)params;

    /* 1) LCD first: this runs in a task because mod_st7789_init() uses
     *    HAL_Delay(), which needs the scheduler already running. */
    mod_st7789_init();

    /* 2) LCD self-test with SYNTHETIC bars (generated in RAM, no camera).
     *    If these bars are clean, the whole LCD/SPI path is proven good. */
    mod_st7789_show_bars(CAM_POS_X, CAM_POS_Y, CAM_W, CAM_H);
    vTaskDelay(pdMS_TO_TICKS(4000U));

    /* 3) camera bring-up. The failure code is shown as a solid colour:
     *      RED     = 3 : SCCB silent, the sensor never answered
     *      YELLOW  = 1 : SCCB ok but MID != 0x7FA2 (XCLK missing?)
     *      MAGENTA = 2 : register table write failed half way
     */
    ret = mod_ov2640_init();
    if (ret != 0U)
    {
        if (ret == 1U)      { mod_st7789_fill(ST7789_YELLOW);  }
        else if (ret == 2U) { mod_st7789_fill(ST7789_MAGENTA); }
        else                { mod_st7789_fill(ST7789_RED);     }
        for (;;)
        {
            vTaskDelay(pdMS_TO_TICKS(1000U));
        }
    }

    mod_camera_init();

    /* internal colour bar: generated inside the sensor, independent of the
       lens, the light and the exposure */
    mod_ov2640_set_colorbar(CAM_USE_COLORBAR);

    {
#if CAM_AUTO_SWEEP
        uint32_t last_switch = xTaskGetTickCount();
#endif

        for (;;)
        {
            if (mod_camera_grab(200U) == 0U)
            {
                mod_camera_show_centre();
                /* 调试用顺序方块：只在自动轮换时画，正常出图不画 */
#if (CAM_AUTO_SWEEP != 0U)
        mod_camera_draw_marker();
#endif

#if VIS_SHOW_BOX
                {
                    static uint32_t s_last_vis = 0U;
                    uint16_t fx = 0U;
                    uint16_t fy = 0U;
                    uint16_t bx = 0U;
                    uint16_t by = 0U;
                    uint16_t bw = 0U;
                    uint16_t bh = 0U;
                    uint32_t px = 0U;
                    uint32_t now = 0U;

                    if (mod_vision_find_red(&fx, &fy, &bx, &by, &bw, &bh, &px) == 0U)
                    {
                        mod_vision_draw_box((uint16_t)(CAM_POS_X + bx),
                                            (uint16_t)(CAM_POS_Y + by),
                                            bw, bh, ST7789_GREEN);

                        now = xTaskGetTickCount();
                        if ((now - s_last_vis) >= pdMS_TO_TICKS(500U))
                        {
                            s_last_vis = now;
                            printf("[RED] cx=%u cy=%u box=(%u,%u) %ux%u n=%lu\r\n",
                                   (unsigned)fx, (unsigned)fy,
                                   (unsigned)bx, (unsigned)by,
                                   (unsigned)bw, (unsigned)bh,
                                   (unsigned long)px);
                        }
                    }
                    else
                    {
                        now = xTaskGetTickCount();
                        if ((now - s_last_vis) >= pdMS_TO_TICKS(1000U))
                        {
                            s_last_vis = now;
                            printf("[RED] not found (n=%lu)\r\n", (unsigned long)px);
                        }
                    }
                }
#endif
            }
            else
            {
                mod_st7789_fill(ST7789_BLUE);
                vTaskDelay(pdMS_TO_TICKS(200U));
            }

#if CAM_AUTO_SWEEP
            if ((xTaskGetTickCount() - last_switch) >= pdMS_TO_TICKS(3000U))
            {
                last_switch = xTaskGetTickCount();
                mod_camera_set_order((uint8_t)((s_order + 1U) & 0x03U));
            }
#endif
        }
    }
}

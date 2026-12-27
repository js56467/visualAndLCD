#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "dcmi.h"
#include "mod_OLED.h"
#include "mod_vision.h"
#include "mod_camera.h"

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
extern const OLED_Font font_8x16;

/* 唯一的帧缓冲区：CAM_WORDS 个 32 位字（= CAM_PIXELS/2 × 4 字节），
 * 放在 .bss 里，不占任务栈 */
static uint32_t s_cam_buf[CAM_WORDS];

static volatile uint8_t  s_frame_done = 0U;
static volatile uint32_t s_frame_cnt  = 0U;

/* 当前使用的字节序修正方式：bit0=交换半字（相邻像素），bit1=交换字节（像素高低字节） */
static volatile uint8_t  s_order = (uint8_t)((CAM_SWAP_HALFWORDS ? 1 : 0) |
                                             (CAM_SWAP_BYTES     ? 2 : 0));

/*
 * 帧结束中断回调。HAL 里这个是 __weak 的，在这里重定义就行。
 * 参数：hdcmi_ptr 触发回调的 DCMI 句柄（本函数未使用，仅为避免编译警告）；
 * 返回：无（在中断上下文里执行，只置标志与计数，不调用阻塞 API）。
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

/* 按字节序开关就地修正帧缓冲区（s_cam_buf）。
 *
 * 背景：DCMI 以 8 位数据、32 位 DMA 字的方式接管图像，一个 32 位字里
 * 装着两个 RGB565 像素；而 ST7789 推屏时按“高字节在前”的顺序吃像素。
 * 屏幕上的异常现象和对应的改法：
 *   画面变成竖条纹、每两个像素像交换了位置 -> bit0（CAM_SWAP_HALFWORDS）
 *   形状对但颜色不对（红变蓝、绿变紫之类） -> bit1（CAM_SWAP_BYTES）
 * 这里两个开关都在编译期从 mod_camera.h 的宏算出来，正好 4 种组合，
 * 之前调试时就是靠切换这 4 种组合找到正确顺序的。
 *
 * 参数 words：帧缓冲区里 32 位字的个数（CAM_WORDS = 像素数 / 2）。
 * 半字个数 n = words * 2，每个半字就是一个 RGB565 像素。 */
static void mod_camera_fix_order(uint32_t words)
{
    uint16_t *p = (uint16_t *)s_cam_buf;
    uint32_t  i;
    uint32_t  n = words * 2U;           /* 半字个数 = 像素个数 */
    (void)p; (void)i; (void)n;   /* 两个 SWAP 都是 0 时避免 unused 警告 */

    if ((s_order & 0x01U) != 0U)
    {
        /* 交换同一个 32 位字里的两个像素（相邻的两个半字） */
        for (i = 0U; i + 1U < n; i += 2U)
        {
            uint16_t t = p[i];
            p[i]      = p[i + 1U];
            p[i + 1U] = t;
        }
    }

    if ((s_order & 0x02U) != 0U)
    {
        /* 交换每个像素自身的高、低字节（16 位端序翻转） */
        for (i = 0U; i < n; i++)
        {
            p[i] = (uint16_t)(((p[i] & 0x00FFU) << 8) | ((p[i] & 0xFF00U) >> 8));
        }
    }
}

/* 给视觉层（mod_vision.c）读像素用。返回的就是 DMA 写的那块内存，
 * 不要在 DMA 正在写的时候读 —— 采完图再读。
 * 参数：无
 * 返回：RGB565 帧缓冲首地址（CAM_W × CAM_H 个像素）。 */
const uint16_t *mod_camera_frame(void)
{
    return (const uint16_t *)s_cam_buf;
}

/* 采一帧 RGB565 图像到帧缓冲区，同步等到 DMA 完成或超时。
 * 参数：timeout_ms  等待一帧完成的最长时间（毫秒），超时会停止 DCMI 并返回 1；
 * 返回：0 = 成功（缓冲区已按 CAM_SWAP_* 修正好）；
 *       1 = 等帧超时；
 *       2 = HAL_DCMI_Start_DMA 返回错误。 */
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

/* 把这一帧推上屏。
 * 参数：x0, y0  屏幕左上角坐标（帧大小 CAM_W×CAM_H，需保证不越界）；
 * 返回：无 */
void mod_camera_show(uint16_t x0, uint16_t y0)
{
    mod_st7789_show_frame(x0, y0, CAM_W, CAM_H,
                          (const uint8_t *)s_cam_buf);
}

void mod_camera_show_centre(void)
{
    mod_camera_show(CAM_POS_X, CAM_POS_Y);
}

uint32_t mod_camera_frame_count(void)
{
    return s_frame_cnt;
}

/* 在 OLED 的 page 行显示一行文字，并把剩余一行的字符用空格补满到 16 个字符。
 * 参数：page  起始页（0~7，8×16 字库占 2 页，所以每行传 0/2/4/6）；
 *       s     要显示的字符串（超长截断到 16 字符）。
 * 为什么补空格：OLED_ShowString() 只把新字符覆盖到旧内容上，不擦除行尾，
 * 数字从长变短（比如 19993 -> 199）时后面的旧数字会残留，看起来像
 * 1999384 这种根本不可能的数。补满 16 字符正好把整行 128 像素覆盖干净。
 * 返回：无。 */
void cam_oled_line(uint8_t page, const char *s)
{
    char buf[17];
    uint8_t i = 0U;

    while ((i < 16U) && (s[i] != '\0'))
    {
        buf[i] = s[i];
        i++;
    }
    while (i < 16U)
    {
        buf[i] = ' ';
        i++;
    }
    buf[16] = '\0';

    /* 只写显存不刷屏；4 行都写完后由调用方统一刷一次，省掉 3 次整屏刷新 */
    OLED_ShowStringNoRefresh(0U, page, buf, &font_8x16);
}

/* ============================================================
 * 任务入口
 *
 * 参数：params  FreeRTOS 任务参数，固定传 NULL（本任务不使用）；
 * 返回：无（正常情况不会返回）。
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

    /* 1) 先初始化 LCD：放在任务里跑，是因为 mod_st7789_init() 里用了
     *    HAL_Delay()，必须等调度器启动后才能正常延时。 */
    mod_st7789_init();

    /* 2) 初始化摄像头。失败时整屏刷成纯色作为错误码：
     *      红色   = 3 : SCCB 无应答，传感器完全没反应
     *      黄色   = 1 : SCCB 正常但厂商 ID 不是 0x7FA2（可能缺 XCLK？）
     *      品红   = 2 : 寄存器表写到一半失败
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

	
	
	
    /* 主循环：采一帧 -> 推屏 -> 找红色目标 -> 画绿框 -> 限频打印重心。
     *   采图超时（mod_camera_grab 返回非 0）就整屏刷蓝，隔 200ms 再试，
     *   方便用肉眼区分“没采到帧”和“采到了但画面不对”。
     *   视觉部分只在 VIS_SHOW_BOX 打开时参与，关掉后只做纯预览。 */
    for (;;)
    {
        if (mod_camera_grab(200U) == 0U)
        {
            mod_camera_show_centre();

#if VIS_SHOW_BOX
            {
                static uint32_t s_last_vis = 0U;
                uint16_t fx = 0U, fy = 0U;
                uint16_t bx = 0U, by = 0U, bw = 0U, bh = 0U;
                uint32_t px = 0U, total = 0U;
                uint8_t  avg_r = 0U, avg_g = 0U, avg_b = 0U;
                uint32_t now = xTaskGetTickCount();

                /* 在最新帧里找红色目标（最大连通红色块）：fx/fy 重心，bx/by/bw/bh
                 * 外接矩形，px 该块像素数，total 全帧红色像素总数，avg_r/g/b 平均颜色。
                 * 坐标是帧坐标，画到屏上要加图像居中偏移 CAM_POS_X / CAM_POS_Y。 */
                if (mod_vision_find_red(&fx, &fy, &bx, &by, &bw, &bh,
                                        &px, &total, &avg_r, &avg_g, &avg_b) == 0U)
                {
                    mod_vision_draw_box((uint16_t)(CAM_POS_X + bx),
                                        (uint16_t)(CAM_POS_Y + by),
                                        bw, bh, ST7789_GREEN);
                }

                /* 1s 刷新一次 OLED 诊断信息（没有串口时看这个）：
                 *   第 1 行：X 重心        第 2 行：Y 重心
                 *   第 3 行：N 最大块像素 / T 全帧红色像素
                 *   第 4 行：最大块平均 RGB  没找到时全部显示 0
                 * 用固定宽度把行尾旧数字盖掉，避免数字变短时残留。 */
                if ((now - s_last_vis) >= pdMS_TO_TICKS(1000U))
                {
                    char line[24];

                    s_last_vis = now;

                    snprintf(line, sizeof(line), "X:%-8u", (unsigned)fx);
                    OLED_ShowString(0U, 0U, line, &font_8x16);
                    snprintf(line, sizeof(line), "Y:%-8u", (unsigned)fy);
                    OLED_ShowString(0U, 2U, line, &font_8x16);
                    snprintf(line, sizeof(line), "N:%-6lu/%-6lu",
                             (unsigned long)px, (unsigned long)total);
                    OLED_ShowString(0U, 4U, line, &font_8x16);
                    snprintf(line, sizeof(line), "RGB:%-3u,%-3u,%-3u",
                             (unsigned)avg_r, (unsigned)avg_g, (unsigned)avg_b);
                    OLED_ShowString(0U, 6U, line, &font_8x16);

                    if (px >= (uint32_t)VIS_MIN_PIXELS)
                    {
                        printf("[RED] cx=%u cy=%u box=(%u,%u) %ux%u n=%lu t=%lu rgb=%u,%u,%u\r\n",
                               (unsigned)fx, (unsigned)fy,
                               (unsigned)bx, (unsigned)by,
                               (unsigned)bw, (unsigned)bh,
                               (unsigned long)px, (unsigned long)total,
                               (unsigned)avg_r, (unsigned)avg_g, (unsigned)avg_b);
                    }
                    else
                    {
                        printf("[RED] not found n=%lu t=%lu\r\n",
                               (unsigned long)px, (unsigned long)total);
                    }
                }
            }
#endif
        }
        else
        {
            /* 采图失败（DCMI 超时或 HAL 出错）：蓝屏提示，稍等再重试 */
            mod_st7789_fill(ST7789_BLUE);
            vTaskDelay(pdMS_TO_TICKS(200U));
        }
    }
}

#include <stdio.h>
#include "mod_camera.h"
#include "mod_st7789.h"
#include "mod_vision.h"

/* ------------------------------------------------------------
 * RGB565 拆成 8 位分量。
 * 写成内联展开而不是函数，因为这个循环要跑 43200 次，
 * 函数调用开销会明显拖慢帧率。
 * ------------------------------------------------------------ */
static uint8_t vis_r8(uint16_t p)
{
    uint8_t v = (uint8_t)((p >> 11) & 0x1FU);
    return (uint8_t)((v << 3) | (v >> 2));
}

static uint8_t vis_g8(uint16_t p)
{
    uint8_t v = (uint8_t)((p >> 5) & 0x3FU);
    return (uint8_t)((v << 2) | (v >> 4));
}

static uint8_t vis_b8(uint16_t p)
{
    uint8_t v = (uint8_t)(p & 0x1FU);
    return (uint8_t)((v << 3) | (v >> 2));
}

uint8_t mod_vision_find_red(uint16_t *cx, uint16_t *cy,
                            uint16_t *bx, uint16_t *by,
                            uint16_t *bw, uint16_t *bh,
                            uint32_t *px_count)
{
    const uint16_t *frame;
    uint32_t sum_x = 0U;
    uint32_t sum_y = 0U;
    uint32_t n     = 0U;
    uint16_t min_x = 0xFFFFU;
    uint16_t max_x = 0U;
    uint16_t min_y = 0xFFFFU;
    uint16_t max_y = 0U;
    uint16_t x;
    uint16_t y;

    frame = mod_camera_frame();
    if (frame == NULL)
    {
        return 1U;
    }

    for (y = 0U; y < (uint16_t)CAM_H; y++)
    {
        const uint16_t *row = &frame[(uint32_t)y * (uint32_t)CAM_W];

        for (x = 0U; x < (uint16_t)CAM_W; x++)
        {
            uint16_t p  = row[x];
            uint8_t  r8 = vis_r8(p);

            /* 先判亮度，绝大多数像素在这里就被排除了，省时间 */
            if (r8 <= VIS_R_MIN)
            {
                continue;
            }

            if (((uint16_t)r8 <= ((uint16_t)vis_g8(p) + VIS_RG_DIFF)) ||
                ((uint16_t)r8 <= ((uint16_t)vis_b8(p) + VIS_RB_DIFF)))
            {
                continue;
            }

            sum_x += x;
            sum_y += y;
            n++;

            if (x < min_x) { min_x = x; }
            if (x > max_x) { max_x = x; }
            if (y < min_y) { min_y = y; }
            if (y > max_y) { max_y = y; }
        }
    }

    if (px_count != NULL)
    {
        *px_count = n;
    }

    if (n < (uint32_t)VIS_MIN_PIXELS)
    {
        return 2U;
    }

    /* 重心 = 所有红色像素坐标的平均值。比外接矩形中心稳得多，
       因为目标被手挡掉一角时，外接矩形中心会跑偏，重心不会。 */
    if (cx != NULL) { *cx = (uint16_t)(sum_x / n); }
    if (cy != NULL) { *cy = (uint16_t)(sum_y / n); }
    if (bx != NULL) { *bx = min_x; }
    if (by != NULL) { *by = min_y; }
    if (bw != NULL) { *bw = (uint16_t)(max_x - min_x + 1U); }
    if (bh != NULL) { *bh = (uint16_t)(max_y - min_y + 1U); }

    return 0U;
}

void mod_vision_draw_box(uint16_t x0, uint16_t y0,
                         uint16_t bw, uint16_t bh, uint16_t color)
{
    if ((bw == 0U) || (bh == 0U))
    {
        return;
    }

    /* 太小的框退化成一个小方块，避免画线时坐标相减溢出 */
    if ((bw < 3U) || (bh < 3U))
    {
        mod_st7789_fill_rect(x0, y0, 3U, 3U, color);
        return;
    }

    mod_st7789_fill_rect(x0,                     y0,                     bw, 1U, color);
    mod_st7789_fill_rect(x0, (uint16_t)(y0 + bh - 1U), bw, 1U, color);
    mod_st7789_fill_rect(x0,                     y0, 1U, bh, color);
    mod_st7789_fill_rect((uint16_t)(x0 + bw - 1U), y0, 1U, bh, color);
}

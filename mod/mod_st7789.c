#include "bsp_st7789.h"
#include "mod_st7789.h"

/* ============================================================
 * mod_st7789.c  ---  ST7789 驱动层
 *
 * 为什么初始化序列这么长：
 * 2.4 寸 ST7789 模块如果缺少下面这批 电源/VCOM/Gamma 寄存器，
 * 会整屏全黑：
 *   0xB2 0xB7 0xBB 0xC0 0xC2 0xC3 0xC4 0xC6 0xD0 0xE0 0xE1
 * 只发 SWRESET/SLPOUT/COLMOD/DISPON 只能验证接线，出不了正常画面。
 * ============================================================ */

/* 一行像素的字节数：240 * 2 = 480 */
#define ST7789_ROW_BYTES    (ST7789_WIDTH * 2U)

static uint8_t s_row_buf[ST7789_ROW_BYTES];

void mod_st7789_backlight(uint8_t on)
{
    GPIO_PinState level;

    if (on != 0U)
    {
        level = ST7789_BL_ON_LEVEL;
    }
    else
    {
        level = (ST7789_BL_ON_LEVEL == GPIO_PIN_SET) ? GPIO_PIN_RESET : GPIO_PIN_SET;
    }
    HAL_GPIO_WritePin(ST_BLK_GPIO_Port, ST_BLK_Pin, level);
}

/* 设置写入窗口，坐标含端点 */
void mod_st7789_set_window(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
    uint8_t c[4];

    c[0] = (uint8_t)(x1 >> 8); c[1] = (uint8_t)(x1 & 0xFFU);
    c[2] = (uint8_t)(x2 >> 8); c[3] = (uint8_t)(x2 & 0xFFU);
    bsp_st7789_write_cmd_data(0x2AU, c, 4U);        /* CASET */

    c[0] = (uint8_t)(y1 >> 8); c[1] = (uint8_t)(y1 & 0xFFU);
    c[2] = (uint8_t)(y2 >> 8); c[3] = (uint8_t)(y2 & 0xFFU);
    bsp_st7789_write_cmd_data(0x2BU, c, 4U);        /* RASET */
}

/* 完整初始化 */
void mod_st7789_init(void)
{
    uint8_t d1;
    uint8_t d2[2];
    uint8_t d5[5];
    uint8_t d14[14];

    /* 1) SPI 固定 8 位，只初始化这一次 */
    bsp_st7789_spi_init_once();

    /* 2) 空闲电平 */
    bsp_st7789_cs(0U);
    bsp_st7789_dc(1U);
    mod_st7789_backlight(1U);

    /* 3) 硬复位，RST 低至少 10us，这里给 20ms */
    bsp_st7789_reset(0U);
    HAL_Delay(20U);
    bsp_st7789_reset(1U);
    HAL_Delay(120U);

    /* 4) 软复位 */
    bsp_st7789_write_cmd(0x01U);                    /* SWRESET */
    HAL_Delay(150U);

    /* 5) 退出睡眠，这一步之前屏不会显示 */
    bsp_st7789_write_cmd(0x11U);                    /* SLPOUT */
    HAL_Delay(120U);

    /* 6) 方向 + 16 位色 */
    d1 = 0x00U;                                     /* MADCTL 竖屏。
                                                     * 画面上下颠倒改 0xC0，
                                                     * 左右颠倒改 0x60      */
    bsp_st7789_write_cmd_data(0x36U, &d1, 1U);
    d1 = 0x55U;                                     /* COLMOD RGB565 */
    bsp_st7789_write_cmd_data(0x3AU, &d1, 1U);

    /* 7) 电源 / VCOM / 帧率，2.4 寸模块必需 */
    d5[0] = 0x0CU; d5[1] = 0x0CU; d5[2] = 0x00U; d5[3] = 0x33U; d5[4] = 0x33U;
    bsp_st7789_write_cmd_data(0xB2U, d5, 5U);       /* PORCTRL  */

    d1 = 0x35U; bsp_st7789_write_cmd_data(0xB7U, &d1, 1U);      /* GCTRL    */
    d1 = 0x19U; bsp_st7789_write_cmd_data(0xBBU, &d1, 1U);      /* VCOMS    */
    d1 = 0x2CU; bsp_st7789_write_cmd_data(0xC0U, &d1, 1U);      /* LCMCTRL  */
    d1 = 0x01U; bsp_st7789_write_cmd_data(0xC2U, &d1, 1U);      /* VDVVRHEN */
    d1 = 0x12U; bsp_st7789_write_cmd_data(0xC3U, &d1, 1U);      /* VRHS     */
    d1 = 0x20U; bsp_st7789_write_cmd_data(0xC4U, &d1, 1U);      /* VDVS     */
    d1 = 0x0FU; bsp_st7789_write_cmd_data(0xC6U, &d1, 1U);      /* FRCTRL2  */

    d2[0] = 0xA4U; d2[1] = 0xA1U;
    bsp_st7789_write_cmd_data(0xD0U, d2, 2U);       /* PWCTRL1  */

    /* 8) Gamma 校正，正负极性各 14 字节 */
    d14[0]  = 0xD0U; d14[1]  = 0x04U; d14[2]  = 0x0DU; d14[3]  = 0x11U;
    d14[4]  = 0x13U; d14[5]  = 0x2BU; d14[6]  = 0x3FU; d14[7]  = 0x54U;
    d14[8]  = 0x4CU; d14[9]  = 0x18U; d14[10] = 0x0DU; d14[11] = 0x0BU;
    d14[12] = 0x1FU; d14[13] = 0x23U;
    bsp_st7789_write_cmd_data(0xE0U, d14, 14U);     /* PVGAMCTRL */

    d14[0]  = 0xD0U; d14[1]  = 0x04U; d14[2]  = 0x0CU; d14[3]  = 0x11U;
    d14[4]  = 0x13U; d14[5]  = 0x2CU; d14[6]  = 0x3FU; d14[7]  = 0x44U;
    d14[8]  = 0x51U; d14[9]  = 0x2FU; d14[10] = 0x1FU; d14[11] = 0x1FU;
    d14[12] = 0x20U; d14[13] = 0x23U;
    bsp_st7789_write_cmd_data(0xE1U, d14, 14U);     /* NVGAMCTRL */

    /* 9) 开显示。INVOFF：发什么显示什么，黑就是黑 */
    bsp_st7789_write_cmd(0x20U);                    /* INVOFF */
    bsp_st7789_write_cmd(0x13U);                    /* NORON  */
    bsp_st7789_write_cmd(0x29U);                    /* DISPON */
    HAL_Delay(50U);

    /* 10) 清黑，上电时显存内容是随机的 */
    mod_st7789_fill(ST7789_BLACK);
}

/*
 * 矩形填色。
 * 关键点：整个矩形必须在同一个 CS 低电平周期内写完。
 * 如果每行都重新发一次 0x2C，ST7789 会每次都从窗口原点重新开始写，
 * 结果只有最后一行有内容。
 */
void mod_st7789_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    uint16_t x2, y2, i, row;

    if ((x >= ST7789_WIDTH) || (y >= ST7789_HEIGHT) || (w == 0U) || (h == 0U))
    {
        return;
    }
    if ((uint32_t)x + w > ST7789_WIDTH)  { w = (uint16_t)(ST7789_WIDTH  - x); }
    if ((uint32_t)y + h > ST7789_HEIGHT) { h = (uint16_t)(ST7789_HEIGHT - y); }

    x2 = (uint16_t)(x + w - 1U);
    y2 = (uint16_t)(y + h - 1U);

    /* 先按 w 个像素准备好一行数据，高字节在前 */
    for (i = 0U; i < w; i++)
    {
        s_row_buf[i * 2U]      = (uint8_t)(color >> 8);
        s_row_buf[i * 2U + 1U] = (uint8_t)(color & 0xFFU);
    }

    mod_st7789_set_window(x, y, x2, y2);
    bsp_st7789_stream_begin();
    for (row = 0U; row < h; row++)
    {
        bsp_st7789_write_raw(s_row_buf, (uint32_t)w * 2U);
    }
    bsp_st7789_stream_end();
}

void mod_st7789_fill(uint16_t color)
{
    mod_st7789_fill_rect(0U, 0U, ST7789_WIDTH, ST7789_HEIGHT, color);
}

/*
 * 显示一整块 RGB565 图像（高字节在前），摄像头整帧推送就用这个。
 * 地址一定要对齐到窗口，尺寸不能超过屏幕。
 */
void mod_st7789_show_frame(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           const uint8_t *rgb565_be)
{
    if ((rgb565_be == NULL) || (w == 0U) || (h == 0U))
    {
        return;
    }
    if ((uint32_t)x + w > ST7789_WIDTH)  { return; }
    if ((uint32_t)y + h > ST7789_HEIGHT) { return; }

    mod_st7789_set_window(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));
    bsp_st7789_stream_begin();
    bsp_st7789_write_raw(rgb565_be, (uint32_t)w * h * 2U);
    bsp_st7789_stream_end();
}

/*
 * Synthetic 8-colour vertical bars drawn from RAM, NOT from the camera.
 * This is the isolation test we need:
 *   bars are clean and square -> LCD + SPI path is 100% OK, so a bad camera
 *                                picture must come from the camera side
 *                                (wiring / DCMI / sensor format).
 *   bars are skewed or noisy  -> the LCD path itself is broken.
 */
void mod_st7789_show_bars(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    static const uint16_t bars[8] =
    {
        ST7789_WHITE, ST7789_YELLOW, ST7789_CYAN,    ST7789_GREEN,
        ST7789_MAGENTA, ST7789_RED,  ST7789_BLUE,    ST7789_BLACK
    };
    uint16_t i;
    uint16_t row;

    if ((w == 0U) || (h == 0U)) { return; }
    if ((uint32_t)x + w > ST7789_WIDTH)  { return; }
    if ((uint32_t)y + h > ST7789_HEIGHT) { return; }

    for (i = 0U; i < w; i++)
    {
        uint16_t c = bars[(uint16_t)(((uint32_t)i * 8U) / w)];
        s_row_buf[i * 2U]      = (uint8_t)(c >> 8);
        s_row_buf[i * 2U + 1U] = (uint8_t)(c & 0xFFU);
    }

    mod_st7789_set_window(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));
    bsp_st7789_stream_begin();
    for (row = 0U; row < h; row++)
    {
        bsp_st7789_write_raw(s_row_buf, (uint32_t)w * 2U);
    }
    bsp_st7789_stream_end();
}
/* 开机自检：先让背光灭 0.3s 再亮，然后红绿蓝白黑各 1 秒。
 * 看到颜色说明 屏 + 接线 + SPI + 初始化 全部正常。 */
void mod_st7789_boot_test(void)
{
    mod_st7789_backlight(0U);
    HAL_Delay(300U);
    mod_st7789_backlight(1U);
    HAL_Delay(300U);

    mod_st7789_fill(ST7789_RED);    HAL_Delay(1000U);
    mod_st7789_fill(ST7789_GREEN);  HAL_Delay(1000U);
    mod_st7789_fill(ST7789_BLUE);   HAL_Delay(1000U);
    mod_st7789_fill(ST7789_WHITE);  HAL_Delay(1000U);
    mod_st7789_fill(ST7789_BLACK);  HAL_Delay(200U);
}

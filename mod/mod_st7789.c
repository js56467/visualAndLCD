#include "bsp_st7789.h"
#include "mod_st7789.h"

/* ============================================================
 * mod_st7789.c  ---  ST7789 驱动层
 *
 * 本文件负责屏幕本身：分辨率常量、RGB565 颜色宏、完整初始化序列、
 * 显示窗口设置、矩形/全屏填色、RGB565 整帧推送、背光控制。
 * 底层 SPI 收发与 CS/DC/RST 电平操作在 bsp_st7789.c。
 *
 * 初始化前提：SPI2 外设和 CS/DC/RST/BLK 引脚已由 CubeMX 生成的
 * MX_SPI2_Init() / MX_GPIO_Init() 配置好，本文件不再重新初始化 SPI。
 * 注意 mod_st7789_init() 内部用了 HAL_Delay()，必须在 FreeRTOS 调度器
 * 已经启动之后调用（例如放到任务里），不能在 MX_xxx_Init() 阶段调用。
 *
 * 为什么初始化序列这么长：
 * 2.4 寸 ST7789 模块如果缺少下面这批 电源/VCOM/Gamma 寄存器，
 * 会整屏全黑：
 *   0xB2 0xB7 0xBB 0xC0 0xC2 0xC3 0xC4 0xC6 0xD0 0xE0 0xE1
 * 只发 SWRESET/SLPOUT/COLMOD/DISPON 只能验证接线，出不了正常画面。
 * ============================================================ */

/* 一行像素的字节数：240 * 2 = 480（RGB565 每像素 2 字节） */
#define ST7789_ROW_BYTES    (ST7789_WIDTH * 2U)

/* 填色时复用的单行像素缓冲，放在 .bss 里，避免占任务栈。
 * 240 像素 × 2 字节 = 480 字节，任何一次填色只在这里拼一行数据，
 * 然后按行重复发送 h 次。 */
static uint8_t s_row_buf[ST7789_ROW_BYTES];

/* 背光开关：on!=0 点亮，on==0 熄灭。
 * 参数：on  1 = 点亮背光，0 = 熄灭背光；
 * 返回：无。
 * 有效电平由 mod_st7789.h 里的 ST7789_BL_ON_LEVEL 决定（默认高电平点亮）；
 * 若模块是低电平点亮，把该宏改成 GPIO_PIN_RESET 即可。 */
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

/* 设置写入窗口（坐标含端点，x2/y2 必须 >= x1/y1）。
 * 参数：x1, y1  窗口左上角（x 0..239、y 0..319）；
 *       x2, y2  窗口右下角（x 0..239、y 0..319）；
 * 返回：无。
 *   0x2A CASET：列地址范围，参数 x1H x1L x2H x2L
 *   0x2B RASET：行地址范围，参数 y1H y1L y2H y2L
 * 之后 0x2C 写显存时，像素会从 (x1,y1) 开始按行自动递增，
 * 写满 x2-x1+1 列后自动换到下一行，写满整个窗口后回到窗口原点。 */
void mod_st7789_set_window(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
    uint8_t c[4];

    c[0] = (uint8_t)(x1 >> 8); c[1] = (uint8_t)(x1 & 0xFFU);
    c[2] = (uint8_t)(x2 >> 8); c[3] = (uint8_t)(x2 & 0xFFU);
    bsp_st7789_write_cmd_data(0x2AU, c, 4U);        /* CASET：列地址范围 */

    c[0] = (uint8_t)(y1 >> 8); c[1] = (uint8_t)(y1 & 0xFFU);
    c[2] = (uint8_t)(y2 >> 8); c[3] = (uint8_t)(y2 & 0xFFU);
    bsp_st7789_write_cmd_data(0x2BU, c, 4U);        /* RASET：行地址范围 */
}

/* ST7789 完整初始化。
 * 顺序：
 *   1) 空闲电平：CS 释放、DC 数据、背光点亮；
 *   2) 硬复位：RST 低 20ms 再拉高，等 120ms；
 *   3) 软复位 SWRESET(0x01)，等 150ms；
 *   4) 退出睡眠 SLPOUT(0x11)，等 120ms；
 *   5) MADCTL(0x36) 设方向（0x00=竖屏），COLMOD(0x3A) 设 RGB565；
 *   6) 写入电源/VCOM/帧率寄存器（B2/B7/BB/C0/C2/C3/C4/C6/D0），
 *      2.4 寸模块缺这些会全黑；
 *   7) 写入正/负极性 Gamma 表（E0/E1 各 14 字节）；
 *   8) INVOFF(0x20) 不反色、NORON(0x13)、DISPON(0x29) 开显示；
 *   9) 清黑，上电时显存内容随机。
 * 调用前提：CubeMX 已初始化 SPI2 与 GPIO；FreeRTOS 调度器已启动
 * （本函数内部大量 HAL_Delay）。 */
void mod_st7789_init(void)
{
    uint8_t d1;
    uint8_t d2[2];
    uint8_t d5[5];
    uint8_t d14[14];

    /* 1) 空闲电平 */
    bsp_st7789_cs(0U);
    bsp_st7789_dc(1U);
    mod_st7789_backlight(1U);

    /* 2) 硬复位，RST 低至少 10us，这里给 20ms */
    bsp_st7789_reset(0U);
    HAL_Delay(20U);
    bsp_st7789_reset(1U);
    HAL_Delay(120U);

    /* 3) 软复位 */
    bsp_st7789_write_cmd(0x01U);                    /* SWRESET：软件复位 */
    HAL_Delay(150U);

    /* 4) 退出睡眠，这一步之前屏不会显示 */
    bsp_st7789_write_cmd(0x11U);                    /* SLPOUT：退出睡眠 */
    HAL_Delay(120U);

    /* 5) 方向 + 16 位色 */
    d1 = 0x00U;                                     /* MADCTL 竖屏。
                                                     * 画面上下颠倒改 0xC0，
                                                     * 左右颠倒改 0x60      */
    bsp_st7789_write_cmd_data(0x36U, &d1, 1U);
    d1 = 0x55U;                                     /* COLMOD：颜色格式设为 RGB565 */
    bsp_st7789_write_cmd_data(0x3AU, &d1, 1U);

    /* 6) 电源 / VCOM / 帧率，2.4 寸模块必需 */
    d5[0] = 0x0CU; d5[1] = 0x0CU; d5[2] = 0x00U; d5[3] = 0x33U; d5[4] = 0x33U;
    bsp_st7789_write_cmd_data(0xB2U, d5, 5U);       /* PORCTRL：上电/掉电时序控制 */

    d1 = 0x35U; bsp_st7789_write_cmd_data(0xB7U, &d1, 1U);      /* GCTRL：门极驱动电压 */
    d1 = 0x19U; bsp_st7789_write_cmd_data(0xBBU, &d1, 1U);      /* VCOMS：VCOM 电压 */
    d1 = 0x2CU; bsp_st7789_write_cmd_data(0xC0U, &d1, 1U);      /* LCMCTRL：LCM 控制 */
    d1 = 0x01U; bsp_st7789_write_cmd_data(0xC2U, &d1, 1U);      /* VDVVRHEN：VDD/VRH 使能 */
    d1 = 0x12U; bsp_st7789_write_cmd_data(0xC3U, &d1, 1U);      /* VRHS：VRH 电压设置 */
    d1 = 0x20U; bsp_st7789_write_cmd_data(0xC4U, &d1, 1U);      /* VDVS：VDS 电压设置 */
    d1 = 0x0FU; bsp_st7789_write_cmd_data(0xC6U, &d1, 1U);      /* FRCTRL2：帧率控制 */

    d2[0] = 0xA4U; d2[1] = 0xA1U;
    bsp_st7789_write_cmd_data(0xD0U, d2, 2U);       /* PWCTRL1：电源控制 */

    /* 7) Gamma 校正，正负极性各 14 字节 */
    d14[0]  = 0xD0U; d14[1]  = 0x04U; d14[2]  = 0x0DU; d14[3]  = 0x11U;
    d14[4]  = 0x13U; d14[5]  = 0x2BU; d14[6]  = 0x3FU; d14[7]  = 0x54U;
    d14[8]  = 0x4CU; d14[9]  = 0x18U; d14[10] = 0x0DU; d14[11] = 0x0BU;
    d14[12] = 0x1FU; d14[13] = 0x23U;
    bsp_st7789_write_cmd_data(0xE0U, d14, 14U);     /* PVGAMCTRL：正极性 Gamma 校正 */

    d14[0]  = 0xD0U; d14[1]  = 0x04U; d14[2]  = 0x0CU; d14[3]  = 0x11U;
    d14[4]  = 0x13U; d14[5]  = 0x2CU; d14[6]  = 0x3FU; d14[7]  = 0x44U;
    d14[8]  = 0x51U; d14[9]  = 0x2FU; d14[10] = 0x1FU; d14[11] = 0x1FU;
    d14[12] = 0x20U; d14[13] = 0x23U;
    bsp_st7789_write_cmd_data(0xE1U, d14, 14U);     /* NVGAMCTRL：负极性 Gamma 校正 */

    /* 8) 开显示。INVOFF：发什么显示什么，黑就是黑 */
    bsp_st7789_write_cmd(0x20U);                    /* INVOFF：关闭反色显示 */
    bsp_st7789_write_cmd(0x13U);                    /* NORON：正常显示模式 */
    bsp_st7789_write_cmd(0x29U);                    /* DISPON：开启显示 */
    HAL_Delay(50U);

    /* 9) 清黑，上电时显存内容是随机的 */
    mod_st7789_fill(ST7789_BLACK);
}

/*
 * 矩形填色。
 * 参数：x, y  矩形左上角（屏幕坐标）；
 *       w, h  矩形宽高（像素，超出屏幕部分自动裁剪）；
 *       color RGB565 颜色（如 ST7789_RED）；
 * 返回：无。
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

/* 全屏填一种颜色：等价于从 (0,0) 画 240×320 的矩形。
 * 参数：color  RGB565 颜色；返回：无 */
void mod_st7789_fill(uint16_t color)
{
    mod_st7789_fill_rect(0U, 0U, ST7789_WIDTH, ST7789_HEIGHT, color);
}

/*
 * 显示一整块 RGB565 图像（高字节在前），摄像头整帧推送就用这个。
 * 参数：x, y        屏幕左上角坐标；
 *       w, h        图像宽高（像素），(x+w, y+h) 不能超过 240×320；
 *       rgb565_be   图像数据（每像素 2 字节，高字节在前）；
 * 返回：无（越界或空指针时直接返回不画）。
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



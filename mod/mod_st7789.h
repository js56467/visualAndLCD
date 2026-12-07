#ifndef __MOD_ST7789_H
#define __MOD_ST7789_H

#include "main.h"
#include <stdint.h>

/* ============================================================
 * mod_st7789.c  ---  驱动层：屏幕参数、初始化序列、窗口、填色、自检
 * 底层 SPI 操作在 bsp_st7789.c
 *
 * 接线（本工程实际配置）：
 *   SCK   -> PB13   SPI2_SCK
 *   MOSI  -> PC3    SPI2_MOSI
 *   CS    -> GND
 *   DC    -> PC5    ST_DC
 *   RST   -> PB10   CYP_RST
 *   BLK   -> PB1    ST_BLK
 *   MISO  -> 不接
 * ============================================================ */

#define ST7789_WIDTH        240U
#define ST7789_HEIGHT       320U

/* RGB565 常用颜色 */
#define ST7789_BLACK        0x0000U
#define ST7789_WHITE        0xFFFFU
#define ST7789_RED          0xF800U
#define ST7789_GREEN        0x07E0U
#define ST7789_BLUE         0x001FU
#define ST7789_YELLOW       0xFFE0U
#define ST7789_CYAN         0x07FFU
#define ST7789_MAGENTA      0xF81FU
#define ST7789_ORANGE       0xFD20U
#define ST7789_GRAY         0x8410U

/* 背光极性：绝大多数模块高电平点亮。
 * 如果你的屏上电就亮、拉高反而灭，改成 GPIO_PIN_RESET */
#define ST7789_BL_ON_LEVEL  GPIO_PIN_SET

/* 驱动层函数 */
void mod_st7789_init(void);                     /* 复位 + 完整初始化 + 清黑 */
void mod_st7789_backlight(uint8_t on);
void mod_st7789_set_window(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);
void mod_st7789_fill(uint16_t color);           /* 全屏填色 */
void mod_st7789_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void mod_st7789_show_frame(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           const uint8_t *rgb565_be);   /* 显示一整块图像 */
void mod_st7789_boot_test(void);                /* 开机自检：红绿蓝白黑 */
void mod_st7789_show_bars(uint16_t x, uint16_t y, uint16_t w, uint16_t h);

#endif

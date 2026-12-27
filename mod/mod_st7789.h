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
 *   MOSI  -> PB15   SPI2_MOSI
 *   MISO  -> PB14   SPI2_MISO
 *   CS    -> PB12   LCD_CS
 *   DC    -> PC5    ST_DC
 *   RST   -> PB10   CYP_RST
 *   BLK   -> PB1    ST_BLK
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
/* 复位 + 完整初始化 + 清黑。
 * 前提：SPI2 与 GPIO 已由 CubeMX 的 MX_SPI2_Init()/MX_GPIO_Init() 配置；
 * 内部使用 HAL_Delay，必须在 FreeRTOS 调度器启动之后调用。 */
void mod_st7789_init(void);
/* 背光开关。
 * 参数：on 0 = 熄灭，非 0 = 点亮（有效电平见 ST7789_BL_ON_LEVEL）；返回：无 */
void mod_st7789_backlight(uint8_t on);
/* 设置写入窗口（坐标含端点）。
 * 参数：x1, y1 左上角（x 0..239、y 0..319）；x2, y2 右下角（x2>=x1、y2>=y1）；返回：无 */
void mod_st7789_set_window(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);
/* 全屏填色（整个 240×320 区域）。
 * 参数：color RGB565 颜色 */
void mod_st7789_fill(uint16_t color);
/* 矩形填色：左上角 (x,y)，宽 w 高 h，超出屏幕部分自动裁剪。
 * 参数：x, y 左上角坐标；w, h 宽高；color RGB565 颜色 */
void mod_st7789_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
/* 显示一整块 RGB565 图像（每个像素高字节在前），用于摄像头整帧推送；
 * (x,y,w,h) 必须完全落在屏幕范围内，否则直接返回不画。
 * 参数：x, y 屏幕左上角；w, h 宽高；rgb565_be 图像数据 */
void mod_st7789_show_frame(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           const uint8_t *rgb565_be);

#endif

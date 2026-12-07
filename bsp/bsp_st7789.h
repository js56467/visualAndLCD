#ifndef __BSP_ST7789_H
#define __BSP_ST7789_H

#include "main.h"
#include <stdint.h>

/* ============================================================
 * bsp_st7789.c  ---  底层：只管 SPI 和 CS / DC / RST 三个引脚
 * 不带任何屏幕参数，不带初始化序列，不带填色
 * 驱动层请用 mod_st7789.h
 * ============================================================ */

/* SPI 句柄，可改成别的 */
#define ST7789_SPI              hspi2

/* 单次传输超时，单位 ms */
#define ST7789_SPI_TIMEOUT      500U


/* CS：CubeMX 里已经把 PB12 分配成 LCD_CS 了，所以这里启用硬件片选。
 * 如果你的屏没有 CS 脚（硬件直接接地），就把下面两行注释掉，
 * bsp_st7789_cs() 会自动变成空函数。 */
#define ST7789_CS_PORT          LCD_CS_GPIO_Port
#define ST7789_CS_PIN           LCD_CS_Pin

/* DC：命令/数据选择，高=数据 */
#define ST7789_DC_PORT          GPIOC          /* PC5 (CubeMX 里没有 ST_DC 标签了) */
#define ST7789_DC_PIN           GPIO_PIN_5

/* RST：复位，低有效 */
#define ST7789_RST_PORT         CYP_RST_GPIO_Port
#define ST7789_RST_PIN          CYP_RST_Pin

/* 底层函数 */
void    bsp_st7789_cs(uint8_t active);          /* 1=选中(低电平) 0=释放 */
void    bsp_st7789_dc(uint8_t is_data);         /* 1=数据 0=命令 */
void    bsp_st7789_reset(uint8_t level);        /* 1=高 0=低 */
void    bsp_st7789_spi_init_once(void);         /* SPI 固定 8bit，只调一次 */
void    bsp_st7789_write_cmd(uint8_t cmd);      /* 只发命令 */
void    bsp_st7789_write_data(const uint8_t *buf, uint32_t len);
void    bsp_st7789_write_cmd_data(uint8_t cmd, const uint8_t *param, uint16_t param_size);
void    bsp_st7789_write_pixels(const uint8_t *buf, uint32_t len_bytes);  /* 自动补 0x2C */
void    bsp_st7789_write_raw(const uint8_t *buf, uint32_t len_bytes);  /* CS/DC 不动 */
void    bsp_st7789_stream_begin(void);          /* 手动拉 CS + 发 0x2C，进入连续写 */
void    bsp_st7789_stream_end(void);            /* 结束连续写，释放 CS */

#endif

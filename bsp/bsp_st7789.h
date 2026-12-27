#ifndef __BSP_ST7789_H
#define __BSP_ST7789_H

#include "main.h"
#include <stdint.h>

/* ============================================================
 * bsp_st7789.c  ---  底层：只管 SPI 和 CS / DC / RST 三个引脚
 * 不带任何屏幕参数，不带初始化序列，不带填色
 * 驱动层请用 mod_st7789.h
 *
 * 初始化约定：SPI2 外设（8 位模式、SCK=PB13、MISO=PB14、MOSI=PB15）
 * 和 CS=PB12、DC=PC5、RST=PB10、BLK=PB1 都由 CubeMX 生成的
 * MX_SPI2_Init() / MX_GPIO_Init() 配置，本层不做任何外设初始化。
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
#define ST7789_DC_PORT          ST_DC_GPIO_Port
#define ST7789_DC_PIN           ST_DC_Pin

/* RST：复位，低有效 */
#define ST7789_RST_PORT         CYP_RST_GPIO_Port
#define ST7789_RST_PIN          CYP_RST_Pin

/* 底层函数 */
/* 片选控制。参数：active 1=选中(拉低 CS)，0=释放(拉高 CS)；返回：无 */
void    bsp_st7789_cs(uint8_t active);
/* 命令/数据选择。参数：is_data 1=数据(DC 高)，0=命令(DC 低)；返回：无 */
void    bsp_st7789_dc(uint8_t is_data);
/* 复位脚电平。参数：level 1=高(运行)，0=低(复位)；返回：无 */
void    bsp_st7789_reset(uint8_t level);
/* 只发一个命令字节。参数：cmd 命令字节；返回：无 */
void    bsp_st7789_write_cmd(uint8_t cmd);
/* 只发数据。参数：buf 数据缓冲，len 字节数；返回：无 */
void    bsp_st7789_write_data(const uint8_t *buf, uint32_t len);
/* 一条命令+参数在同一 CS 周期内发完。
 * 参数：cmd 命令字节，param 参数缓冲(可 NULL)，param_size 参数字节数；返回：无 */
void    bsp_st7789_write_cmd_data(uint8_t cmd, const uint8_t *param, uint16_t param_size);
/* 写像素流（自动补 0x2C）。参数：buf 像素数据，len_bytes 字节数；返回：无 */
void    bsp_st7789_write_pixels(const uint8_t *buf, uint32_t len_bytes);
/* 只灌字节（CS/DC 不动）。参数：buf 数据，len_bytes 字节数；返回：无 */
void    bsp_st7789_write_raw(const uint8_t *buf, uint32_t len_bytes);
/* 手动拉 CS + 发 0x2C，进入连续写；参数：无；返回：无 */
void    bsp_st7789_stream_begin(void);
/* 结束连续写，释放 CS；参数：无；返回：无 */
void    bsp_st7789_stream_end(void);

#endif

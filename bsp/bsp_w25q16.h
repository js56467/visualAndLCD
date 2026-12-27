#ifndef __BSP_W25Q16_H
#define __BSP_W25Q16_H

#include <stdint.h>

/* W25Q16 SPI1 底层收发（PB3=SCK、PB4=MISO、PB5=MOSI，CS=PA15 由 mod 层控制）。
 * SPI1 外设由 CubeMX 的 MX_SPI1_Init() 初始化，本层不再初始化外设。 */
/* 通过 SPI1 发送 len 个字节（阻塞，超时 100ms）。
 * 参数：cmd 发送缓冲；len 字节数 */
void bsp_w25q16_writereg(uint8_t *cmd, uint16_t len);
/* 通过 SPI1 接收 len 个字节（阻塞，超时 100ms）。
 * 参数：receive_data 接收缓冲；len 字节数 */
void bsp_w25q16_readreg(uint8_t *receive_data, uint16_t len);

#endif

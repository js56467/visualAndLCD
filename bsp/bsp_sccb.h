#ifndef __BSP_SCCB_H
#define __BSP_SCCB_H

#include "main.h"
#include <stdint.h>

/* ============================================================
 * bsp_sccb.c  ---  OV2640 的 SCCB（本质就是 I2C）
 *
 * 本工程用【I2C3】：  PA8 = I2C3_SCL   PC9 = I2C3_SDA
 *   - PA8 在 CubeMX 里被命名为 ov2640_scl
 *   - PC9 在 CubeMX 里被命名为 ov2640_sda
 *   - 两者都是 GPIO_AF4_I2C3 + 开漏输出
 *
 * 注意：PA8 以前是 RCC_MCO_1（给摄像头 XCLK 供 16MHz），
 * 现在 PA8 改成 I2C3_SCL 了，所以 XCLK 不再由 MCU 提供。
 * 如果你的模块板上没有独立晶振，XCLK 必须另找脚出时钟，
 * 否则读 ID 会失败（表现为黄屏）。
 *
 * SCCB 地址：OV2640 7 位地址 0x30，HAL 要传左移后的 0x60。
 * ============================================================ */
#define SCCB_ADDR8          0x60U       /* 0x30 << 1 */
#define SCCB_TIMEOUT        100U

/* 写一个 8 位寄存器。
 * 参数：reg 寄存器地址；val 写入值；
 * 返回：0 = 成功，1 = 连续 SCCB_RETRY 次均失败 */
uint8_t bsp_sccb_write_reg(uint8_t reg, uint8_t val);
/* 读一个 8 位寄存器。
 * 参数：reg 寄存器地址；val 输出指针（1 字节，不能为 NULL）；
 * 返回：0 = 成功，1 = 入参为空或连续 SCCB_RETRY 次均失败 */
uint8_t bsp_sccb_read_reg(uint8_t reg, uint8_t *val);

#endif

#ifndef __MOD_AT24C256_H
#define __MOD_AT24C256_H

/* EEPROM 内部地址分配（AT24C256 共 32768 字节，按页 64 字节组织） */
#define MOTOR1_INIT_POS_ADD 0x0010   /* 电机 1 初始位置/角度保存地址 */
#define MOTOR2_INIT_POS_ADD 0x0020   /* 电机 2 初始位置/角度保存地址 */

/* 写任意长度数据（自动跨页）。
 * 参数：addr 内部起始地址；buffer 待写缓冲；len 字节数；
 * 返回：HAL_OK 成功；HAL_ERROR 失败 */
HAL_StatusTypeDef mod_at24c256_write(uint16_t addr,uint8_t *buffer,uint16_t len);
/* 从 addr 开始读 len 个字节。
 * 参数：addr 内部起始地址；buffer 接收缓冲；len 字节数；
 * 返回：HAL_OK 成功；HAL_ERROR 失败 */
HAL_StatusTypeDef mod_at24c256_readpage(uint16_t addr,uint8_t *buffer,uint16_t len);

#endif


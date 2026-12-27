#ifndef _BSP_AT24C256_H
#define _BSP_AT24C256_H


/* 24C256 的 7 位地址是 0x50，HAL 要传左移一位后的 0xA0 */
#define EEPROM_ADDR            0xA0

/* 一页 64 字节 */
#define EEPROM_PAGE            64

/* 内部写周期最大 5ms，这里给 20ms 的轮询窗口 */
#define EEPROM_READY_TIMEOUT   20

// 函数声明
/* 反复探测器件 ACK 直到内部写周期结束。
 * 参数：无
 * 返回：HAL_OK 就绪；HAL_ERROR 超过 EEPROM_READY_TIMEOUT 未应答 */
HAL_StatusTypeDef bsp_at24c256_waitready(void);
/* 写单个字节：一次事务发 地址高+地址低+数据，再等写周期结束。
 * 参数：addr 内部 16 位地址（0x0000~0x7FFF）；data 写入的字节；
 * 返回：HAL_OK 成功；HAL_ERROR 失败 */
HAL_StatusTypeDef bsp_at24c256_writebyte(uint16_t addr,uint8_t data);
/* 读单个字节：先发 2 字节内部地址，再接收 1 字节数据。
 * 参数：addr 内部 16 位地址；data 输出缓冲（1 字节，不能为 NULL）；
 * 返回：HAL_OK 成功；HAL_ERROR 失败 */
HAL_StatusTypeDef bsp_at24c256_readbyte(uint16_t addr,uint8_t *data);

#endif // _BSP_AT24C256_H

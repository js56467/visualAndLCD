#ifndef _BSP_AT24C256_H
#define _BSP_AT24C256_H


/* 24C256 的 7 位地址是 0x50，HAL 要传左移一位后的 0xA0 */
#define EEPROM_ADDR            0xA0

/* 一页 64 字节 */
#define EEPROM_PAGE            64

/* 内部写周期最大 5ms，这里给 20ms 的轮询窗口 */
#define EEPROM_READY_TIMEOUT   20

// Function prototypes
HAL_StatusTypeDef bsp_at24c256_waitready(void);
HAL_StatusTypeDef bsp_at24c256_writebyte(uint16_t addr,uint8_t data);
HAL_StatusTypeDef bsp_at24c256_readbyte(uint16_t addr,uint8_t *data);

#endif // _BSP_AT24C256_H

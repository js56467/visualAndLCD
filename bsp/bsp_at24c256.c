#include "main.h"
#include "bsp_at24c256.h"
#include "i2c.h"

/* ============================================================
 * bsp_at24c256.c  ---  AT24C256 底层单字节读写 + 忙等待
 *
 * 只做最基本的字节级访问：写字节、读字节、等内部写周期完成。
 * 页写/跨页写等封装在 mod_at24c256.c 里；两者都用 I2C1（PB8/PB9），
 * 器件地址与参数宏在 bsp_at24c256.h（EEPROM_ADDR=0xA0、页 64 字节、
 * 写完成轮询超时 20ms）。I2C1 由 CubeMX 的 MX_I2C1_Init() 初始化，
 * 本文件不做外设初始化。
 * 注意：AT24C256 写周期最长 5ms，写完必须轮询器件是否应答（ACK），
 * 否则紧接着的读/写会失败。
 * ============================================================ */

/* 等 AT24C256 内部写周期结束：反复发器件地址探测是否 ACK。
 * 参数：无
 * 返回：HAL_OK   器件已应答，可以读写；
 *       HAL_ERROR 超过 EEPROM_READY_TIMEOUT（20ms）仍未应答。 */
HAL_StatusTypeDef bsp_at24c256_waitready(void){
    uint16_t t = HAL_GetTick();
    while(HAL_I2C_IsDeviceReady(&hi2c1, EEPROM_ADDR, 1, 5) != HAL_OK){
        if((HAL_GetTick() - t) > EEPROM_READY_TIMEOUT){
            // 超时处理
            return HAL_ERROR;
        }
    }
    return HAL_OK;
}


/* 写一个字节：{地址高, 地址低, 数据} 一次 I2C 事务发出，
 * 然后等内部写周期结束。
 * 参数：addr  内部 16 位地址（0x0000~0x7FFF）；
 *       data  要写入的 1 个字节；
 * 返回：HAL_OK    写入成功；
 *       HAL_ERROR 器件未就绪或 I2C 发送失败。 */
HAL_StatusTypeDef bsp_at24c256_writebyte(uint16_t addr,uint8_t data){

    uint8_t buf[3];
    buf[0] = (uint8_t)(addr >> 8);
    buf[1] = (uint8_t)(addr & 0xFF);
    buf[2] = data;
    if(bsp_at24c256_waitready() != HAL_OK){
        // 超时处理
        return HAL_ERROR;
    }
    if(HAL_I2C_Master_Transmit(&hi2c1, EEPROM_ADDR, buf, 3, 100) == HAL_OK){
        
        return bsp_at24c256_waitready(); //等他真正写完
    }
    return HAL_ERROR;
}


/* 读一个字节：先发 2 字节内部地址（事务），再接收 1 字节数据。
 * 参数：addr  内部 16 位地址（0x0000~0x7FFF）；
 *       data  输出：存放读到的 1 个字节，不能为 NULL；
 * 返回：HAL_OK 时 *data 有效；HAL_ERROR 器件未就绪或 I2C 收发失败。 */
HAL_StatusTypeDef bsp_at24c256_readbyte(uint16_t addr,uint8_t *data){
    uint8_t buf[2];
    buf[0] = (uint8_t)(addr >> 8);
    buf[1] = (uint8_t)(addr & 0xFF);
    if(bsp_at24c256_waitready() != HAL_OK){
        // 超时处理
        return HAL_ERROR;
    }
    if(HAL_I2C_Master_Transmit(&hi2c1, EEPROM_ADDR, buf, 2, 100) == HAL_OK){
        if(HAL_I2C_Master_Receive(&hi2c1, EEPROM_ADDR, data, 1, 100) == HAL_OK){
            return HAL_OK;
        }
    }
    return HAL_ERROR;
}



#include "main.h"
#include "i2c.h"
#include "bsp_at24c256.h"
#include "mod_at24c256.h"

/* ============================================================
 * mod_at24c256.c  ---  AT24C256 EEPROM 读写封装
 *
 * 接口：I2C1（SCL=PB8、SDA=PB9），器件地址 0xA0（bsp_at24c256.h 宏）。
 * 容量 256Kbit = 32768 字节 = 512 页 × 64 字节/页，16 位内部地址；
 * 写操作内部自带 5ms 写周期，每次写完要轮询 waitready 等它忙完。
 * I2C1 外设由 CubeMX 的 MX_I2C1_Init() 初始化，本文件不再初始化外设。
 *
 * 关键坑（之前踩过）：写页时“地址高、地址低、数据……”必须放在
 * 同一次 I2C 事务里发出去；如果地址和数据分两次 Master_Transmit，
 * 第二次数据会被 EEPROM 当成地址，结果就是数据写到别处/读不回来。
 * 所以 bsp/mod 层都要求把地址+数据拼成一个缓冲区一次发送。
 * ============================================================ */

/* 从 addr 开始连续读 len 个字节（先写 2 字节内部地址，再读数据）。
 * 参数：addr    EEPROM 内部起始地址（0x0000~0x7FFF）；
 *       buffer  接收缓冲，长度至少 len，不能为 NULL；
 *       len     读取字节数；
 * 返回：HAL_OK 成功；HAL_ERROR 器件未就绪或 I2C 收发失败。 */
HAL_StatusTypeDef mod_at24c256_readpage(uint16_t addr,uint8_t *buffer,uint16_t len){
    uint8_t buf[2];
    buf[0] = (uint8_t)(addr >> 8);
    buf[1] = (uint8_t)(addr & 0xFF);
    if(bsp_at24c256_waitready() != HAL_OK)         return HAL_ERROR;
    if(HAL_I2C_Master_Transmit(&hi2c1, EEPROM_ADDR, buf, 2, 100) == HAL_OK){
       if(HAL_I2C_Master_Receive(&hi2c1, EEPROM_ADDR, buffer, len, 100) == HAL_OK){
            return HAL_OK;
        }
    }
    return HAL_ERROR;
}

/* 写一页数据（addr 到 addr+len-1 必须在同一页内，len 不超过 64）。
 * 内部把 {地址高, 地址低, 数据...} 拼成一次 I2C 事务发送，写完后
 * 调 bsp_at24c256_waitready() 等 5ms 写周期结束。
 * 参数：addr    EEPROM 内部起始地址；
 *       buffer  待写数据缓冲，不能为 NULL；
 *       len     写入字节数（1~64，且不得跨页）；
 * 返回：HAL_OK 写周期结束；HAL_ERROR 或超时。 */
HAL_StatusTypeDef mod_at24c256_writepage(uint16_t addr,uint8_t *buffer,uint16_t len){
    uint8_t buf[2+len];
    buf[0] = (uint8_t)(addr >> 8);
    buf[1] = (uint8_t)(addr & 0xFF);
    memcpy(&buf[2], buffer, len);
    if(bsp_at24c256_waitready() != HAL_OK)         return HAL_ERROR;
    if(HAL_I2C_Master_Transmit(&hi2c1, EEPROM_ADDR, buf, 2 + len, 100) == HAL_OK){
        return bsp_at24c256_waitready(); //等他真正写完
    }
    return HAL_ERROR;
}

/* 写任意长度数据，自动按 64 字节页边界分页跨页写：
 * 1) 先写当前页剩余空间；2) 后面每页最多写 64 字节；
 * 任一页失败立即返回错误。
 * 参数：addr    EEPROM 内部起始地址；
 *       buffer  待写数据缓冲，不能为 NULL；
 *       len     写入字节数（可跨页）；
 * 返回：HAL_OK 全部写完；HAL_ERROR 中途某页写入失败。
 * 注意：buffer 参数是非 const 的 uint8_t*，传 float/uint8_t 变量地址时
 * 需要显式强制转换（如 (uint8_t *)&angle），长度要等于要写元素的字节数。 */
HAL_StatusTypeDef mod_at24c256_write(uint16_t addr,uint8_t *buffer,uint16_t len){
    uint16_t page_offset = addr % EEPROM_PAGE; //当前页偏移
    uint16_t page_remain = EEPROM_PAGE - page_offset; //当前页剩余空间
    HAL_StatusTypeDef status;

    if(len <= page_remain){
        //数据长度小于等于当前页剩余空间，直接写入
        status = mod_at24c256_writepage(addr, buffer, len);
        return status;
    } 
    else 
    {
        //先写入当前页剩余空间
        status = mod_at24c256_writepage(addr, buffer, page_remain);
        if(status != HAL_OK) 
        return status;

        //更新地址和缓冲区指针
        addr += page_remain;
        buffer += page_remain;
        len -= page_remain;

        //写入剩余数据，每次写入一页
        while(len > 0){
            uint16_t write_len = (len > EEPROM_PAGE) ? EEPROM_PAGE : len;
            status = mod_at24c256_writepage(addr, buffer, write_len);
            if(status != HAL_OK) return status;

            addr += write_len;
            buffer += write_len;
            len -= write_len;
        }
    }

    return HAL_OK;
}

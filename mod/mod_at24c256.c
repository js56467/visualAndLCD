#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"
#include "i2c.h"
#include "bsp_at24c256.h"
#include "mod_at24c256.h"
#include "mod_oled.h"

extern const OLED_Font font_8x16;

//读数据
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

//写数据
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

//写数据自动跨页...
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

void at24c256_test(void *params){
    uint8_t tx_data[4]={9,8,7,6};
    uint8_t rx_data[4]={0};
    if(mod_at24c256_write(0x0000,tx_data,4)!=HAL_OK){
	printf("write_ERROR\r\n");
	}else{
	printf("write_OK\r\n");
	}
    if(mod_at24c256_readpage(0x0000,rx_data,4)!=HAL_OK){
	printf("read_error\r\n");
	}
	
    for(uint8_t i=0; i<4; i++){
    OLED_ShowNum(8*i, 0, rx_data[i], &font_8x16);
    }

	while(1){


	}

}

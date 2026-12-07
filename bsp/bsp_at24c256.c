#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"
#include "bsp_at24c256.h"
#include "i2c.h"

//等at24c256写完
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



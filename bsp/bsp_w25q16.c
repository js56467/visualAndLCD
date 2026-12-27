#include "main.h"
#include "spi.h"
#include "bsp_w25q16.h"

/*
 * W25Q16（2MB，片上 SPI1：PB3=SCK / PB4=MISO / PB5=MOSI，CS=PA15）
 * 底层只管收发字节，片选和命令由 mod 层处理。
 */

/* 通过 SPI1 发送 len 个字节（阻塞，超时 100ms）。
 * 参数：cmd  待发送缓冲（可以是命令字节，也可以是命令+数据的组合）；
 *       len  字节数（cmd 为 NULL 或 len 为 0 时直接返回）。 */
void bsp_w25q16_writereg(uint8_t *cmd, uint16_t len)
{
    if ((cmd == NULL) || (len == 0U))
    {
        return;
    }
    (void)HAL_SPI_Transmit(&hspi1, cmd, len, 100);
}

/* 通过 SPI1 接收 len 个字节（阻塞，超时 100ms）。
 * 参数：receive_data  接收缓冲（不能为 NULL）；
 *       len           字节数（为 0 时直接返回）。 */
void bsp_w25q16_readreg(uint8_t *receive_data, uint16_t len)
{
    if ((receive_data == NULL) || (len == 0U))
    {
        return;
    }
    (void)HAL_SPI_Receive(&hspi1, receive_data, len, 100);
}

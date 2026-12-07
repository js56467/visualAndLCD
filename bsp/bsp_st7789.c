#include "spi.h"
#include "bsp_st7789.h"

/* ============================================================
 * bsp_st7789.c  ---  ST7789 底层总线操作
 * 只做：CS/DC/RST 电平、SPI 收发、命令/数据/像素流
 * 不含任何屏幕参数和初始化序列
 * ============================================================ */

/* CS 控制。写了 CS 引脚就真的去拉，没写就什么都不做（硬件上 CS 接 GND） */
void bsp_st7789_cs(uint8_t active)
{
#ifdef ST7789_CS_PORT
    HAL_GPIO_WritePin(ST7789_CS_PORT, ST7789_CS_PIN,
                      active ? GPIO_PIN_RESET : GPIO_PIN_SET);
#else
    (void)active;
#endif
}

/* DC 控制：高电平=数据，低电平=命令 */
void bsp_st7789_dc(uint8_t is_data)
{
    HAL_GPIO_WritePin(ST7789_DC_PORT, ST7789_DC_PIN,
                      is_data ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* RST 控制：低电平复位，高电平正常工作 */
void bsp_st7789_reset(uint8_t level)
{
    HAL_GPIO_WritePin(ST7789_RST_PORT, ST7789_RST_PIN,
                      level ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/*
 * SPI 必须是 8 位模式，而且只能初始化一次。
 * 每次传数据都重新 Init 会把 SPI 状态机搞乱，这是之前花屏的原因之一。
 */
void bsp_st7789_spi_init_once(void)
{
    ST7789_SPI.Init.DataSize = SPI_DATASIZE_8BIT;
    /* 42MHz/PSC: try ST7789_SPI_PRESCALER in bsp_st7789.h. Slower = safer on
       long jumper wires. CubeMX regeneration cannot undo this. */
#ifdef ST7789_SPI_PRESCALER
    ST7789_SPI.Init.BaudRatePrescaler = ST7789_SPI_PRESCALER;
#endif
    (void)HAL_SPI_Init(&ST7789_SPI);
}

/* 只发一个命令字节，CS 低 - DC 低 - 发字节 - CS 高 */
void bsp_st7789_write_cmd(uint8_t cmd)
{
    bsp_st7789_cs(1U);
    bsp_st7789_dc(0U);
    (void)HAL_SPI_Transmit(&ST7789_SPI, &cmd, 1U, ST7789_SPI_TIMEOUT);
    bsp_st7789_cs(0U);
}

/* 只发数据，DC 保持高 */
void bsp_st7789_write_data(const uint8_t *buf, uint32_t len)
{
    if ((buf == NULL) || (len == 0U))
    {
        return;
    }
    bsp_st7789_cs(1U);
    bsp_st7789_dc(1U);
    while (len > 0U)
    {
        uint16_t n = (len > 0xFFFFU) ? 0xFFFFU : (uint16_t)len;
        (void)HAL_SPI_Transmit(&ST7789_SPI, (uint8_t *)buf, n, ST7789_SPI_TIMEOUT);
        buf += n;
        len -= n;
    }
    bsp_st7789_cs(0U);
}

/*
 * 一条命令和它的参数必须在同一个 CS 低电平周期内发完。
 * 这是 ST7789 的硬性要求，拆成两次会丢参数。
 */
void bsp_st7789_write_cmd_data(uint8_t cmd, const uint8_t *param, uint16_t param_size)
{
    bsp_st7789_cs(1U);
    bsp_st7789_dc(0U);
    (void)HAL_SPI_Transmit(&ST7789_SPI, &cmd, 1U, ST7789_SPI_TIMEOUT);

    if ((param != NULL) && (param_size > 0U))
    {
        bsp_st7789_dc(1U);
        (void)HAL_SPI_Transmit(&ST7789_SPI, (uint8_t *)param, param_size, ST7789_SPI_TIMEOUT);
    }
    bsp_st7789_cs(0U);
}

/*
 * 一次性写一堆像素：自动发 0x2C 再发数据，适合摄像头整帧推送
 */
void bsp_st7789_write_pixels(const uint8_t *buf, uint32_t len_bytes)
{
    if ((buf == NULL) || (len_bytes == 0U))
    {
        return;
    }
    bsp_st7789_stream_begin();
    bsp_st7789_write_raw(buf, len_bytes);
    bsp_st7789_stream_end();
}

/*
 * Push bytes out WITHOUT touching CS / DC and WITHOUT sending 0x2C.
 * Use it only between bsp_st7789_stream_begin() and bsp_st7789_stream_end().
 * Sending 0x2C again in the middle of a window makes the ST7789 restart from
 * the window origin, which is the classic cause of skewed / duplicated rows.
 */
void bsp_st7789_write_raw(const uint8_t *buf, uint32_t len_bytes)
{
    if ((buf == NULL) || (len_bytes == 0U))
    {
        return;
    }
    while (len_bytes > 0U)
    {
        uint16_t n = (len_bytes > 0xFFFFU) ? 0xFFFFU : (uint16_t)len_bytes;
        (void)HAL_SPI_Transmit(&ST7789_SPI, (uint8_t *)buf, n, ST7789_SPI_TIMEOUT);
        buf += n;
        len_bytes -= n;
    }
}

/*
 * 连续写模式：CS 一直保持低，DC 高，先发 0x2C 进入写显存。
 * 之后可以反复调 bsp_st7789_write_data 之外的地方直接发 SPI，
 * 直到 bsp_st7789_stream_end。
 * 填色块必须用这一套，否则每发一次 0x2C 都会从头开始写。
 */
void bsp_st7789_stream_begin(void)
{
    uint8_t cmd = 0x2CU;    /* RAMWR */
    bsp_st7789_cs(1U);
    bsp_st7789_dc(0U);
    (void)HAL_SPI_Transmit(&ST7789_SPI, &cmd, 1U, ST7789_SPI_TIMEOUT);
    bsp_st7789_dc(1U);
}

void bsp_st7789_stream_end(void)
{
    bsp_st7789_cs(0U);
}

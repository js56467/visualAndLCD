#include "spi.h"
#include "bsp_st7789.h"

/* ============================================================
 * bsp_st7789.c  ---  ST7789 底层总线操作
 *
 * 本文件只做四件事：
 *   1) 控制 CS / DC / RST 三个 GPIO 的电平；
 *   2) 通过 HAL_SPI_Transmit 收发字节；
 *   3) 封装“只发命令”“只发数据”“命令+参数在同一 CS 周期发完”；
 *   4) 封装 RGB565 像素流的连续写（0x2C RAMWR）。
 *
 * 设计约定：
 *   - SPI2 外设（PB13=SCK / PB14=MISO / PB15=MOSI，8 位、主机模式）
 *     和三个控制脚已经在 CubeMX 生成的 MX_SPI2_Init() / MX_GPIO_Init()
 *     里配置好了，本层不再执行任何 HAL_SPI_Init / GPIO_Init。
 *   - 屏幕参数（分辨率、初始化寄存器、Gamma 等）放在 mod_st7789.c。
 *   - 所有 SPI 传输超时统一用 ST7789_SPI_TIMEOUT（单位 ms）。
 *
 * 为什么要“连续写”：
 *   ST7789 的显存写入命令 0x2C 每发一次，写指针就会跳回窗口原点。
 *   所以画一整块区域时必须 CS 一直拉低、只发一次 0x2C，
 *   之后连续灌像素，最后再释放 CS；否则只会留下最后一行内容。
 * ============================================================ */

/* CS 控制：active=1 时选中屏幕（CS 低电平），active=0 释放（高电平）。
 * 参数：active  1 = 选中（拉低 CS）；0 = 释放（拉高 CS）。
 * 如果硬件上屏的 CS 直接接地（没有接 MCU 引脚），可以把 bsp_st7789.h
 * 里的 ST7789_CS_PORT / ST7789_CS_PIN 注释掉，函数会自动变成空操作。 */
void bsp_st7789_cs(uint8_t active)
{
#ifdef ST7789_CS_PORT
    HAL_GPIO_WritePin(ST7789_CS_PORT, ST7789_CS_PIN,
                      active ? GPIO_PIN_RESET : GPIO_PIN_SET);
#else
    (void)active;
#endif
}

/* DC 控制：高电平=数据（写显存/参数），低电平=命令（寄存器号）。
 * 参数：is_data  1 = 数据（DC 拉高）；0 = 命令（DC 拉低）。
 * 本工程 DC 接 PC5，CubeMX 里命名为 ST_DC。 */
void bsp_st7789_dc(uint8_t is_data)
{
    HAL_GPIO_WritePin(ST7789_DC_PORT, ST7789_DC_PIN,
                      is_data ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* RST 控制：低有效复位，高电平正常工作。
 * 参数：level  1 = 拉高（正常运行）；0 = 拉低（复位）。
 * 本工程 RST 接 PB10，CubeMX 里命名为 CYP_RST。 */
void bsp_st7789_reset(uint8_t level)
{
    HAL_GPIO_WritePin(ST7789_RST_PORT, ST7789_RST_PIN,
                      level ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* 只发一个命令字节：CS 低 -> DC 低 -> 发命令 -> CS 高。
 * 参数：cmd  命令字节（如 0x01 SWRESET、0x11 SLPOUT、0x29 DISPON）。
 * 只用于不带参数的简单命令。 */
void bsp_st7789_write_cmd(uint8_t cmd)
{
    bsp_st7789_cs(1U);
    bsp_st7789_dc(0U);
    (void)HAL_SPI_Transmit(&ST7789_SPI, &cmd, 1U, ST7789_SPI_TIMEOUT);
    bsp_st7789_cs(0U);
}

/* 只发数据（DC 保持高），整段数据在一次 CS 低电平周期内发完。
 * 参数：buf  数据缓冲指针；
 *       len  要发送的字节数（> 0xFFFF 时自动分段，buf/len 为 0 时直接返回）。 */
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
 * 如果“发命令”和“发参数”拆成两次 CS 周期，
 * ST7789 会把后面的参数当成新的命令字节，导致寄存器配置丢失。
 * 参数：cmd        命令字节；
 *       param      参数缓冲指针，param 为 NULL 或 param_size 为 0 时等价于
 *                  bsp_st7789_write_cmd()；
 *       param_size 参数字节数。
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
 * 一次性写一堆像素：先 stream_begin()（发 0x2C），
 * 再 write_raw() 连续发数据，最后 stream_end() 释放 CS。
 * 调用前窗口必须已经用 mod_st7789_set_window() 设好。
 * 参数：buf        RGB565 像素数据（高字节在前）；
 *       len_bytes  数据字节数（= 像素数 × 2，buf/len_bytes 为 0 时直接返回）。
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
 * 只往 SPI 灌字节，不碰 CS/DC，也不发 0x2C。
 * 必须在 bsp_st7789_stream_begin() 与 bsp_st7789_stream_end() 之间调用。
 * 如果在窗口写到一半时又发一次 0x2C，ST7789 会把写指针重置到窗口原点，
 * 这正是“画面错位/重复行”的经典原因，所以单独拆出这个函数。
 * 参数：buf        要发送的字节缓冲；
 *       len_bytes  要发送的字节数（> 0xFFFF 时自动分段，buf/len_bytes 为 0 时直接返回）。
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
 * 连续写模式开始：
 *   1) CS 拉低，选中屏幕；
 *   2) DC 拉低，发 0x2C（RAMWR，开始写显存）；
 *   3) DC 拉高，接下来的字节都被当成像素数据。
 * 之后调用 bsp_st7789_write_raw() 灌入 w*h*2 字节 RGB565，
 * 最后必须调用 bsp_st7789_stream_end() 释放 CS。
 * 填色块和推摄像头整帧都用这一套；
 * 否则每发一次 0x2C 都从窗口原点重新开始写，只有最后一行有内容。
 */
void bsp_st7789_stream_begin(void)
{
    uint8_t cmd = 0x2CU;    /* RAMWR：写显存 */
    bsp_st7789_cs(1U);
    bsp_st7789_dc(0U);
    (void)HAL_SPI_Transmit(&ST7789_SPI, &cmd, 1U, ST7789_SPI_TIMEOUT);
    bsp_st7789_dc(1U);
}

/* 连续写模式结束：CS 拉高释放屏幕，结束本次显存写入。 */
void bsp_st7789_stream_end(void)
{
    bsp_st7789_cs(0U);
}

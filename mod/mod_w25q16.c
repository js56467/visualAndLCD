#include "main.h"
#include "bsp_w25q16.h"
#include "mod_w25q16.h"

/*
 * 开发板内部 W25Q16（16Mbit = 2MB）
 * SPI1：PB3=SCK，PB4=MISO，PB5=MOSI；CS=PA15（低有效）
 * 页 256B / 扇区 4KB / 块 64KB，地址 0x000000 ~ 0x1FFFFF
 */

/* 地址范围检查。
 * 参数：addr 起始地址；len 字节长度；
 * 返回：1 = 区间 [addr, addr+len) 完全落在 0..2MB-1 内且 len>0，合法；
 *       0 = 非法或越界。 */
static uint8_t mod_w25q16_addr_ok(uint32_t addr, uint32_t len)
{
    if (len == 0U)
    {
        return 0U;
    }
    if ((addr >= W25Q_TOTAL_SIZE) || (len > (W25Q_TOTAL_SIZE - addr)))
    {
        return 0U;
    }
    return 1U;
}

/* 发 3 字节地址（高字节在前）。
 * 参数：addr 24 位地址；返回：无 */
static void mod_w25q16_send_addr3(uint32_t addr)
{
    uint8_t h_d = (uint8_t)((addr >> 16) & 0xFFU);
    uint8_t m_d = (uint8_t)((addr >> 8) & 0xFFU);
    uint8_t l_d = (uint8_t)(addr & 0xFFU);
    bsp_w25q16_writereg(&h_d, 1);
    bsp_w25q16_writereg(&m_d, 1);
    bsp_w25q16_writereg(&l_d, 1);
}

// 写使能
// 参数：无；返回：无。每次页编程/擦除前都要先发一次。
void mod_w25q16_write_enable(void)
{
    uint8_t cmd = W25Q_CMD_WRITE_EN;
    bsp_w25q16_CS_LOW();
    bsp_w25q16_writereg(&cmd, 1);
    bsp_w25q16_CS_HIGH();
}

// 读取状态寄存器值
// 参数：无；返回：状态寄存器 1（SR1）字节，bit0 为 BUSY。
uint8_t mod_w25q16_read_status(void)
{
    uint8_t cmd = W25Q_CMD_READ_SR1;
    uint8_t sta = 0xFFU;
    bsp_w25q16_CS_LOW();
    bsp_w25q16_writereg(&cmd, 1);
    bsp_w25q16_readreg(&sta, 1);
    bsp_w25q16_CS_HIGH();
    return sta;
}

// 等待忙（带超时，避免总线异常时死等）
// 参数：无；返回：0 = 芯片空闲，1 = 超时（轮询 50 万次仍未结束）。
uint8_t mod_w25q16_wait_busy(void)
{
    uint32_t timeout = 0U;
    while ((mod_w25q16_read_status() & 0x01U) != 0U)
    {
        timeout++;
        if (timeout > 500000U)
        {
            return 1U;   /* 超时 */
        }
    }
    return 0U;
}

// 读 JEDEC ID：W25Q16 应返回 0xEF4015
// 参数：无；返回：24 位 JEDEC ID（0xEF4015 表示 Winbond W25Q16）。
uint32_t mod_w25q16_read_id(void)
{
    uint8_t cmd = W25Q_CMD_READ_ID;
    uint8_t id[3] = {0U, 0U, 0U};
    bsp_w25q16_CS_LOW();
    bsp_w25q16_writereg(&cmd, 1);
    bsp_w25q16_readreg(id, 3);
    bsp_w25q16_CS_HIGH();
    return ((uint32_t)id[0] << 16) | ((uint32_t)id[1] << 8) | (uint32_t)id[2];
}

// 扇区擦除（4KB）
// 参数：erase_addr 目标扇区内任意地址（4KB 对齐）；越界则直接返回；
// 返回：无（内部等芯片空闲）。
void mod_w25q16_sector_erase(uint32_t erase_addr)
{
    uint8_t cmd = W25Q_CMD_SE;
    if (!mod_w25q16_addr_ok(erase_addr, W25Q_SECTOR_SIZE))
    {
        return;
    }
    mod_w25q16_write_enable();
    bsp_w25q16_CS_LOW();
    bsp_w25q16_writereg(&cmd, 1);
    mod_w25q16_send_addr3(erase_addr);
    bsp_w25q16_CS_HIGH();
    (void)mod_w25q16_wait_busy();
}

// 块擦除（64KB）
// 参数：erase_addr 目标块内任意地址（64KB 对齐）；越界则直接返回；
// 返回：无（内部等芯片空闲）。
void mod_w25q16_block_erase_64k(uint32_t erase_addr)
{
    uint8_t cmd = W25Q_CMD_BE_64K;
    if (!mod_w25q16_addr_ok(erase_addr, W25Q_BLOCK64_SIZE))
    {
        return;
    }
    mod_w25q16_write_enable();
    bsp_w25q16_CS_LOW();
    bsp_w25q16_writereg(&cmd, 1);
    mod_w25q16_send_addr3(erase_addr);
    bsp_w25q16_CS_HIGH();
    (void)mod_w25q16_wait_busy();
}

// 整片擦除
// 参数：无；返回：无（2MB 全变 0xFF，耗时较长，内部等芯片空闲）。
void mod_w25q16_chip_erase(void)
{
    uint8_t cmd = W25Q_CMD_CHIP_ERASE;
    mod_w25q16_write_enable();
    bsp_w25q16_CS_LOW();
    bsp_w25q16_writereg(&cmd, 1);
    bsp_w25q16_CS_HIGH();
    (void)mod_w25q16_wait_busy();
}

// 页编程（最多一页 256 字节）
// 参数：write_addr 起始地址（页内偏移）；data 数据指针（不能为 NULL）；
//       len 字节数（超过当前页剩余会自动截断到页尾）；
// 返回：无（内部等芯片空闲）。
void mod_w25q16_page_program(uint32_t write_addr, uint8_t *data, uint16_t len)
{
    uint8_t cmd = W25Q_CMD_PP;
    uint16_t page_remain;

    if ((data == NULL) || (len == 0U))
    {
        return;
    }
    if (!mod_w25q16_addr_ok(write_addr, len))
    {
        return;
    }

    /* 跨页的写入由 mod_w25q16_write 拆好，这里最多写满当前页 */
    page_remain = (uint16_t)(W25Q_PAGE_SIZE - (write_addr % W25Q_PAGE_SIZE));
    if (len > page_remain)
    {
        len = page_remain;
    }

    mod_w25q16_write_enable();
    bsp_w25q16_CS_LOW();
    bsp_w25q16_writereg(&cmd, 1);
    mod_w25q16_send_addr3(write_addr);
    bsp_w25q16_writereg(data, len);
    bsp_w25q16_CS_HIGH();
    (void)mod_w25q16_wait_busy();
}

// 页编程任意长度（自动按页拆分）
// 参数：write_addr 起始地址；data 数据指针（不能为 NULL）；len 字节数；
// 返回：无（每页写完后等芯片空闲；写入前目标区域须已擦除）。
void mod_w25q16_write(uint32_t write_addr, uint8_t *data, uint16_t len)
{
    uint16_t page_remain;

    if ((data == NULL) || (len == 0U))
    {
        return;
    }
    if (!mod_w25q16_addr_ok(write_addr, len))
    {
        return;
    }

    page_remain = (uint16_t)(W25Q_PAGE_SIZE - (write_addr % W25Q_PAGE_SIZE));
    if (len <= page_remain)
    {
        mod_w25q16_page_program(write_addr, data, len);
        return;
    }

    mod_w25q16_page_program(write_addr, data, page_remain);
    write_addr += page_remain;
    data += page_remain;
    len -= page_remain;

    while (len >= W25Q_PAGE_SIZE)
    {
        mod_w25q16_page_program(write_addr, data, W25Q_PAGE_SIZE);
        write_addr += W25Q_PAGE_SIZE;
        data += W25Q_PAGE_SIZE;
        len -= W25Q_PAGE_SIZE;
    }
    if (len > 0U)
    {
        mod_w25q16_page_program(write_addr, data, len);
    }
}

// 读数据
// 参数：read_addr 起始地址；data 接收缓冲（不能为 NULL）；len 字节数；
// 返回：无（越界或参数非法时直接返回）。
void mod_w25q16_read(uint32_t read_addr, uint8_t *data, uint16_t len)
{
    uint8_t cmd = W25Q_CMD_READ;
    if ((data == NULL) || (len == 0U))
    {
        return;
    }
    if (!mod_w25q16_addr_ok(read_addr, len))
    {
        return;
    }
    bsp_w25q16_CS_LOW();
    bsp_w25q16_writereg(&cmd, 1);
    mod_w25q16_send_addr3(read_addr);
    bsp_w25q16_readreg(data, len);
    bsp_w25q16_CS_HIGH();
}

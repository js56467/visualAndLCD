#ifndef __MOD_W25Q16_H
#define __MOD_W25Q16_H

#include "main.h"
#include "bsp_w25q16.h"

/* 开发板内部 W25Q16，CS = PA15（引脚宏在 main.h 里） */
#define bsp_w25q16_CS_LOW()   HAL_GPIO_WritePin(W25Q_CS_GPIO_Port, W25Q_CS_Pin, GPIO_PIN_RESET)
#define bsp_w25q16_CS_HIGH()  HAL_GPIO_WritePin(W25Q_CS_GPIO_Port, W25Q_CS_Pin, GPIO_PIN_SET)

/* ===== 容量与粒度（W25Q16 = 16Mbit = 2MB） ===== */
#define W25Q_PAGE_SIZE          256u
#define W25Q_SECTOR_SIZE        4096u
#define W25Q_BLOCK64_SIZE       65536u
#define W25Q_TOTAL_SIZE         (2u * 1024u * 1024u)

/* ===== 指令码（W25Q16 用 3 字节地址版） ===== */
#define W25Q_CMD_WRITE_EN       0x06
#define W25Q_CMD_READ_SR1       0x05
#define W25Q_CMD_READ_ID        0x9F
#define W25Q_CMD_READ           0x03    /* 3 字节地址读数据 */
#define W25Q_CMD_PP             0x02    /* 3 字节地址页编程 */
#define W25Q_CMD_SE             0x20    /* 3 字节地址 4KB 扇区擦 */
#define W25Q_CMD_BE_64K         0xD8    /* 3 字节地址 64KB 块擦 */
#define W25Q_CMD_CHIP_ERASE     0xC7

/* JEDEC ID：Winbond W25Q16 = 0xEF4015（0xEF=Winbond，0x40=SPI NOR，0x15=16Mbit） */
#define W25Q16_JEDEC_ID         0xEF4015UL

/* 发写使能命令（0x06），每次页编程/擦除前都要调用
 * 参数：无；返回：无 */
void mod_w25q16_write_enable(void);
/* 读状态寄存器 1（含 BUSY 位）
 * 参数：无；返回：SR1 字节 */
uint8_t mod_w25q16_read_status(void);
/* 轮询 BUSY 位直到芯片空闲
 * 参数：无；返回：0 = 空闲，1 = 超时 */
uint8_t mod_w25q16_wait_busy(void);
/* 读 JEDEC ID：W25Q16 正常返回 0xEF4015（0xEF=Winbond）
 * 参数：无；返回：24 位 JEDEC ID */
uint32_t mod_w25q16_read_id(void);
/* 擦除包含 erase_addr 的 4KB 扇区（擦除后全 0xFF）
 * 参数：erase_addr 目标扇区内任意地址；返回：无 */
void mod_w25q16_sector_erase(uint32_t erase_addr);
/* 擦除包含 erase_addr 的 64KB 块（擦除后全 0xFF）
 * 参数：erase_addr 目标块内任意地址；返回：无 */
void mod_w25q16_block_erase_64k(uint32_t erase_addr);
/* 整片擦除（2MB 全部变 0xFF，耗时较长）
 * 参数：无；返回：无 */
void mod_w25q16_chip_erase(void);
/* 页编程：一次最多 256 字节，跨页需调用方拆分
 * 参数：write_addr 起始地址；data 数据指针；len 字节数（超页尾会截断）；
 * 返回：无 */
void mod_w25q16_page_program(uint32_t write_addr, uint8_t *data, uint16_t len);
/* 写任意长度数据（内部自动按页拆分并等待每次写完成）
 * 参数：write_addr 起始地址；data 数据指针；len 字节数；返回：无 */
void mod_w25q16_write(uint32_t write_addr, uint8_t *data, uint16_t len);
/* 从 read_addr 读 len 字节数据
 * 参数：read_addr 起始地址；data 接收缓冲；len 字节数；返回：无 */
void mod_w25q16_read(uint32_t read_addr, uint8_t *data, uint16_t len);

#endif

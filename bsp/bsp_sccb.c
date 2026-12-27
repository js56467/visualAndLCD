#include "i2c.h"
#include "bsp_sccb.h"

/* ============================================================
 * bsp_sccb.c  ---  SCCB 底层读写（纯 HAL，不做任何引脚配置）
 *
 * 引脚 PA8(I2C3_SCL) / PC9(I2C3_SDA) 完全由 CubeMX 生成的
 * HAL_I2C_MspInit() 负责，本文件不碰 GPIO，也不改 I2C3 参数。
 *
 * SCCB 和 I2C 的区别只有一点：SCCB 没有"重复起始"。但 HAL 的
 * Mem_Write / Mem_Read 内部就是
 *   写：START + 地址 + 寄存器 + 数据 + STOP
 *   读：START + 地址 + 寄存器 + STOP，
 *       START + 地址|1 + 读一字节 + NACK + STOP
 * 正好和 SCCB 的实际波形一致，所以能直接用。
 * ============================================================ */

extern I2C_HandleTypeDef hi2c3;

#define SCCB_RETRY      3U

/* 一次 NAK 之后 HAL 的 hi2c3.State 可能停在 BUSY，
   用 DeInit + MX_I2C3_Init() 复位外设状态。 */
static void sccb_device_reset(void)
{
    (void)HAL_I2C_DeInit(&hi2c3);
    MX_I2C3_Init();
}

/* 写一个 8 位寄存器，失败时最多重试 SCCB_RETRY 次（每次重试前复位 I2C3）。
 * 参数：reg 寄存器地址（8 位）；val 要写入的值；
 * 返回：0 = 成功；1 = 全部重试后仍失败。 */
uint8_t bsp_sccb_write_reg(uint8_t reg, uint8_t val)
{
    uint32_t i;

    for (i = 0U; i < SCCB_RETRY; i++)
    {
        if (HAL_I2C_Mem_Write(&hi2c3, SCCB_ADDR8, reg,
                              I2C_MEMADD_SIZE_8BIT, &val, 1U,
                              SCCB_TIMEOUT) == HAL_OK)
        {
            return 0U;
        }
        sccb_device_reset();
    }
    return 1U;
}

/* 读一个 8 位寄存器，失败时最多重试 SCCB_RETRY 次（每次重试前复位 I2C3）。
 * 参数：reg 寄存器地址（8 位）；val 输出指针，存放读到的 1 字节（不能为 NULL）；
 * 返回：0 = 成功；1 = 入参为空或全部重试后仍失败。 */
uint8_t bsp_sccb_read_reg(uint8_t reg, uint8_t *val)
{
    uint32_t i;

    if (val == NULL)
    {
        return 1U;
    }

    for (i = 0U; i < SCCB_RETRY; i++)
    {
        if (HAL_I2C_Mem_Read(&hi2c3, SCCB_ADDR8, reg,
                             I2C_MEMADD_SIZE_8BIT, val, 1U,
                             SCCB_TIMEOUT) == HAL_OK)
        {
            return 0U;
        }
        sccb_device_reset();
    }
    return 1U;
}

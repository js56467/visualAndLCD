#include "i2c.h"
#include "bsp_sccb.h"

/* ============================================================
 * bsp_sccb.c  ---  SCCB 底层读写（纯 HAL，不做任何引脚配置）
 *
 * 引脚 PA8(I2C3_SCL) / PC9(I2C3_SDA) 的正常配置由 CubeMX 生成的
 * HAL_I2C_MspInit() 负责，本文件不配置引脚。唯一例外是总线上
 * 出错后的"总线恢复"：从机把 SDA 拉低不放时，临时把这两个脚当
 * 开漏 GPIO 发 9 个 SCL 脉冲 + STOP 解锁，随后 MX_I2C3_Init()
 * 会按 CubeMX 配置重新把它们切回 I2C3。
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

/* 总线恢复：SDA 被从机拉低时 I2C 外设会一直 BUSY、后续访问全超时。
 * 做法：先 DeInit 让出引脚，把 PA8(SCL)/PC9(SDA) 临时当开漏 GPIO，
 * 发送 9 个 SCL 脉冲（让从机把剩余字节吐完、释放 SDA）+ 一个 STOP。
 * 之后由 sccb_device_reset() 里的 MX_I2C3_Init() 重新配置回 I2C3。 */
static void sccb_bus_recover(void)
{
    GPIO_InitTypeDef gpio = {0};
    uint32_t i;

    (void)HAL_I2C_DeInit(&hi2c3);

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    gpio.Mode  = GPIO_MODE_OUTPUT_OD;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

    gpio.Pin = GPIO_PIN_8;              /* PA8 = I2C3_SCL */
    HAL_GPIO_Init(GPIOA, &gpio);
    gpio.Pin = GPIO_PIN_9;              /* PC9 = I2C3_SDA */
    HAL_GPIO_Init(GPIOC, &gpio);

    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8, GPIO_PIN_SET);   /* 两线空闲为高 */
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_9, GPIO_PIN_SET);
    HAL_Delay(1U);

    for (i = 0U; i < 9U; i++)           /* 9 个 SCL 时钟脉冲 */
    {
        HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8, GPIO_PIN_RESET);
        HAL_Delay(1U);
        HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8, GPIO_PIN_SET);
        HAL_Delay(1U);
    }

    /* STOP：SCL 保持高时，SDA 产生一个低->高的跳变 */
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_9, GPIO_PIN_RESET);
    HAL_Delay(1U);
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8, GPIO_PIN_SET);
    HAL_Delay(1U);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_9, GPIO_PIN_SET);
    HAL_Delay(1U);
}

/* 一次 NAK 之后 HAL 的 hi2c3.State 可能停在 BUSY，
   先尝试总线恢复（同时把 SDA 从从机手里放出来），
   再用 DeInit + MX_I2C3_Init() 按 CubeMX 配置恢复外设和引脚。 */
static void sccb_device_reset(void)
{
    sccb_bus_recover();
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

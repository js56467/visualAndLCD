#include <stdio.h>
#include "i2c.h"
#include "bsp_sccb.h"
#include "mod_ov2640.h"
#include "ov2640_regs.h"

/* ============================================================
 * mod_ov2640.c  ---  OV2640 驱动层
 *
 * 关于 XCLK：本模块（ATK-OV2640 红板）自带 24MHz 有源晶振，
 *   XCLK 由模块自己产生，单片机【不需要】给它送时钟。
 *   官方 F407 例程里也只定义了 PWDN 和 RST 两个控制脚，
 *   全工程没有任何 MCO / TIM 输出时钟的代码 —— 与手册一致。
 *
 * 三个步骤，顺序不能乱：
 *   1) 上电时序：PWDN 拉低 -> 延时 -> RST 拉低 -> 延时 -> RST 拉高
 *   2) 软复位，然后读 ID 验证 SCCB 通不通
 *   3) 写官方寄存器表（SVGA 初始化），再切 RGB565，最后设输出尺寸
 *
 * 注意 OV2640 的寄存器分 bank：先写 0xFF 选 bank，
 * 0xFF=0x01 是 sensor 寄存器组（ID、软复位、帧率在这里），
 * 0xFF=0x00 是 DSP 寄存器组（尺寸、缩放在这里）。
 * 官方表里每条记录都是成对写的，所以表里的 0xFF 会自动切换 bank。
 * ============================================================ */

void mod_ov2640_pins_init(void)
{
    GPIO_InitTypeDef gpio;

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;

    /* PWDN：高=掉电，所以先给高，等会儿再拉低上电 */
    gpio.Pin = OV2640_PWDN_PIN;
    HAL_GPIO_Init(OV2640_PWDN_PORT, &gpio);
    HAL_GPIO_WritePin(OV2640_PWDN_PORT, OV2640_PWDN_PIN, GPIO_PIN_SET);

    /* RST：低=复位，空闲给低，等会儿再拉高 */
    gpio.Pin = OV2640_RST_PIN;
    HAL_GPIO_Init(OV2640_RST_PORT, &gpio);
    HAL_GPIO_WritePin(OV2640_RST_PORT, OV2640_RST_PIN, GPIO_PIN_RESET);
}

/* ------------------------------------------------------------
 * 整张表逐条写下去。
 *
 * 官方驱动的做法是【不看返回值，一路写到底】：
 *   个别寄存器写失败（比如保留寄存器）不会毁掉整个初始化。
 * 所以这里也【不中途返回】，只统计失败条数并打印前几条，
 * 让摄像头尽量跑起来，同时留下可诊断的信息。
 * 失败信息通过 printf 走 UART4（PA0=TX, PA1=RX, 115200）。
 * ------------------------------------------------------------ */
static uint32_t mod_ov2640_write_table(const uint8_t (*tbl)[2],
                                       uint32_t count,
                                       const char *tag)
{
    uint32_t i;
    uint32_t fail = 0U;

    for (i = 0U; i < count; i++)
    {
        if (bsp_sccb_write_reg(tbl[i][0], tbl[i][1]) != 0U)
        {
            fail++;
            if (fail <= 8U)
            {
                printf("[OV2640] %s #%lu reg=0x%02X val=0x%02X err=0x%lX\r\n",
                       tag,
                       (unsigned long)i,
                       (unsigned)tbl[i][0],
                       (unsigned)tbl[i][1],
                       (unsigned long)hi2c3.ErrorCode);
            }
        }
    }

    printf("[OV2640] %s: %lu entries, %lu failed\r\n",
           tag, (unsigned long)count, (unsigned long)fail);
    return fail;
}

uint8_t mod_ov2640_read_id(uint16_t *mid, uint16_t *pid)
{
    uint8_t hi = 0U;
    uint8_t lo = 0U;

    if ((mid == NULL) || (pid == NULL))
    {
        return 1U;
    }

    /* 先切到 sensor 寄存器组 */
    if (bsp_sccb_write_reg(0xFFU, 0x01U) != 0U) { return 2U; }

    if (bsp_sccb_read_reg(0x1CU, &hi) != 0U) { return 2U; }
    if (bsp_sccb_read_reg(0x1DU, &lo) != 0U) { return 2U; }
    *mid = ((uint16_t)hi << 8) | lo;

    if (bsp_sccb_read_reg(0x0AU, &hi) != 0U) { return 2U; }
    if (bsp_sccb_read_reg(0x0BU, &lo) != 0U) { return 2U; }
    *pid = ((uint16_t)hi << 8) | lo;

    return 0U;
}

/*
 * OV2640 的尺寸分三级，别搞混：
 *   ImageSize_Set : 传感器实际输出的分辨率（UXGA / SVGA 这些）
 *   ImageWin_Set  : 在这个分辨率里开窗（裁剪）
 *   SetOutSize    : DSP 最终往外吐的尺寸，任意，必须是 4 的倍数
 * 做预览只需要 SetOutSize：DSP 会把 SVGA 整帧缩放成我们要的尺寸。
 */
uint8_t mod_ov2640_set_out_size(uint16_t width, uint16_t height)
{
    uint16_t outw;
    uint16_t outh;
    uint8_t  temp;

    if ((width % 4U) != 0U)  { return 1U; }
    if ((height % 4U) != 0U) { return 2U; }

    outw = (uint16_t)(width  / 4U);
    outh = (uint16_t)(height / 4U);

    bsp_sccb_write_reg(0xFFU, 0x00U);
    bsp_sccb_write_reg(0xE0U, 0x04U);               /* 选 DSP 的寄存器组 */
    bsp_sccb_write_reg(0x5AU, (uint8_t)(outw & 0xFFU));
    bsp_sccb_write_reg(0x5BU, (uint8_t)(outh & 0xFFU));

    temp  = (uint8_t)((outw >> 8) & 0x03U);
    temp |= (uint8_t)((outh >> 6) & 0x04U);
    bsp_sccb_write_reg(0x5CU, temp);

    bsp_sccb_write_reg(0xE0U, 0x00U);
    return 0U;
}

/* ------------------------------------------------------------
 * DSP 开窗（裁剪）。寄存器位域照官方 OV2640_ImageWin_Set() 抄的：
 *   0x51/0x52   H_SIZE / V_SIZE 的低 8 位（单位是 4 像素）
 *   0x53/0x54   OFFX / OFFY 的低 8 位
 *   0x55        各字段的高位打包在一起
 *   0x57        H_SIZE 的最高位
 * 写之前 0xFF=0x00 选 DSP bank、0xE0=0x04 打开 DSP 写权限，
 * 写完 0xE0 关回去，否则后面的 sensor 寄存器会写不进去。
 * ------------------------------------------------------------ */
uint8_t mod_ov2640_imagewin_set(uint16_t offx, uint16_t offy,
                                uint16_t width, uint16_t height)
{
    uint16_t hsize;
    uint16_t vsize;
    uint8_t  temp;

    if ((width  % 4U) != 0U) { return 1U; }
    if ((height % 4U) != 0U) { return 2U; }
    if ((offx   % 4U) != 0U) { return 3U; }
    if ((offy   % 4U) != 0U) { return 4U; }

    hsize = (uint16_t)(width  / 4U);
    vsize = (uint16_t)(height / 4U);

    bsp_sccb_write_reg(0xFFU, 0x00U);
    bsp_sccb_write_reg(0xE0U, 0x04U);
    bsp_sccb_write_reg(0x51U, (uint8_t)(hsize & 0xFFU));
    bsp_sccb_write_reg(0x52U, (uint8_t)(vsize & 0xFFU));
    bsp_sccb_write_reg(0x53U, (uint8_t)(offx  & 0xFFU));
    bsp_sccb_write_reg(0x54U, (uint8_t)(offy  & 0xFFU));

    temp  = (uint8_t)((vsize >> 1) & 0x80U);
    temp |= (uint8_t)((offy  >> 4) & 0x70U);
    temp |= (uint8_t)((hsize >> 5) & 0x08U);
    temp |= (uint8_t)((offx  >> 8) & 0x07U);
    bsp_sccb_write_reg(0x55U, temp);

    bsp_sccb_write_reg(0x57U, (uint8_t)((hsize >> 2) & 0x80U));
    bsp_sccb_write_reg(0xE0U, 0x00U);
    return 0U;
}

static uint16_t s_crop_w = OV2640_SENSOR_W;
static uint16_t s_crop_h = OV2640_SENSOR_H;

uint8_t mod_ov2640_set_crop(uint16_t crop_w, uint16_t crop_h,
                            uint16_t out_w,  uint16_t out_h)
{
    uint16_t offx;
    uint16_t offy;
    uint8_t  ret;

    if ((crop_w == 0U) || (crop_h == 0U)) { return 5U; }
    if ((crop_w > OV2640_SENSOR_W) || (crop_h > OV2640_SENSOR_H)) { return 5U; }

    /* 居中取窗，并且按 4 像素对齐（寄存器单位就是 4 像素） */
    offx = (uint16_t)(((OV2640_SENSOR_W - crop_w) / 2U) & 0xFFFCU);
    offy = (uint16_t)(((OV2640_SENSOR_H - crop_h) / 2U) & 0xFFFCU);

    ret = mod_ov2640_imagewin_set(offx, offy, crop_w, crop_h);
    if (ret != 0U)
    {
        printf("[OV2640] imagewin fail ret=%u\r\n", (unsigned)ret);
        return 6U;
    }

    ret = mod_ov2640_set_out_size(out_w, out_h);
    if (ret != 0U)
    {
        printf("[OV2640] outsize fail ret=%u\r\n", (unsigned)ret);
        return 7U;
    }

    s_crop_w = crop_w;
    s_crop_h = crop_h;

    printf("[OV2640] crop %ux%u @ (%u,%u) -> out %ux%u\r\n",
           (unsigned)crop_w, (unsigned)crop_h,
           (unsigned)offx, (unsigned)offy,
           (unsigned)out_w, (unsigned)out_h);
    return 0U;
}

void mod_ov2640_get_crop(uint16_t *crop_w, uint16_t *crop_h)
{
    if (crop_w != NULL) { *crop_w = s_crop_w; }
    if (crop_h != NULL) { *crop_h = s_crop_h; }
}

/* 彩条测试图案：不依赖镜头和光照，专门用来验证 DCMI 采集链路 */
void mod_ov2640_set_colorbar(uint8_t on)
{
    uint8_t reg = 0U;

    bsp_sccb_write_reg(0xFFU, 0x01U);
    (void)bsp_sccb_read_reg(0x12U, &reg);
    reg &= (uint8_t)(~(1U << 1));
    if (on != 0U)
    {
        reg |= (uint8_t)(1U << 1);
    }
    bsp_sccb_write_reg(0x12U, reg);
}

uint8_t mod_ov2640_init(void)
{
    uint16_t mid = 0U;
    uint16_t pid = 0U;
    uint8_t  ret;
    uint32_t f1;
    uint32_t f2;
    uint32_t f3;
    uint32_t total;
    uint32_t cnt1;
    uint32_t cnt2;
    uint32_t cnt3;

    /* 1) 上电时序，参数照官方驱动 */
    mod_ov2640_pins_init();

    /* I2C3(PA8/PC9) 再确认一次开漏，CubeMX 生成的是 NOPULL，这里补内部上拉兜底 */

    HAL_GPIO_WritePin(OV2640_PWDN_PORT, OV2640_PWDN_PIN, GPIO_PIN_RESET);   /* 上电 */
    HAL_Delay(10U);

    HAL_GPIO_WritePin(OV2640_RST_PORT, OV2640_RST_PIN, GPIO_PIN_RESET);     /* 复位 */
    HAL_Delay(10U);
    HAL_GPIO_WritePin(OV2640_RST_PORT, OV2640_RST_PIN, GPIO_PIN_SET);       /* 运行 */
    HAL_Delay(10U);

    /* 2) 软复位，必须先回到 sensor bank */
    (void)bsp_sccb_write_reg(0xFFU, 0x01U);
    (void)bsp_sccb_write_reg(0x12U, 0x80U);
    HAL_Delay(120U);   /* 软复位后多等一会儿，官方是 50ms，这里放宽 */

    /* 3) 读 ID。这一步失败说明 SCCB 完全不通，后面全白搭 */
    ret = mod_ov2640_read_id(&mid, &pid);
    if (ret != 0U)
    {
        printf("[OV2640] SCCB no reply (reg=0x%02X/0x%02X)\r\n",
               (unsigned)0x1CU, (unsigned)0x0AU);
        return 3U;
    }

    printf("[OV2640] MID=0x%04X PID=0x%04X\r\n", (unsigned)mid, (unsigned)pid);

    if (mid != OV2640_MID)
    {
        return 1U;      /* 不是 OV2640（OV7670 的 MID 是 0x7FA2 之外的值） */
    }

    /* 4) 写传感器初始化表 + RGB565 格式表
     *
     * OV2640_USE_HI_RES = 0 : SVGA 800x600，传感器内部 2x2 隔点采样（细节减半，
     *                        但视野宽、帧率稳）—— 采用这一版
     * OV2640_USE_HI_RES = 1 : SXGA 1280x1024，每个像素都读（细节最高，但视野窄
     *                        到只有感光面的 3%，且要先写 yuv422 表）
     *
     * 两种模式后面都做同样的事：从画面中心裁 CROP_W x CROP_H，1:1 送出，
     * 所以屏幕上每个像素永远对应一个传感器像素，不做任何二次插值。
     */
#if (OV2640_USE_HI_RES != 0U)
    cnt1 = (uint32_t)(sizeof(ov2640_hi_init_reg_tbl) / sizeof(ov2640_hi_init_reg_tbl[0]));
    cnt2 = (uint32_t)(sizeof(ov2640_yuv422_reg_tbl)  / sizeof(ov2640_yuv422_reg_tbl[0]));
    cnt3 = (uint32_t)(sizeof(ov2640_rgb565_reg_tbl)  / sizeof(ov2640_rgb565_reg_tbl[0]));

    f1 = mod_ov2640_write_table(ov2640_hi_init_reg_tbl, cnt1, "sxga");
    f2 = mod_ov2640_write_table(ov2640_yuv422_reg_tbl,  cnt2, "yuv422");
    f3 = mod_ov2640_write_table(ov2640_rgb565_reg_tbl,  cnt3, "rgb565");
#else
    cnt1 = (uint32_t)(sizeof(ov2640_svga_init_reg_tbl) / sizeof(ov2640_svga_init_reg_tbl[0]));
    cnt2 = (uint32_t)(sizeof(ov2640_yuv422_reg_tbl)  / sizeof(ov2640_yuv422_reg_tbl[0]));
    cnt3 = (uint32_t)(sizeof(ov2640_rgb565_reg_tbl)  / sizeof(ov2640_rgb565_reg_tbl[0]));

    f1 = mod_ov2640_write_table(ov2640_svga_init_reg_tbl, cnt1, "svga");
    f2 = mod_ov2640_write_table(ov2640_yuv422_reg_tbl,  cnt2, "yuv422");
    f3 = mod_ov2640_write_table(ov2640_rgb565_reg_tbl,  cnt3, "rgb565");
#endif

    /* 5) centre crop at 1:1.
     *    CROP_W x CROP_H is cut straight out of the SXGA frame and sent out
     *    without any scaling, so one camera pixel equals one screen pixel.
     *    That is the sharpest picture this sensor can give on a 240 px wide
     *    panel: any smaller window just zooms in, it does not add detail. */
#if (OV2640_USE_CROP != 0U)
    (void)mod_ov2640_set_crop(OV2640_CROP_W, OV2640_CROP_H,
                              OV2640_OUT_W,  OV2640_OUT_H);
#else
    /* 全幅 -> 输出尺寸：不碰 ImageWin（保留初始化表里的默认全帧窗口），
     * 只改输出尺寸。这是之前能正常出图的那条路径。 */
    (void)mod_ov2640_set_out_size(OV2640_OUT_W, OV2640_OUT_H);
#endif

    /* 6) read the window / output registers back so the log shows what really
     *    landed in the sensor. */
    {
        uint8_t v[12];
        if (bsp_sccb_read_reg(0xFFU, &v[0]) == 0U)
        {
            (void)bsp_sccb_write_reg(0xFFU, 0x00U);
            (void)bsp_sccb_read_reg(0x51U, &v[1]);
            (void)bsp_sccb_read_reg(0x52U, &v[2]);
            (void)bsp_sccb_read_reg(0x5AU, &v[3]);
            (void)bsp_sccb_read_reg(0x5BU, &v[4]);
            (void)bsp_sccb_read_reg(0x5CU, &v[5]);
            (void)bsp_sccb_read_reg(0xC0U, &v[6]);
            (void)bsp_sccb_read_reg(0xC1U, &v[7]);
            printf("[OV2640] rb: 51=%02X 52=%02X 5A=%02X 5B=%02X 5C=%02X C0=%02X C1=%02X\r\n",
                   (unsigned)v[1], (unsigned)v[2], (unsigned)v[3], (unsigned)v[4],
                   (unsigned)v[5], (unsigned)v[6], (unsigned)v[7]);
        }
    }

    /* 大面积写失败 => SCCB 其实是坏的，只是读 ID 那几下侥幸成功 */
    total = cnt1 + cnt2 + cnt3;
    if ((f1 + f2 + f3) > (total / 2U))
    {
        printf("[OV2640] too many fails: %lu / %lu\r\n",
               (unsigned long)(f1 + f2 + f3), (unsigned long)total);
        return 3U;
    }

    printf("[OV2640] init OK (fail=%lu/%lu)\r\n",
           (unsigned long)(f1 + f2 + f3), (unsigned long)total);
    return 0U;
}

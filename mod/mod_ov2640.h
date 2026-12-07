#ifndef __MOD_OV2640_H
#define __MOD_OV2640_H

#include "main.h"
#include <stdint.h>

/* ============================================================
 * mod_ov2640.c  ---  OV2640 驱动层
 *
 * 寄存器表在 ov2640_regs.h 里，那是正点原子官方数据（原厂参数），
 * 不要手改。本文件只写 上电时序 + ID 校验 + 尺寸设置 这些流程。
 *
 * 接线（OV2640 模块 -> STM32F407VET6）：
 *   VCC         3.3V
 *   GND         GND         必须和 MCU 共地
 *   SCL         PB8         I2C1_SCL
 *   SDA         PB9         I2C1_SDA   （要从 PB7 挪过来）
 *   XCLK        PA8         MCO1 出 16MHz
 *   PCLK        PA6         DCMI_PIXCLK
 *   HREF/HSYNC  PA4         DCMI_HSYNC
 *   VSYNC       PB7         DCMI_VSYNC
 *   D0..D3      PC6 PC7 PC8 PC9
 *   D4          PE4
 *   D5          PB6
 *   D6          PE5
 *   D7          PE6
 *   PWDN        PC13        低=正常工作
 *   RST         PB5         低=复位
 * ============================================================ */

/* 控制脚：在 mod_ov2640_pins_init() 里运行时配置，
 * 这样 CubeMX 重新生成代码也不会把它们冲掉 */
#define OV2640_PWDN_PORT    ov2640_PWDN_GPIO_Port
#define OV2640_PWDN_PIN     ov2640_PWDN_Pin
#define OV2640_RST_PORT     ov2640_RST_GPIO_Port
#define OV2640_RST_PIN      ov2640_RST_Pin

/* 期望的芯片 ID */
#define OV2640_MID           0x7FA2U        /* 厂商 ID，寄存器 0x1C / 0x1D */
#define OV2640_PID           0x2642U        /* 产品 ID，寄存器 0x0A / 0x0B */

/* 输出分辨率。必须是 4 的倍数。
 * 为什么不是 240x320：一帧 RGB565 = 宽*高*2 字节，
 *   240*320*2 = 153600 字节，F407 只有 128KB SRAM，装不下。
 *   240*180*2 = 86400 字节，还装得下且横满屏。 */
#define OV2640_OUT_W         240U
#define OV2640_OUT_H         180U

/* 传感器初始化表跑的是什么分辨率（ov2640_svga_init_reg_tbl = 800x600）。
 * ImageWin 的坐标就是在这个坐标系里的像素坐标。 */
/* 传感器采样模式：
 *   0 = SVGA 800x600（内部隔点采样，视野宽，细节减半）
 *   1 = SXGA 1280x1024（全像素，细节最高，视野只有感光面的 3%）
 * 切换后裁剪仍按画面中心 + 1:1 送出，屏幕像素与传感器像素一一对应。 */
/* 是否从画面中心 1:1 裁剪：
 *   0 = 不裁剪，整幅 800x600 压缩成 240x180
 *       (能看见全貌，细节柔和)
 *   1 = 裁中间 240x180 直出 (每屏幕像素 = 一个感光像素，
 *       但视野只剩 30%，对不准就什么都看不到) */
#define OV2640_USE_CROP          1U

#define OV2640_USE_HI_RES        0U

#if (OV2640_USE_HI_RES != 0U)
#define OV2640_SENSOR_W          1280U
#define OV2640_SENSOR_H          1024U
#else
#define OV2640_SENSOR_W          800U
#define OV2640_SENSOR_H          600U
#endif
/* 中心裁剪窗口：越大视野越宽、越糊；越小越清晰、视野越窄
 *   CROP = 240x180  -> 输出 240x180，1:1 不缩放，最清晰，视野 30%
 *   CROP = 480x360  -> 输出 240x180，2:1 缩放，视野 60%
 *   CROP = 800x600  -> 输出 240x180，3.33:1 缩放，全视野，最糊
 * 必须都是 4 的倍数，这是 OV2640 的要求。 */
#define OV2640_CROP_W        400U
#define OV2640_CROP_H        300U

/* 驱动层函数 */
void    mod_ov2640_pins_init(void);
uint8_t mod_ov2640_init(void);              /* 0=成功，其他见下 */
uint8_t mod_ov2640_read_id(uint16_t *mid, uint16_t *pid);
uint8_t mod_ov2640_set_out_size(uint16_t width, uint16_t height);
/* DSP 开窗：在 SENSOR_W x SENSOR_H 里取 (offx,offy,crop_w,crop_h) 这块 */
uint8_t mod_ov2640_imagewin_set(uint16_t offx, uint16_t offy,
                                uint16_t width, uint16_t height);
/* 一步到位：从传感器中心取 crop_w x crop_h，再缩放成 out_w x out_h */
uint8_t mod_ov2640_set_crop(uint16_t crop_w, uint16_t crop_h,
                            uint16_t out_w,  uint16_t out_h);
/* 当前裁剪窗口 */
void    mod_ov2640_get_crop(uint16_t *crop_w, uint16_t *crop_h);
void    mod_ov2640_set_colorbar(uint8_t on);

/*
 * mod_ov2640_init() 返回值：
 *   0  成功
 *   1  厂商 ID 不对（SCCB 通了但不是 OV2640，或者 XCLK 没时钟）
 *   2  写寄存器表时 SCCB 出错
 *   3  SCCB 完全不通（查 PB8/PB9 接线、I2C1 有没有初始化）
 */

#endif

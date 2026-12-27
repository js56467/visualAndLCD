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
 *   GND         GND
 *   SCL         PA8         I2C3_SCL
 *   SDA         PC9         I2C3_SDA
 *   PCLK        PA6         DCMI_PIXCLK
 *   HREF/HSYNC  PA4         DCMI_HSYNC
 *   VSYNC       PB7         DCMI_VSYNC
 *   D0..D2      PC6 PC7 PC8
 *   D3          PE1
 *   D4          PE4
 *   D5          PB6
 *   D6          PE5
 *   D7          PE6
 *   PWDN        PC13        低=正常工作（CubeMX 配置）
 *   RST         PE0         低=复位（CubeMX 配置）
 * ============================================================ */

/* 控制脚（CubeMX gpio.c 已配置为输出，这里只引用宏） */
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
/* 是否从画面中心裁剪：
 *   0 = 不裁剪，整幅 800x600 压缩成 240x180
 *       (能看见全貌，细节柔和)
 *   1 = 裁中间一块再缩成 240x180（窗口大小看下面的 CROP_W/CROP_H） */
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
 *   CROP = 480x360  -> 输出 240x180，2:1 缩放，视野 60%（当前）
 *   CROP = 800x600  -> 输出 240x180，3.33:1 缩放，全视野，最糊
 * 必须都是 4 的倍数，这是 OV2640 的要求。 */
#define OV2640_CROP_W        480U
#define OV2640_CROP_H        360U

/* 驱动层函数 */
/* 完整初始化 OV2640（上电时序 -> 软复位 -> 读 ID -> 写寄存器表 -> 裁剪/输出尺寸）。
 * 参数：无
 * 返回：0=成功；1=厂商 ID 不对；3=SCCB 不通/写失败过多 */
uint8_t mod_ov2640_init(void);
/* 读厂商 ID 与产品 ID。
 * 参数：mid/pid 为输出指针（各 16 位，不能为 NULL）；
 * 返回：0=成功；1=入参为空；2=SCCB 通信失败 */
uint8_t mod_ov2640_read_id(uint16_t *mid, uint16_t *pid);
/* 设 DSP 输出尺寸。
 * 参数：width/height 输出宽高（必须是 4 的倍数）；
 * 返回：0=成功；1=宽度不合法；2=高度不合法 */
uint8_t mod_ov2640_set_out_size(uint16_t width, uint16_t height);
/* DSP 开窗：在 SENSOR_W x SENSOR_H 里取 (offx,offy,width,height) 这块。
 * 参数：offx/offy 窗口左上角；width/height 窗口宽高（都须为 4 的倍数）；
 * 返回：0=成功；1/2/3/4=宽/高/offx/offy 不合法 */
uint8_t mod_ov2640_imagewin_set(uint16_t offx, uint16_t offy,
                                uint16_t width, uint16_t height);
/* 一步到位：从传感器中心取 crop_w x crop_h，再缩成 out_w x out_h。
 * 参数：crop_w/crop_h 裁剪宽高；out_w/out_h 输出宽高（都须为 4 的倍数）；
 * 返回：0=成功；5=裁剪尺寸非法；6=imagewin 失败；7=输出尺寸失败 */
uint8_t mod_ov2640_set_crop(uint16_t crop_w, uint16_t crop_h,
                            uint16_t out_w,  uint16_t out_h);
/* 查询当前裁剪窗口尺寸。
 * 参数：crop_w/crop_h 输出指针（可传 NULL 表示不关心该值） */
void    mod_ov2640_get_crop(uint16_t *crop_w, uint16_t *crop_h);
/* 彩条测试图案开关。
 * 参数：on 1=打开彩条；0=关闭 */
void    mod_ov2640_set_colorbar(uint8_t on);

/*
 * mod_ov2640_init() 返回值：
 *   0  成功
 *   1  厂商 ID 不对（SCCB 通了但不是 OV2640，或者模块没供电/时钟）
 *   2  写寄存器表时 SCCB 出错（超过一半条目写失败）
 *   3  SCCB 完全不通（查 PA8/PC9 接线、I2C3 是否初始化）
 */

#endif

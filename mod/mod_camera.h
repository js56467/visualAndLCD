#ifndef __MOD_CAMERA_H
#define __MOD_CAMERA_H

#include "main.h"
#include <stdint.h>
#include "mod_ov2640.h"
#include "mod_st7789.h"

/* ============================================================
 * mod_camera.c  ---  DCMI 采图 + 推屏 + FreeRTOS 任务
 *
 * 数据流：
 *   OV2640 --D0~D7 + PCLK/HSYNC/VSYNC--> DCMI --DMA--> 内存 --SPI2--> ST7789
 *
 * 为什么一帧要 240x180：
 *   240*320*2 = 153600 字节，SRAM(128K) 装不下；
 *   240*180*2 =  86400 字节装得下，而且 240 正好等于屏宽，观感最好。
 * 240x180 居中显示，左右不留边，上下各留 70px。
 * ============================================================ */

#define CAM_W               OV2640_OUT_W        /* 240 */
#define CAM_H               OV2640_OUT_H        /* 180 */
#define CAM_PIXELS          (CAM_W * CAM_H)     /* 43200 像素 */
#define CAM_WORDS           (CAM_PIXELS / 2U)   /* 21600 个 32 位字 = 86400 字节 */

/* 居中显示时的左上角 */
#define CAM_POS_X           ((ST7789_WIDTH  - CAM_W) / 2U)      /* 0   */
#define CAM_POS_Y           ((ST7789_HEIGHT - CAM_H) / 2U)      /* 70  */

/*
 * 字节序修正开关：
 *   画面是竖条纹、每两个像素像换了位置 -> CAM_SWAP_HALFWORDS 改 1
 *   形状对但颜色不对（红的像蓝的）   -> CAM_SWAP_BYTES 改 1
 */
#define CAM_SWAP_HALFWORDS  0
#define CAM_SWAP_BYTES      1

/* 驱动层函数 */
/* 清零帧计数与完成标志（DCMI 取帧由 HAL 启动，这里不做外设初始化）
 * 参数：无；返回：无 */
void     mod_camera_init(void);
/* 采一帧 RGB565 图像到内部帧缓冲区，同步等到 DMA 完成或超时。
 * 参数：timeout_ms 等待的最长时间（毫秒）；
 * 返回：0=成功；1=DCMI 帧超时；2=HAL_DCMI_Start_DMA 返回错误。
 * 注意：成功后缓冲区不再被 DMA 写入，可直接给视觉层或推屏用。 */
uint8_t  mod_camera_grab(uint32_t timeout_ms);
/* 把最新一帧画到屏幕的 (x0,y0) 位置，大小为 CAM_W×CAM_H（240×180）。
 * 参数：x0, y0 屏幕左上角坐标（须保证 x0+CAM_W<=240、y0+CAM_H<=320）；
 * 返回：无 */
void     mod_camera_show(uint16_t x0, uint16_t y0);
/* 把最新一帧画在屏幕正中间：相当于 mod_camera_show(CAM_POS_X, CAM_POS_Y)。
 * 参数：无；返回：无 */
void     mod_camera_show_centre(void);
/* 返回从启动到现在 DCMI 完成回调累计了多少帧（用于判断采集是否在跑）
 * 参数：无；返回：累计帧数（uint32 溢出后回绕） */
uint32_t mod_camera_frame_count(void);
/* 最新一帧的像素指针（RGB565，共 CAM_W * CAM_H 个），给视觉层用；
 * 参数：无；返回：帧缓冲首地址（不会为 NULL）；
 * 不要在 mod_camera_grab 正在等 DMA 的时候读写这块内存。 */
const uint16_t *mod_camera_frame(void);

/* FreeRTOS 任务入口：先完整初始化屏幕（ST7789）和摄像头（OV2640），
 * 初始化失败时按错误码刷不同颜色并永久挂起；
 * 成功后进入“采图 -> 推屏 -> 红色目标检测/画框”的死循环。
 * 参数：params FreeRTOS 任务参数（当前未使用，传 NULL 即可）；
 * 返回：无（死循环不返回）。任务栈建议至少 1024 字，优先级 2。 */
void     camera_task(void *params);

#endif

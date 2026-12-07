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
 * 字节序修正开关。先都保持 0 烧一次，看画面再决定：
 *   画面是竖条纹、每两个像素像换了位置 -> CAM_SWAP_HALFWORDS 改 1
 *   形状对但颜色不对（红的像蓝的）   -> CAM_SWAP_BYTES 改 1
 */
#define CAM_SWAP_HALFWORDS  0
#define CAM_SWAP_BYTES      1

/* ===== DIAGNOSTIC BUILD ===== 
 * CAM_AUTO_SWEEP 1: every 3 s the byte order rotates through the 4 possible
 *   combinations, and a 24x24 marker in the top-left corner shows which one:
 *     RED   = order 0 (no swap)
 *     GREEN = order 1 (swap the two pixels inside each 32-bit word)
 *     BLUE  = order 2 (swap the two bytes inside each pixel)
 *     WHITE = order 3 (both of the above)
 *   Tell me the marker colour that produces the correct picture.
 * CAM_USE_COLORBAR 1: the sensor outputs its own internal colour bar instead
 *   of the real image. Lens / light / exposure do not matter, so if the bars
 *   look clean the whole data path (DCMI, DMA, SPI, LCD) is proven good.
 * Set BOTH back to 0 once the picture is correct.
 */
#define CAM_AUTO_SWEEP      0
#define CAM_USE_COLORBAR    0

/* 驱动层函数 */
void     mod_camera_init(void);
uint8_t  mod_camera_grab(uint32_t timeout_ms);      /* 0=成功 1=超时 2=HAL错 */
void     mod_camera_show(uint16_t x0, uint16_t y0);
void     mod_camera_show_centre(void);
uint32_t mod_camera_frame_count(void);
/* 最新一帧的像素指针（RGB565，共 CAM_W * CAM_H 个），给视觉层用 */
const uint16_t *mod_camera_frame(void);
void     mod_camera_set_order(uint8_t order);      /* 0..3 */
uint8_t  mod_camera_get_order(void);

/* FreeRTOS 任务：初始化屏幕和摄像头，然后一直 采图 -> 显示 */
void     camera_task(void *params);

#endif

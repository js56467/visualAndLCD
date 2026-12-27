#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "dcmi.h"
#include "mod_vision.h"
#include "mod_camera.h"
#include "mod_motor.h"
#include "mod_OLED.h"
#include "App_Camera.h"


extern const OLED_Font font_8x16;
extern QueueHandle_t g_xQueueCamera_Red_Pos;
struct Red_Pos_Queue red_pos;

void App_camera_Task(void* params){
	   uint8_t ret;

    (void)params;

    /* 1) 先初始化 LCD：放在任务里跑，是因为 mod_st7789_init() 里用了
     *    HAL_Delay()，必须等调度器启动后才能正常延时。 */
    mod_st7789_init();

    /* 2) 初始化摄像头。失败时整屏刷成纯色作为错误码：
     *      红色   = 3 : SCCB 无应答，传感器完全没反应
     *      黄色   = 1 : SCCB 正常但厂商 ID 不是 0x7FA2（可能缺 XCLK？）
     *      品红   = 2 : 寄存器表写到一半失败
     */
    ret = mod_ov2640_init();
    if (ret != 0U)
    {
        if (ret == 1U)      { mod_st7789_fill(ST7789_YELLOW);  }
        else if (ret == 2U) { mod_st7789_fill(ST7789_MAGENTA); }
        else                { mod_st7789_fill(ST7789_RED);     }
        for (;;)
        {
            vTaskDelay(pdMS_TO_TICKS(1000U));
        }
    }

    mod_camera_init();
    /* 主循环：采一帧 -> 推屏 -> 找红色目标 -> 画绿框 -> 限频打印重心。
     *   采图超时（mod_camera_grab 返回非 0）就整屏刷蓝，隔 200ms 再试，
     *   方便用肉眼区分“没采到帧”和“采到了但画面不对”。
     *   视觉部分只在 VIS_SHOW_BOX 打开时参与，关掉后只做纯预览。 */
	
    for (;;)
    { 
        if (mod_camera_grab(200U) == 0U)
        {
            mod_camera_show_centre();

#if VIS_SHOW_BOX
            {
                uint16_t bx = 0U, by = 0U, bw = 0U, bh = 0U;
                uint32_t px = 0U, total = 0U;
                uint8_t  avg_r = 0U, avg_g = 0U, avg_b = 0U;

                /* 找红色目标：fx/fy 重心，bx/by/bw/bh 外接矩形，px 该块像素数，
                 * total 整帧红色像素总数，avg_r/g/b 平均颜色。
                 * 坐标是帧坐标，画到屏上要加图像居中偏移 CAM_POS_X / CAM_POS_Y。 */
                if (mod_vision_find_red(&red_pos.fx, &red_pos.fy, &bx, &by, &bw, &bh,
                                        &px, &total, &avg_r, &avg_g, &avg_b) == 0U)
                {
					//有红色物体使能 没有红色物体失能 防止到中间了还在延续上一次速度继续转
					//mod_motor_enable(1);
					//mod_motor_enable(1);
					
                    mod_vision_draw_box((uint16_t)(CAM_POS_X + bx),
                                        (uint16_t)(CAM_POS_Y + by),
                                        bw, bh, ST7789_GREEN);
                //写队列
                xQueueSend(g_xQueueCamera_Red_Pos, &red_pos, 0);
                }
				  //mod_motor_disable(1);
				  //mod_motor_disable(2);
            }
#endif
        }
        else
        {
            /* 采图失败（DCMI 超时或 HAL 出错）：蓝屏提示，稍等再重试 */
            mod_st7789_fill(ST7789_BLUE);
            vTaskDelay(pdMS_TO_TICKS(200U));
        }
    }
}


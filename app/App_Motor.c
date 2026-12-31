#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "App_Motor.h"
#include "mod_motor.h"
#include "mod_OLED.h"
#include "App_Camera.h"

//fx属于0-240 fy属于0-180

extern const OLED_Font font_8x16;
extern QueueHandle_t g_xQueueCamera_Red_Pos;
struct Red_Pos_QueueReceive Receive_Red_Pos;


void App_Motor_Task(void *params){
	vTaskDelay(3000);
    mod_motor_init();
	while(1){
	//读队列
	xQueueReceive(g_xQueueCamera_Red_Pos, &Receive_Red_Pos, portMAX_DELAY);
	//OLED_ShowNum(0U, 0U, Receive_Red_Pos.fx,&font_8x16);
	//OLED_ShowNum(0U, 2U, Receive_Red_Pos.fy,&font_8x16);
	mod_motor_pid_control(&Receive_Red_Pos.fx,&Receive_Red_Pos.fy);

		
	//OLED_Clear();

	}
}

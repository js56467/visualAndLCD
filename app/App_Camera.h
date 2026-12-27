#ifndef _APP_CAMERA_H
#define _APP_CAMERA_H

#include <stdint.h>

/* 摄像头任务通过队列发给电机任务的目标信息 */
struct Red_Pos_Queue
{
    uint16_t fx;
    uint16_t fy;
};

void App_camera_Task(void* params);

#endif

#ifndef __APP_Motor
#define __APP_Motor

struct Red_Pos_QueueReceive
{
    uint16_t fx;
    uint16_t fy;
};

void App_Motor_Task(void *params);


#endif

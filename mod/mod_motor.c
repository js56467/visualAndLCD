#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"
#include "can.h"
#include "bsp_motor_can.h"
#include "mod_at24c256.h"
#include "mod_camera.h"
#include "mod_oled.h"
#include "mod_motor.h"

extern const OLED_Font font_8x16;

volatile int Motor1_NowPosition = 0;
volatile int Motor2_NowPosition = 0;
volatile uint8_t Position_IntFlag1 = 0; //位置中断标志位，1表示收到位置数据，0表示未收到
volatile uint8_t Position_IntFlag2 = 0; //位置中断标志位，1表示收到位置数据，0表示未收到

static uint8_t s_cmd[EMM_CMD_MAX];   /* 全局发送缓冲，避免占栈 */
volatile static float Motor1_Init_Angle=0;
volatile static float Motor2_Init_Angle=0;

/* CAN1 接收中断回调：解析电机 1/2 的 0x36 位置帧（DLC=7：36 符号 4 字节位置 6B），
 * 更新 NowPosition/Init_Angle 并置位位置标志。
 * 参数：hcan  CAN 句柄（本工程只处理 CAN1）；
 * 返回：无 */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan){

    if(hcan->Instance == CAN1)
    {
        CAN_RxHeaderTypeDef RxHeader;
        uint8_t RxData[8];

        //接收数据
        HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &RxHeader, RxData);

        //处理接收到的数据
        if((RxHeader.ExtId >>8) == 0x01&&RxHeader.IDE==CAN_ID_EXT) //电机1+拓展帧
        {
            //处理数据
            //收到实时位置数据
            if(RxHeader.DLC==7&&RxData[0]==0x36&&RxData[6]==0x6B){
                //解析位置数据
                 Motor1_NowPosition = (RxData[2]<<24)|(RxData[3]<<16)|(RxData[4]<<8)|RxData[5];
				//位置取反
				if(RxData[1]==0x01){
				Motor1_NowPosition=-Motor1_NowPosition;
				}
                Position_IntFlag1 = 1; //设置位置中断标志位
				Motor1_Init_Angle = (float)Motor1_NowPosition * 360.0f / 65536.0f;   /* -360 ~ +360° */
				
            }
        }


        if((RxHeader.ExtId >>8) == 0x02&&RxHeader.IDE==CAN_ID_EXT) //电机2+拓展帧
        {
            if(RxHeader.DLC==7&&RxData[0]==0x36&&RxData[6]==0x6B){
                //解析位置数据
                 Motor2_NowPosition = (RxData[2]<<24)|(RxData[3]<<16)|(RxData[4]<<8)|RxData[5];
				//位置取反
				if(RxData[1]==0x01){
				Motor2_NowPosition=-Motor2_NowPosition;
				}
                Position_IntFlag2 = 1; //设置位置中断标志位
				Motor2_Init_Angle = (float)Motor2_NowPosition * 360.0f / 65536.0f;   /* -360 ~ +360° */
				
            }
        }
        //根据实际需求进行处理，例如存储、解析等
    }

}


/**************************底层发送格式**************************/
/*
 * 发一条 Emm 命令
 * 参数：motor_addr  电机地址（1 或 2）；
 *       func        功能码（F3=使能, F6=速度, FD=位置, FE=急停, 36=读位置）；
 *       data        参数缓冲（不含地址、功能码、0x6B），可传 NULL（data_len=0 时）；
 *       data_len    参数字节数；
 * 返回：无。
 *
 * 最终字节序列：[func][data...][0x6B] —— 地址只放在扩展帧 ID 高字节
 * 例：使能 = F3 AB 01 00 6B（5 字节）
 *     速度 100RPM = F6 00 00 64 0A 00 6B（7 字节）
 */
void mod_emm_send(uint8_t motor_addr, uint8_t func, uint8_t *data, uint8_t data_len)
{
    uint8_t paket = 0;
    uint8_t offset = 0;
    uint8_t payload_len = (uint8_t)(data_len + 1U);  /* 数据 + 0x6B，不含功能码 */
    uint8_t frame[8];

    s_cmd[0] = func;
    for (uint8_t i = 0; i < data_len; i++) s_cmd[i + 1U] = data[i];
    s_cmd[data_len + 1U] = 0x6BU;

    while (offset < payload_len)
    {
        uint8_t chunk = (uint8_t)((payload_len - offset > 7U) ? 7U : (payload_len - offset));

        frame[0] = func;                                  /* 每帧开头都是功能码 */
        for (uint8_t i = 0; i < chunk; i++)
            frame[i + 1U] = s_cmd[1U + offset + i];

        uint32_t t0 = HAL_GetTick();
        while (HAL_CAN_GetTxMailboxesFreeLevel(&hcan1) == 0U)
        {
            if (HAL_GetTick() - t0 > 20U) { printf("emm send timeout\r\n"); break; }
        }
        bsp_motor_can_send(((uint32_t)motor_addr << 8) | paket,
                           frame, (uint8_t)(chunk + 1U));
        paket++;
        offset += chunk;
    }
}



/**************************驱动功能代码**************************/

/*
 * 速度模式
 * 发: [addr] F6 [dir] [velH] [velL] [acc] [snF] 6B
 *
 * 参数：addr  电机地址（1 或 2）；
 *       dir   0 = 正转 CW，1 = 反转 CCW；
 *       rpm   转速 0~3000（电机轴 RPM，本函数内部限到 20）；
 *       acc   加速度档位 0~255，0 = 瞬间跳变（会失步）；
 * 返回：无。
 *
 * 这是"一直转"模式。想让它停就发 rpm = 0。
 */
void mod_motor_setvel(uint8_t addr, uint8_t dir, uint16_t rpm, uint8_t acc)
{
    uint8_t p[5];       /* 5 个参数 */

	//限速
	if(rpm>20){
	rpm=20;
	}
	
    p[0] = (dir != 0U) ? 0x01U : 0x00U;      /* 方向 */
    p[1] = (uint8_t)(rpm >> 8);              /* 转速高字节 */
    p[2] = (uint8_t)(rpm & 0xFFU);           /* 转速低字节 */
    p[3] = acc;                              /* 加速度档位 */
    p[4] = 0x00U;                            /* 多机同步标志，单机填 0 */

	
    mod_emm_send(addr, 0xF6U, p, 5U);
}

/* 电机使能（F3 AB 01 00 6B）。
 * 参数：addr  电机地址（1 或 2）；返回：无 */
void mod_motor_enable(uint8_t addr){
uint8_t p[3]={0xABU,0x01U,0x00U}; //使能
mod_emm_send(addr,0xF3U,p,3);
}

/* 电机失能（F3 AB 00 00 6B）。
 * 参数：addr  电机地址（1 或 2）；返回：无 */
void mod_motor_disable(uint8_t addr){
uint8_t p[3]={0xABU,0x00U,0x00U}; //失能
mod_emm_send(addr,0xF3U,p,3);
}


/* 立即停止（FE 98 00 6B）。
 * 参数：addr  电机地址（1 或 2）；返回：无 */
void mod_motor_stop(uint8_t addr)
{
    uint8_t p[2];

    p[0] = 0x98;
    p[1] = 0x00U;

    mod_emm_send(addr, 0xFEU, p, 2U);
}

/* 将当前位置清零（0A 6D 6B），即把当前位置设为 0°。
 * 参数：addr  电机地址（1 或 2）；返回：无 */
void mod_motor_setposzero(uint8_t addr){
uint8_t p[1]={0x6DU};
mod_emm_send(addr,0x0A,p,1);
}

/* 相对当前位置旋转指定角度（FD 位置模式，Emm 固件）。
 * 参数：addr  电机地址（1 或 2）；
 *       angle 旋转角度（度）：>=0 按 CCW 正转，<0 按 CW 反转；
 *             内部按 3200 脉冲/圈换算；
 * 返回：无 */
void mod_motor_rotateangle(uint8_t addr,int angle){
uint8_t p[10]={0};
uint32_t pulses=0;
if(angle<0){angle=-angle;p[0]=0x00;} else if(angle>=0) {p[0]=0x01;};  //负正转 负逆转
pulses = (uint32_t)(angle * 3200.0f / 360.0f + 0.5f);

//速度固定为10 
p[1]=0x00;//速度
p[2]=0x0A;//速度
p[3]=0x00;//加速度
p[4]=(uint8_t)(pulses>>24);
p[5]=(uint8_t)(pulses>>16);
p[6]=(uint8_t)(pulses>>8);
p[7]=(uint8_t)pulses;  //脉冲数
p[8]=0x02;//运动模式 相对实时位置
p[9]=0x00;//多机同步标志 一起运动
mod_emm_send(addr,0xFD,p,10);

}


/* 发送读实时位置命令（36 6B）—— 发一次电机回一次，结果在 CAN 接收回调里解析。
 * 参数：addr  电机地址（1 或 2）；返回：无 */
void mod_motor_readpos_sendcmd(uint8_t addr){
mod_emm_send(addr,0x36,0,0);
}

/* 电机模块初始化：配置 CAN 过滤器/启动 CAN，并对两台电机执行失能+使能复位状态。
 * 参数：无；返回：无 */
void mod_motor_init(void){
    bsp_motor_can_init();
	vTaskDelay(1);
    mod_motor_disable(1);
	vTaskDelay(1);
    mod_motor_enable(1);
	vTaskDelay(1);
    mod_motor_disable(2);
	vTaskDelay(1);
    mod_motor_enable(2);
}

//pid闭环 通过得到的位置进行对电机的方向速度控制
void mod_motor_pid_control(uint16_t *fx,uint16_t *fy){

//目标值就是中心   实际值  误差值
static uint16_t target_x=OV2640_OUT_W/2,target_y=OV2640_OUT_H/2;
uint16_t now_x=*fx,now_y=*fy;
static int16_t error_x0=0,error_x1=0,errorint_x=0,error_y0=0,error_y1=0,errorint_y=0;
static int16_t output_x=0,output_y=0;

static float Kpx=0.1f,kix=0.01f,Kdx=0.001f,  Kpy=0.1f,kiy=0.01f,Kdy=0.001f; //比例系数

//对x轴进行pid计算
error_x1=error_x0; //上一次的偏差
error_x0=target_x-now_x; //这一次的偏差
errorint_x+=error_x0;//误差求和

//对y轴进行pid计算
error_y1=error_y0; //上一次的偏差
error_y0=target_y-now_y; //这一次的偏差
errorint_y+=error_y0;//误差求和

output_x=Kpx*error_x0+kix*errorint_x+Kdx*(error_x0-error_x1); 
output_y=Kpy*error_y0+kiy*errorint_y+Kdy*(error_y0-error_y1); 

 //积分限幅
 //对x
 if(errorint_x>100) errorint_x=100;
 if(errorint_x<-100) errorint_x=-100;
 //对y
 if(errorint_y>100) errorint_y=100;
 if(errorint_y<-100) errorint_y=-100;
 //OLED_ShowNum(0,4,output_x,&font_8x16);  //得到output_x属于-15-15之间
 //OLED_ShowNum(0,6,output_y,&font_8x16);  //得到output_y属于-15-15之间
	
	//设置速度最大为2
	if(output_x>2){
	output_x=2;
	}else if(output_x<-2){
	output_x=-2;
	}
	if(output_y>2){
	output_y=2;
	}else if(output_y<-2){
	output_y=-2;
	}
	
    //先判断是不是在中心点附近 如果在中心点附近就不转动电机 直接速度为0
		if((*fx>=(OV2640_OUT_W/2-5)&&*fx<=(OV2640_OUT_W/2+5)))
		{
			output_x=0;
			mod_motor_setvel(1,0,0,10);
		 }
		else if (*fy>=(OV2640_OUT_H/2-5)&&*fy<=(OV2640_OUT_H/2+5)){
		output_y=0;
		mod_motor_setvel(2,0,0,10);
		}
        else {
        //入果不在中心点的话进行控制

        //对管x轴电机进行控制
        if(output_x>=0){
            mod_motor_setvel(1,0,output_x,10); 
        }else if(output_x<=0){
            mod_motor_setvel(1,1,-output_x,10); 
        }
        
        //对管x轴电机进行控制
        if(output_y>=0){
            mod_motor_setvel(2,1,output_y,10); 
        }else if(output_y<=0){
            mod_motor_setvel(2,0,-output_y,10); 
        }
    }
 }





/* 电机任务：初始化电机后先转 20° 测试，再每隔 50ms 轮询一次电机 1 的位置，
 * 收到位置帧后把角度显示到 OLED。
 * 参数：params  FreeRTOS 任务参数，固定传 NULL（未使用）；
 * 返回：无（死循环，不会返回）。 */
void mod_motor_task(void *params){
    mod_motor_init();
	mod_motor_rotateangle(0x01,-20);
	mod_motor_rotateangle(0x02,-20);
	vTaskDelay(2000);
    while(1){
		mod_motor_readpos_sendcmd(1); //发一次电机回一次
		mod_motor_readpos_sendcmd(2); //发一次电机回一次
        if(Position_IntFlag1==1){
			//OLED_Clear();
           OLED_ShowNum(0,0,Motor1_Init_Angle,&font_8x16);
			//写入角度  eeprom进行回到初始值失败 因为读位置初始值永远为电机内部的0 所以每次都要手动设置位置 加上eeprom擦除次数有限
            //mod_at24c256_write(MOTOR1_INIT_POS_ADD,(uint8_t*)&Motor1_Init_Angle,sizeof(Motor1_Init_Angle));
            Position_IntFlag1=0; //清除标志位
        }
	    //mod_motor_setvel(1,1,1,10);
		vTaskDelay(50);
    }

}

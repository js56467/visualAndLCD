#include "main.h"
#include "bsp_motor_can.h"
#include "can.h"

/* ============================================================
 * bsp_motor_can.c  ---  CAN1 底层初始化与发送（ZDT 闭环步进电机）
 *
 * 硬件：CAN1（RX=PA11、TX=PA12，500kbps，CubeMX 的 MX_CAN1_Init()
 * 负责位定时与外设初始化）；外接 CAN 收发器/分析仪。
 * 本文件只做两件事：
 *   1) bsp_motor_can_init()：配置验收过滤器（全收）、启动 CAN、
 *      打开 RX FIFO0 消息挂起中断（接收回调在别的文件处理）；
 *   2) bsp_motor_can_send()：按扩展帧发出一条数据帧（最多 8 字节）。
 * 帧格式约定（ZDT Emm 固件手册 4.2 节）：
 *   扩展帧 ID = (地址 << 8) | 包号，包号从 0 开始；
 *   数据 = [功能码][参数...][0x6B 校验码]，地址不放进数据区。
 * ============================================================ */

void bsp_motor_can_init(void){
  CAN_FilterTypeDef sFilterConfig={0};
    sFilterConfig.FilterBank = 0; // 过滤器编号 0-13，共 14 个过滤器
    sFilterConfig.FilterMode = CAN_FILTERMODE_IDMASK; // 选择掩码模式
    sFilterConfig.FilterScale = CAN_FILTERSCALE_32BIT; // 32 位过滤尺度

    sFilterConfig.FilterIdHigh = 0x0000;
    sFilterConfig.FilterIdLow = 0x0000;
    // 掩码全 0：任何位都不需要匹配，即全部接收（调试电机时最省事）；
    // 要只收某个地址的帧，把掩码对应位改成 1 即可。
    sFilterConfig.FilterMaskIdHigh = 0x0000;
    sFilterConfig.FilterMaskIdLow = 0x0000;

    // 使用哪一个接收队列：FIFO0
    sFilterConfig.FilterFIFOAssignment = CAN_FILTER_FIFO0;

    // 使能过滤器
    sFilterConfig.FilterActivation = ENABLE;
    sFilterConfig.SlaveStartFilterBank = 0;

    HAL_CAN_ConfigFilter(&hcan1, &sFilterConfig);

    HAL_CAN_Start(&hcan1);

	// 开启接收挂起中断：收到帧后进 HAL_CAN_RxFifo0MsgPendingCallback
	HAL_CAN_ActivateNotification(&hcan1, CAN_IT_RX_FIFO0_MSG_PENDING);  /* 外设侧使能 */
}


/* 发送一条 CAN 扩展数据帧。
 * 参数：
 *   extid：29 位扩展帧 ID，ZDT 电机命令为 (地址<<8)|包号；
 *   data ：数据指针，最多 8 字节；
 *   len  ：数据长度（>8 会被截成 8）。
 * 说明：使用 HAL_CAN_AddTxMessage 写入空闲发送邮箱，不等发送完成；
 * 若邮箱满会直接返回但不重试，电机命令建议周期发送。 */
void bsp_motor_can_send(uint32_t extid,uint8_t *data,uint8_t len){
CAN_TxHeaderTypeDef TxHeader={0};
uint32_t TxMailbox=0;
	// 最多 8 字节
	if(len>8){
	len=8;
	}

TxHeader.ExtId=extid;
TxHeader.DLC=len;
TxHeader.IDE=CAN_ID_EXT;            // 扩展帧（ZDT 固定要求）
TxHeader.RTR=CAN_RTR_DATA;          // 数据帧
TxHeader.TransmitGlobalTime=DISABLE;

HAL_CAN_AddTxMessage(&hcan1, &TxHeader, data,&TxMailbox);
}

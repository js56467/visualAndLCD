#ifndef __bsp_motor_can_h
#define __bsp_motor_can_h

/* CAN1 底层（ZDT 闭环步进电机）：先配置过滤器并启动 CAN，再发扩展帧。
 * CAN1 外设本身（PA11=RX、PA12=TX、500kbps）由 CubeMX 的
 * MX_CAN1_Init() 初始化；本层不做外设初始化。 */
/* 配置全收过滤器、启动 CAN、打开 RX FIFO0 接收中断。
 * 参数：无 */
void bsp_motor_can_init(void);
/* 发送一帧 CAN 扩展数据帧。
 * 参数：exdid 29 位扩展帧 ID（= (地址<<8)|包号）；
 *       data  数据指针，最多 8 字节（第一字节功能码、最后 0x6B）；
 *       len   数据长度，>8 会被截成 8； */
void bsp_motor_can_send(uint32_t exdid,uint8_t *data,uint8_t len);

#endif

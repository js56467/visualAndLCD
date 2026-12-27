#ifndef __MOD_MOTOR_H
#define __MOD_MOTOR_H

#include "main.h"

#define EMM_CMD_MAX 13



/* 发一条 Emm 命令：motor_addr 电机地址，func 功能码，
 * data 参数缓冲（可 NULL），data_len 参数字节数 */
void mod_emm_send(uint8_t motor_addr,uint8_t func,uint8_t *data,uint8_t data_len);
/* 速度模式。
 * 参数：addr 电机地址，dir 0=CW/1=CCW，rpm 转速(0~3000，内部限 20)，
 *       acc 加速度档位(0~255)；返回：无 */
void mod_motor_setvel(uint8_t addr, uint8_t dir, uint16_t rpm, uint8_t acc);
void mod_motor_enable(uint8_t addr);
void mod_motor_disable(uint8_t addr);
void mod_motor_init(void);
void mod_motor_pid_control(uint16_t *fx,uint16_t *fy);
void mod_motor_task(void *params);

#endif

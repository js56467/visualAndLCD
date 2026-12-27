#include <stdio.h>
#include "main.h"
#include "mod_ch340.h"
#include "usart.h"

/* ============================================================
 * mod_ch340.c  ---  printf 重定向到 UART4（接 CH340 USB 转串口）
 *
 * 用 Keil AC5 的普通 C 库时，printf 最终会调用 fputc()，
 * 这里把 fputc 重定义成把字节从 huart4 发出去（PA0=TX、PA1=RX，115200）。
 * UART4 由 CubeMX 的 MX_UART4_Init() 初始化，本文件不做外设初始化。
 * 注意：HAL_UART_Transmit 是阻塞发送、超时 100ms；不要在中断里大量 printf。
 * ============================================================ */

/* printf 的底层输出：把 1 个字符从 UART4 发出去。
 * 参数：ch  要输出的字符（截成 8 位发送）；
 *       f   标准库传入的流指针，本实现不使用；
 * 返回：原样返回 ch（标准 fputc 约定）。 */
int fputc(int ch, FILE *f)
{
    uint8_t c = (uint8_t)ch;
    HAL_UART_Transmit(&huart4, &c, 1, 100);
    return ch;
}


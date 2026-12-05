#ifndef __SERIAL_H
#define __SERIAL_H

#include <stdio.h>

/**
  * 串口模块：主机通信（USART2，9600 8N1）
  * 引脚：PA2 = USART2_TX（接主机 RX），PA3 = USART2_RX（内部上拉）
  * 协议：主机 → 本机单字节指令（B/H/P/L/R），本机 → 主机 ASCII 行
  *       （PWR:OK / PWR:LOW / PWR:FAULT / BRK），详见 main.c 头部注释
  * 接收：RXNE 中断收单字节，置标志位，主循环轮询 Serial_GetRxFlag 读取
  */

void Serial_Init(void);					// USART2 初始化（9600 8N1 + 接收中断）
void Serial_SendByte(uint8_t Byte);			// 发送一个字节（阻塞等待发送完成）
void Serial_SendArray(uint8_t *Array, uint16_t Length);	// 发送字节数组
void Serial_SendString(char *String);		// 发送字符串（遇 '\0' 结束）
void Serial_SendNumber(uint32_t Number, uint8_t Length);	// 发送数字的十进制各位
void Serial_Printf(char *format, ...);		// 格式化打印（printf 已重定向到 USART2）

uint8_t Serial_GetRxFlag(void);				// 获取接收标志位（读后自动清零），收到数据返回 1
uint8_t Serial_GetRxData(void);				// 获取接收到的数据字节

#endif

#ifndef __KEY_H
#define __KEY_H

/**
  * 按键模块：4 个独立按键（低电平有效，内部上拉）
  * 引脚：PB10 = 键1，PB11 = 键2，PA11 = 键3，PA12 = 键4
  * 用法：Key_Tick 需每 1ms 调用一次（20ms 消抖，松手触发），Key_GetNum 读后清零
  */

void Key_Init(void);			// 按键 GPIO 初始化（上拉输入）
uint8_t Key_GetNum(void);		// 获取按键键码（读后自动清零），无按键返回 0
void Key_Tick(void);			// 按键扫描节拍函数，必须每 1ms 调用一次

#endif

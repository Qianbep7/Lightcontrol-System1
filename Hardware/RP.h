#ifndef __RP_H
#define __RP_H

/**
  * 电位器模块：4 路旋钮电位器采集（ADC2）
  * 引脚：PA2 = RP1，PA3 = RP2，PA4 = RP3，PA5 = RP4（模拟输入）
  */

void RP_Init(void);				// ADC2 初始化（软件触发单次转换模式）
uint16_t RP_GetValue(uint8_t n);	// 读取指定电位器的 AD 值，n = 1~4，返回范围：0~4095

#endif

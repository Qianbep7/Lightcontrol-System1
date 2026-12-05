#ifndef __AD_H
#define __AD_H

/**
  * AD 模块：电池电压采样
  * 引脚：PA0 = ADC1_IN0，外接 30kΩ 上臂接 Vbat、10kΩ 下臂接 GND 分压，
  *       3.3V 满量程对应 Vbat ≈ 13.2V（换算见 Power.c）
  */

void AD_Init(void);				// ADC1 初始化（软件触发单次转换模式）
uint16_t AD_GetValue(void);		// 软件触发一次转换并返回结果，范围：0~4095

#endif

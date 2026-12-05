#ifndef __ENCODER_H
#define __ENCODER_H

/**
  * 编码器模块：正交编码器测速/测角
  * 引脚：PA6 = TIM3_CH1，PA7 = TIM3_CH2（TIM3 编码器接口模式 TI12）
  */

void Encoder_Init(void);	// 编码器初始化（TIM3 编码器接口模式）
int16_t Encoder_Get(void);	// 获取并清零增量值：返回自上次调用以来的计数增量

#endif

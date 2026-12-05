#ifndef __SONIC_H
#define __SONIC_H

#define SONIC_COUNT		8			// 超声波传感器路数

void Sonic_Init(void);						// 初始化 Trig 引脚 + TIM2 输入捕获
void Sonic_Cycle(void);						// 轮询测量一路（阻塞 ≤30ms），8 路循环往复
uint16_t Sonic_GetDistance(uint8_t idx);	// 获取指定方向的距离（cm），0 = 无回波
uint16_t Sonic_GetMinDistance(void);		// 获取 8 路中的最小有效距离（cm），全无回波返回 0

#endif

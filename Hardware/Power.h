#ifndef __POWER_H
#define __POWER_H

typedef enum
{
	POWER_OK = 0,		// 电源正常：绿 LED（PA1）亮
	POWER_LOW,			// 低电：低电指示灯（PB8）亮
	POWER_FAULT			// 故障：红 LED（PA12）亮，并向主机发送刹车请求
} Power_State_t;

void Power_Init(void);
void Power_Update(void);					// 主循环中反复调用，内部按 50ms 周期采样
Power_State_t Power_GetState(void);			// 获取当前电源状态
uint16_t Power_GetVoltage(void);			// 获取最近一次电池电压（mV）

#endif

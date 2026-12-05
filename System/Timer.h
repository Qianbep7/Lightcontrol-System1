#ifndef __TIMER_H
#define __TIMER_H

void Timer_Init(void);

extern volatile uint32_t Timer_TickMs;	// 系统节拍（ms），TIM1 更新中断内自增，可用于定时/闪烁

#endif

#ifndef __DELAY_H
#define __DELAY_H

/**
  * 延时模块：基于 SysTick 的阻塞式延时
  * 注意：主循环中应优先使用 Timer_TickMs 节拍实现非阻塞定时，
  *       本模块仅用于初始化或测试等允许阻塞的场合
  */

void Delay_us(uint32_t us);	// 微秒级延时，范围：0~233015
void Delay_ms(uint32_t ms);	// 毫秒级延时，范围：0~4294967295
void Delay_s(uint32_t s);	// 秒级延时，范围：0~4294967295

#endif

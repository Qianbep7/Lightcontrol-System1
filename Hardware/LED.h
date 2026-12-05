#ifndef __LED_H
#define __LED_H

/**
  * LED 模块：板载调试 LED（PC13，低电平点亮）
  * 注意：本项目产品业务中未使用此板载 LED，
  *       产品指示灯（电源状态三色灯）见 Power.c
  */

void LED_Init(void);			// LED 初始化（PC13 推挽输出，默认熄灭）
void LED_ON(void);				// 点亮（PC13 置低）
void LED_OFF(void);				// 熄灭（PC13 置高）
void LED_Turn(void);			// 状态翻转

#endif

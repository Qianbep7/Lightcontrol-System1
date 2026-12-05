#ifndef __PWM_H
#define __PWM_H


#define PWM_POS_DUTY_MAX	500			// 示廓灯最大占空比：50%（‰）


void PWM_Init(void);

void PWM_SetHead(uint16_t Duty);					// 大灯（PA8/PA9，TIM1_CH1/CH2）
void PWM_SetTail(uint16_t Duty);					// 尾灯/刹车灯（PA10/PA11，TIM1_CH3/CH4）
void PWM_SetPos(uint16_t Duty);					// 示廓灯（PA6/PA7，TIM3_CH1/CH2），上限 PWM_POS_DUTY_MAX（50%）
void PWM_SetDist(uint16_t Red, uint16_t Green);		// 距离灯（PB0 红 / PB1 绿，TIM3_CH3/CH4）
void PWM_SetTurn(uint8_t LeftOn, uint8_t RightOn);	// 转向灯（PB6/PB7，TIM4_CH1/CH2）

#endif

#include "stm32f10x.h"                  // Device header

volatile uint32_t Timer_TickMs;			// 系统节拍计数器，TIM1 更新中断每 1ms 自增一次

void Timer_Init(void)
{
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_TIM1, ENABLE);

	TIM_InternalClockConfig(TIM1);

	TIM_TimeBaseInitTypeDef TIM_TimeBaseInitStructure;
	TIM_TimeBaseInitStructure.TIM_ClockDivision = TIM_CKD_DIV1;
	TIM_TimeBaseInitStructure.TIM_CounterMode = TIM_CounterMode_Up;
	TIM_TimeBaseInitStructure.TIM_Period = 1000 - 1;			// ARR = 999
	TIM_TimeBaseInitStructure.TIM_Prescaler = 72 - 1;			// 72MHz / 72 / 1000 = 1kHz
	TIM_TimeBaseInitStructure.TIM_RepetitionCounter = 0;
	TIM_TimeBaseInit(TIM1, &TIM_TimeBaseInitStructure);

	TIM_ClearFlag(TIM1, TIM_FLAG_Update);
	TIM_ITConfig(TIM1, TIM_IT_Update, ENABLE);

	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);

	NVIC_InitTypeDef NVIC_InitStructure;
	NVIC_InitStructure.NVIC_IRQChannel = TIM1_UP_IRQn;
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
	NVIC_Init(&NVIC_InitStructure);

	TIM_Cmd(TIM1, ENABLE);
}

/**
  * 函    数：TIM1 更新中断函数（1kHz，即 1ms 节拍）
  * 参    数：无
  * 返 回 值：无
  * 注意事项：TIM1 时基同时作为大灯/刹车灯 PWM 的基频（见 PWM.c），
  *           此中断只做节拍计数，不涉及灯光控制
  */
void TIM1_UP_IRQHandler(void)
{
	if (TIM_GetITStatus(TIM1, TIM_IT_Update) == SET)
	{
		Timer_TickMs++;										// 节拍自增
		TIM_ClearITPendingBit(TIM1, TIM_IT_Update);			// 清除中断标志位
	}
}

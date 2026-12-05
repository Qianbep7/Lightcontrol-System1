#include "stm32f10x.h"                  // Device header

/**
  * 灯光 PWM 驱动模块
  * ---------------------------------------------------------------------------
  * 所有灯光 PWM 频率均为 1kHz，占空比参数范围 0~1000（‰），0 = 0%，1000 = 100%
  *
  * TIM1（APB2，72MHz）：时基由 Timer_Init 配置（ARR=999，PSC=71），本模块在此
  *                      时基上配置输出比较通道，并负责使能高级定时器主输出 MOE
  *   CH1 = PA8   大灯 L（PT4115 DIM）
  *   CH2 = PA9   大灯 R（PT4115 DIM）
  *   CH3 = PA10  尾灯/刹车灯 L（PT4115 DIM）
  *   CH4 = PA11  尾灯/刹车灯 R（PT4115 DIM）
  * TIM3（APB1，定时器时钟 72MHz）：时基本模块自行配置（ARR=999，PSC=71 → 1kHz）
  *   CH1 = PA6   示廓灯 L（AO3400A）
  *   CH2 = PA7   示廓灯 R（AO3400A）
  *   CH3 = PB0   距离灯 红阳极（双色共阴 LED）
  *   CH4 = PB1   距离灯 绿阳极（双色共阴 LED）
  * TIM4（APB1，定时器时钟 72MHz）：时基本模块自行配置（ARR=999，PSC=71 → 1kHz）
  *   CH1 = PB6   转向灯 L（AO3400A）
  *   CH2 = PB7   转向灯 R（AO3400A）
  */

void PWM_Init(void)
{
	/*开启时钟*/
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB, ENABLE);	// GPIOA、GPIOB
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_TIM1, ENABLE);	// TIM1（APB2）
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3 | RCC_APB1Periph_TIM4, ENABLE);	// TIM3、TIM4（APB1）

	/*GPIO初始化：PWM输出引脚均配置为复用推挽输出*/
	GPIO_InitTypeDef GPIO_InitStructure;
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;			// 复用推挽输出（受定时器外设控制）
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;

	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8 | GPIO_Pin_9 | GPIO_Pin_10 | GPIO_Pin_11;	// PA8~PA11：大灯、尾灯/刹车灯
	GPIO_Init(GPIOA, &GPIO_InitStructure);
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_6 | GPIO_Pin_7;	// PA6、PA7：示廓灯
	GPIO_Init(GPIOA, &GPIO_InitStructure);
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1;	// PB0、PB1：距离灯红/绿
	GPIO_Init(GPIOB, &GPIO_InitStructure);
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_6 | GPIO_Pin_7;	// PB6、PB7：转向灯
	GPIO_Init(GPIOB, &GPIO_InitStructure);

	/*时基单元初始化：1kHz（72MHz / 72 / 1000）*/
	TIM_TimeBaseInitTypeDef TIM_TimeBaseInitStructure;
	TIM_TimeBaseInitStructure.TIM_ClockDivision = TIM_CKD_DIV1;		// 时钟分频，选择不分频（只影响滤波器时钟）
	TIM_TimeBaseInitStructure.TIM_CounterMode = TIM_CounterMode_Up;	// 计数器模式，选择向上计数
	TIM_TimeBaseInitStructure.TIM_Period = 1000 - 1;				// ARR = 999
	TIM_TimeBaseInitStructure.TIM_Prescaler = 72 - 1;				// PSC = 71
	TIM_TimeBaseInitStructure.TIM_RepetitionCounter = 0;			// 重复计数器，高级定时器才会用到
	TIM_TimeBaseInit(TIM1, &TIM_TimeBaseInitStructure);				// 与 Timer_Init 的 TIM1 时基参数一致，重复配置无影响
	TIM_TimeBaseInit(TIM3, &TIM_TimeBaseInitStructure);
	TIM_TimeBaseInit(TIM4, &TIM_TimeBaseInitStructure);

	/*输出比较初始化：PWM模式1，极性高，初始占空比 0（全灭）*/
	TIM_OCInitTypeDef TIM_OCInitStructure;
	TIM_OCStructInit(&TIM_OCInitStructure);						// 结构体初始化，给未赋值的成员一个默认值
	TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_PWM1;			// 输出比较模式，选择PWM模式1
	TIM_OCInitStructure.TIM_OCPolarity = TIM_OCPolarity_High;	// 输出极性，选择为高
	TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;	// 输出使能
	TIM_OCInitStructure.TIM_Pulse = 0;							// 初始CCR = 0，占空比 0%

	TIM_OC1Init(TIM1, &TIM_OCInitStructure);	// TIM1 CH1：PA8 大灯 L
	TIM_OC2Init(TIM1, &TIM_OCInitStructure);	// TIM1 CH2：PA9 大灯 R
	TIM_OC3Init(TIM1, &TIM_OCInitStructure);	// TIM1 CH3：PA10 尾灯/刹车灯 L
	TIM_OC4Init(TIM1, &TIM_OCInitStructure);	// TIM1 CH4：PA11 尾灯/刹车灯 R

	TIM_OC1Init(TIM3, &TIM_OCInitStructure);	// TIM3 CH1：PA6 示廓灯 L
	TIM_OC2Init(TIM3, &TIM_OCInitStructure);	// TIM3 CH2：PA7 示廓灯 R
	TIM_OC3Init(TIM3, &TIM_OCInitStructure);	// TIM3 CH3：PB0 距离灯 红
	TIM_OC4Init(TIM3, &TIM_OCInitStructure);	// TIM3 CH4：PB1 距离灯 绿

	TIM_OC1Init(TIM4, &TIM_OCInitStructure);	// TIM4 CH1：PB6 转向灯 L
	TIM_OC2Init(TIM4, &TIM_OCInitStructure);	// TIM4 CH2：PB7 转向灯 R

	/*高级定时器必须使能主输出，否则 TIM1 所有通道不输出*/
	TIM_CtrlPWMOutputs(TIM1, ENABLE);

	/*定时器使能*/
	TIM_Cmd(TIM1, ENABLE);
	TIM_Cmd(TIM3, ENABLE);
	TIM_Cmd(TIM4, ENABLE);
}

/**
  * 函    数：设置大灯占空比
  * 参    数：Duty 占空比，范围：0~1000（‰）
  * 返 回 值：无
  */
void PWM_SetHead(uint16_t Duty)
{
	TIM_SetCompare1(TIM1, Duty);		// PA8 大灯 L
	TIM_SetCompare2(TIM1, Duty);		// PA9 大灯 R
}

/**
  * 函    数：设置尾灯/刹车灯占空比
  * 参    数：Duty 占空比，范围：0~1000（‰）
  * 返 回 值：无
  * 注意事项：需求规定尾灯常亮 30%（300），刹车时 100%（1000）
  */
void PWM_SetTail(uint16_t Duty)
{
	TIM_SetCompare3(TIM1, Duty);		// PA10 尾灯/刹车灯 L
	TIM_SetCompare4(TIM1, Duty);		// PA11 尾灯/刹车灯 R
}

/**
  * 函    数：设置示廓灯占空比
  * 参    数：Duty 占空比，范围：0~1000（‰）
  * 返 回 值：无
  */
void PWM_SetPos(uint16_t Duty)
{
	TIM_SetCompare1(TIM3, Duty);		// PA6 示廓灯 L
	TIM_SetCompare2(TIM3, Duty);		// PA7 示廓灯 R
}

/**
  * 函    数：设置距离灯（双色共阴 LED）红/绿占空比
  * 参    数：Red   红色占空比，范围：0~1000（‰）
  * 参    数：Green 绿色占空比，范围：0~1000（‰）
  * 返 回 值：无
  * 注意事项：红绿同时点亮即为混色（黄、橙等），红绿均为0则全灭
  */
void PWM_SetDist(uint16_t Red, uint16_t Green)
{
	TIM_SetCompare3(TIM3, Red);			// PB0 距离灯 红
	TIM_SetCompare4(TIM3, Green);		// PB1 距离灯 绿
}

/**
  * 函    数：设置转向灯开关
  * 参    数：LeftOn  左转向灯开关，范围：0~1
  * 参    数：RightOn 右转向灯开关，范围：0~1
  * 返 回 值：无
  * 注意事项：闪烁逻辑由业务层（main.c）控制，本函数只负责点亮/熄灭
  */
void PWM_SetTurn(uint8_t LeftOn, uint8_t RightOn)
{
	TIM_SetCompare1(TIM4, LeftOn  ? 1000 : 0);	// PB6 转向灯 L
	TIM_SetCompare2(TIM4, RightOn ? 1000 : 0);	// PB7 转向灯 R
}

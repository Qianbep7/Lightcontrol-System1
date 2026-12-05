#include "stm32f10x.h"                  // Device header
#include "Sonic.h"

/**
  * 超声波测距模块（8 路 HC-SR04）
  * ---------------------------------------------------------------------------
  * 回波线：4 路回波经二极管“线或”汇合，每路带 1k/3k 分压 + 10k 下拉，
  *         分别接入 TIM2 输入捕获（完全重映射）：
  *   COM_A = PA15（TIM2_CH1）：前左 + 后左
  *   COM_B = PB3 （TIM2_CH2）：正前 + 正后
  *   COM_C = PB10（TIM2_CH3）：前右 + 后右
  *   COM_D = PB11（TIM2_CH4）：左 + 右
  * 同一条回波线上挂了两路传感器，因此必须一次只触发一路，测完再触发下一路。
  * TIM2 时基：72MHz / 72 = 1MHz，即 1µs/计数；声速按 340m/s，
  *            距离 cm = 回波时间(µs) / 58
  */

#define SONIC_TIMEOUT_US	30000		// 单次测量超时 30ms（对应约 5m，HC-SR04 量程约 4m）

/* 单路传感器定义：Trig 引脚 + 回波所在 TIM2 捕获通道 */
typedef struct
{
	GPIO_TypeDef *TrigPort;				// Trig 引脚所在的 GPIO 端口
	uint16_t TrigPin;					// Trig 引脚号
	uint8_t EchoCh;						// 回波线对应的 TIM2 捕获通道（1~4）
} Sonic_Sensor_t;

/* 8 路传感器表（对照 PA/PB 引脚表） */
static const Sonic_Sensor_t Sonic_Sensors[SONIC_COUNT] =
{
	{GPIOB, GPIO_Pin_13, 2},			// 正前	PB13	→ COM_B（TIM2_CH2）
	{GPIOA, GPIO_Pin_4,  2},			// 正后	PA4		→ COM_B（TIM2_CH2）
	{GPIOB, GPIO_Pin_12, 1},			// 前左	PB12	→ COM_A（TIM2_CH1）
	{GPIOA, GPIO_Pin_5,  1},			// 后左	PA5		→ COM_A（TIM2_CH1）
	{GPIOB, GPIO_Pin_14, 3},			// 前右	PB14	→ COM_C（TIM2_CH3）
	{GPIOB, GPIO_Pin_4,  3},			// 后右	PB4		→ COM_C（TIM2_CH3）
	{GPIOB, GPIO_Pin_15, 4},			// 左	PB15	→ COM_D（TIM2_CH4）
	{GPIOB, GPIO_Pin_5,  4},			// 右	PB5		→ COM_D（TIM2_CH4）
};

static uint16_t Sonic_Distance[SONIC_COUNT];	// 各路距离（cm），0 = 无回波
static uint8_t Sonic_Index;						// 当前测量的一路

/* 捕获通道 → 读取 CCR 值 */
static uint16_t Sonic_GetCapture(uint8_t ch)
{
	switch (ch)
	{
		case 1: return TIM_GetCapture1(TIM2);
		case 2: return TIM_GetCapture2(TIM2);
		case 3: return TIM_GetCapture3(TIM2);
		default: return TIM_GetCapture4(TIM2);
	}
}

/* 捕获通道 → 获取捕获标志位 */
static FlagStatus Sonic_GetCCFlag(uint8_t ch)
{
	switch (ch)
	{
		case 1: return TIM_GetFlagStatus(TIM2, TIM_FLAG_CC1);
		case 2: return TIM_GetFlagStatus(TIM2, TIM_FLAG_CC2);
		case 3: return TIM_GetFlagStatus(TIM2, TIM_FLAG_CC3);
		default: return TIM_GetFlagStatus(TIM2, TIM_FLAG_CC4);
	}
}

/* 捕获通道 → 清除捕获标志位 */
static void Sonic_ClearCCFlag(uint8_t ch)
{
	switch (ch)
	{
		case 1: TIM_ClearFlag(TIM2, TIM_FLAG_CC1); break;
		case 2: TIM_ClearFlag(TIM2, TIM_FLAG_CC2); break;
		case 3: TIM_ClearFlag(TIM2, TIM_FLAG_CC3); break;
		default: TIM_ClearFlag(TIM2, TIM_FLAG_CC4); break;
	}
}

/* 捕获通道 → 设置捕获边沿（CCxP 同时决定捕获极性） */
static void Sonic_SetPolarity(uint8_t ch, uint16_t polarity)
{
	switch (ch)
	{
		case 1: TIM_OC1PolarityConfig(TIM2, polarity); break;
		case 2: TIM_OC2PolarityConfig(TIM2, polarity); break;
		case 3: TIM_OC3PolarityConfig(TIM2, polarity); break;
		default: TIM_OC4PolarityConfig(TIM2, polarity); break;
	}
}

/* 微秒级延时（基于 TIM2 计数，1µs/计数） */
static void Sonic_DelayUs(uint16_t us)
{
	uint16_t start = TIM2->CNT;
	while ((uint16_t)(TIM2->CNT - start) < us);
}

/**
  * 函    数：阻塞测量一路传感器
  * 参    数：idx 传感器序号（0~7，与 Sonic_Sensors 表一致）
  * 返 回 值：距离（cm），2~500；0 表示无回波（超时）
  */
static uint16_t Sonic_Measure(uint8_t idx)
{
	const Sonic_Sensor_t *s = &Sonic_Sensors[idx];
	uint8_t ch = s->EchoCh;
	uint16_t t_rise, t_fall, width;

	/*配置为上升沿捕获，清标志，计数器清零（单次测量 < 65ms，不会溢出）*/
	Sonic_SetPolarity(ch, TIM_ICPolarity_Rising);
	Sonic_ClearCCFlag(ch);
	TIM_SetCounter(TIM2, 0);

	/*Trig 触发脉冲：HC-SR04 要求 ≥10µs，这里取 20µs*/
	GPIO_SetBits(s->TrigPort, s->TrigPin);
	Sonic_DelayUs(20);
	GPIO_ResetBits(s->TrigPort, s->TrigPin);

	/*等待回波上升沿（回波起始），超时 30ms*/
	while (Sonic_GetCCFlag(ch) == RESET)
	{
		if (TIM2->CNT >= SONIC_TIMEOUT_US) { return 0; }
	}
	t_rise = Sonic_GetCapture(ch);

	/*配置为下降沿捕获，清标志*/
	Sonic_SetPolarity(ch, TIM_ICPolarity_Falling);
	Sonic_ClearCCFlag(ch);

	/*等待回波下降沿（回波结束），超时 30ms*/
	while (Sonic_GetCCFlag(ch) == RESET)
	{
		if (TIM2->CNT >= SONIC_TIMEOUT_US) { return 0; }
	}
	t_fall = Sonic_GetCapture(ch);

	/*回波宽度(µs) → 距离(cm)：cm = t × 340 / 20000 = t / 58*/
	width = t_fall - t_rise;
	if (width < 116) { return 0; }			// 宽度过窄（<2cm），视为无效
	width = width / 58;
	if (width > 500) { width = 500; }		// 上限钳位
	return width;
}

/**
  * 函    数：初始化 8 路超声波
  * 参    数：无
  * 返 回 值：无
  */
void Sonic_Init(void)
{
	uint8_t i;

	/*开启时钟*/
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB, ENABLE);	// GPIOA、GPIOB
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO, ENABLE);	// AFIO（重映射需要）
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);	// TIM2

	/*关闭 JTAG，释放 PA15 / PB3 / PB4（保留 SWD：PA13 / PA14 调试口不受影响）*/
	GPIO_PinRemapConfig(GPIO_Remap_SWJ_JTAGDisable, ENABLE);
	/*TIM2 完全重映射：CH1→PA15，CH2→PB3，CH3→PB10，CH4→PB11*/
	GPIO_PinRemapConfig(GPIO_FullRemap_TIM2, ENABLE);

	/*GPIO初始化：Trig 推挽输出，初始低电平*/
	GPIO_InitTypeDef GPIO_InitStructure;
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;

	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_4 | GPIO_Pin_5;					// PA4 正后，PA5 后左
	GPIO_Init(GPIOA, &GPIO_InitStructure);
	GPIO_ResetBits(GPIOA, GPIO_Pin_4 | GPIO_Pin_5);

	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_4 | GPIO_Pin_5 | GPIO_Pin_12
	                             | GPIO_Pin_13 | GPIO_Pin_14 | GPIO_Pin_15;	// PB4 后右，PB5 右，PB12 前左，PB13 正前，PB14 前右，PB15 左
	GPIO_Init(GPIOB, &GPIO_InitStructure);
	GPIO_ResetBits(GPIOB, GPIO_Pin_4 | GPIO_Pin_5 | GPIO_Pin_12
	                    | GPIO_Pin_13 | GPIO_Pin_14 | GPIO_Pin_15);

	/*GPIO初始化：回波捕获输入（下拉，外部亦有 10k 下拉）*/
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPD;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_15;								// PA15 COM_A
	GPIO_Init(GPIOA, &GPIO_InitStructure);
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_3 | GPIO_Pin_10 | GPIO_Pin_11;	// PB3 COM_B，PB10 COM_C，PB11 COM_D
	GPIO_Init(GPIOB, &GPIO_InitStructure);

	/*TIM2 时基单元：1µs/计数（72MHz / 72）*/
	TIM_TimeBaseInitTypeDef TIM_TimeBaseInitStructure;
	TIM_TimeBaseInitStructure.TIM_ClockDivision = TIM_CKD_DIV1;
	TIM_TimeBaseInitStructure.TIM_CounterMode = TIM_CounterMode_Up;
	TIM_TimeBaseInitStructure.TIM_Period = 65535;					// 计满 65535 溢出（单次测量内不会溢出）
	TIM_TimeBaseInitStructure.TIM_Prescaler = 72 - 1;				// 1MHz
	TIM_TimeBaseInitStructure.TIM_RepetitionCounter = 0;
	TIM_TimeBaseInit(TIM2, &TIM_TimeBaseInitStructure);

	/*输入捕获初始化：4 个通道，初始为上升沿捕获，带滤波抗干扰*/
	TIM_ICInitTypeDef TIM_ICInitStructure;
	TIM_ICInitStructure.TIM_ICPolarity = TIM_ICPolarity_Rising;
	TIM_ICInitStructure.TIM_ICSelection = TIM_ICSelection_DirectTI;
	TIM_ICInitStructure.TIM_ICPrescaler = TIM_ICPSC_DIV1;
	TIM_ICInitStructure.TIM_ICFilter = 0x0F;

	TIM_ICInitStructure.TIM_Channel = TIM_Channel_1;
	TIM_ICInit(TIM2, &TIM_ICInitStructure);							// PA15 COM_A
	TIM_ICInitStructure.TIM_Channel = TIM_Channel_2;
	TIM_ICInit(TIM2, &TIM_ICInitStructure);							// PB3  COM_B
	TIM_ICInitStructure.TIM_Channel = TIM_Channel_3;
	TIM_ICInit(TIM2, &TIM_ICInitStructure);							// PB10 COM_C
	TIM_ICInitStructure.TIM_Channel = TIM_Channel_4;
	TIM_ICInit(TIM2, &TIM_ICInitStructure);							// PB11 COM_D

	/*TIM2 使能*/
	TIM_Cmd(TIM2, ENABLE);

	/*距离表清零*/
	for (i = 0; i < SONIC_COUNT; i ++)
	{
		Sonic_Distance[i] = 0;
	}

	/*上电先扫一遍并丢弃结果：排除个别 HC-SR04 上电瞬间的假回波*/
	for (i = 0; i < SONIC_COUNT; i ++)
	{
		Sonic_Measure(i);
	}
}

/**
  * 函    数：轮询测量一路（阻塞 ≤30ms），8 路循环往复
  * 参    数：无
  * 返 回 值：无
  * 注意事项：应在主循环中反复调用，每调用一次测量一路并自动切换到下一路
  */
void Sonic_Cycle(void)
{
	Sonic_Distance[Sonic_Index] = Sonic_Measure(Sonic_Index);
	Sonic_Index ++;
	if (Sonic_Index >= SONIC_COUNT) { Sonic_Index = 0; }
}

/**
  * 函    数：获取指定方向的距离
  * 参    数：idx 传感器序号（0~7，与 Sonic_Sensors 表一致）
  * 返 回 值：距离（cm），0 = 无回波
  */
uint16_t Sonic_GetDistance(uint8_t idx)
{
	if (idx >= SONIC_COUNT) { return 0; }
	return Sonic_Distance[idx];
}

/**
  * 函    数：获取 8 路中的最小有效距离
  * 参    数：无
  * 返 回 值：最小有效距离（cm），全部无回波返回 0
  * 注意事项：距离灯以最近障碍物的距离变色；若只想看前方，可在此函数中
  *           只遍历前向的传感器（如 0 正前、2 前左、4 前右）
  */
uint16_t Sonic_GetMinDistance(void)
{
	uint8_t i;
	uint16_t min = 0;
	for (i = 0; i < SONIC_COUNT; i ++)
	{
		if (Sonic_Distance[i] != 0 && (min == 0 || Sonic_Distance[i] < min))
		{
			min = Sonic_Distance[i];
		}
	}
	return min;
}

#include "stm32f10x.h"                  // Device header
#include "AD.h"
#include "Serial.h"
#include "Timer.h"
#include "Power.h"

/**
  * 电源监测模块
  * ---------------------------------------------------------------------------
  * 电池电压采样：PA0（ADC1_IN0），30kΩ 上臂接 Vbat，10kΩ 下臂接 GND，
  *               Vbat = ADC值 × 3300 / 4095 × 4，3.3V 满量程对应 Vbat ≈ 13.2V
  * 指示灯：
  *   PA1  绿 LED：电源正常
  *   PA12 红 LED：电源故障
  *   PB8  低电指示灯（引脚表标注黄 LED，需求描述为蓝灯，颜色以实际灯珠为准）
  * 故障处理：向主机发送刹车请求 "BRK\r\n"（进入故障时立即发送，故障期间
  *           每 1s 重复发送，防止丢帧；是否由本机直接刹车见 main.c 的
  *           FAULT_AUTO_BRAKE 宏）
  */

/* ==================== 电压阈值（mV），可按实际电源调整 ==================== */
#define VBAT_NORMAL_MIN_MV	10800		// Vbat < 10.8V：进入低电状态（蓝灯）
#define VBAT_LOW_MIN_MV		 9600		// Vbat < 9.6V ：进入故障状态（红灯 + 请求主机刹车）
#define VBAT_HYST_MV		  200		// 状态切换迟滞带，防止临界抖动
#define VBAT_OV_FAULT_MV	13200		// Vbat ≥ 13.2V（ADC 饱和）：过压故障；
										// 不需要过压保护时，将此值改为 20000 即可禁用

/* ==================== 采样参数 ==================== */
#define POWER_SAMPLE_MS		50			// 电压采样周期（ms）
#define POWER_AVG_N			8			// 均值滤波点数
#define POWER_DEBOUNCE_N	3			// 连续 N 次同一判定才切换状态
#define POWER_FAULT_BRAKE_EN	1		// 故障时是否向主机发送刹车请求

static Power_State_t Power_State = POWER_OK;	// 当前状态
static Power_State_t Power_Candidate = POWER_OK;	// 候选状态（消抖中）
static uint8_t Power_CandidateCnt;				// 候选状态连续出现次数
static uint32_t Power_LastSampleTick;			// 上次采样的节拍
static uint32_t Power_LastBrakeTxTick;			// 上次发送刹车请求的节拍
static uint16_t Power_VoltageMv;				// 最近一次电池电压（mV）

/* 按当前状态刷新三颗指示灯 */
static void Power_UpdateLED(void)
{
	GPIO_WriteBit(GPIOA, GPIO_Pin_1,  (Power_State == POWER_OK)    ? Bit_SET : Bit_RESET);	// 绿：电源正常
	GPIO_WriteBit(GPIOA, GPIO_Pin_12, (Power_State == POWER_FAULT) ? Bit_SET : Bit_RESET);	// 红：电源故障
	GPIO_WriteBit(GPIOB, GPIO_Pin_8,  (Power_State == POWER_LOW)   ? Bit_SET : Bit_RESET);	// 蓝/黄：低电
}

/**
  * 函    数：电源监测初始化
  * 参    数：无
  * 返 回 值：无
  */
void Power_Init(void)
{
	/*开启时钟*/
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);	// PA1 绿，PA12 红
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);	// PB8 低电

	/*指示灯 GPIO：推挽输出，初始全灭*/
	GPIO_InitTypeDef GPIO_InitStructure;
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_1 | GPIO_Pin_12;		// PA1、PA12
	GPIO_Init(GPIOA, &GPIO_InitStructure);
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8;					// PB8
	GPIO_Init(GPIOB, &GPIO_InitStructure);
	GPIO_ResetBits(GPIOA, GPIO_Pin_1 | GPIO_Pin_12);
	GPIO_ResetBits(GPIOB, GPIO_Pin_8);

	/*电池电压采样 ADC（PA0，ADC1_IN0）*/
	AD_Init();

	/*按当前状态（POWER_OK）刷新指示灯：上电正常时绿灯立即点亮，不依赖状态切换*/
	Power_UpdateLED();
}

/**
  * 函    数：电源监测更新（主循环中反复调用，内部按 POWER_SAMPLE_MS 周期执行）
  * 参    数：无
  * 返 回 值：无
  */
void Power_Update(void)
{
	uint32_t sum = 0;
	uint8_t i;
	Power_State_t next;

	/*按周期执行采样，其余时间直接返回*/
	if ((int32_t)(Timer_TickMs - Power_LastSampleTick) < POWER_SAMPLE_MS) { return; }
	Power_LastSampleTick = Timer_TickMs;

	/*多次采样取平均，换算成 mV（sum ≤ 8×4095，×13200 不会溢出 uint32）*/
	for (i = 0; i < POWER_AVG_N; i ++)
	{
		sum += AD_GetValue();
	}
	Power_VoltageMv = (uint16_t)(sum * 13200 / (POWER_AVG_N * 4095));

	/*状态判定（带迟滞）*/
	next = Power_State;
	switch (Power_State)
	{
		case POWER_OK:
			if (Power_VoltageMv < VBAT_NORMAL_MIN_MV) { next = POWER_LOW; }				// 欠压
			else if (Power_VoltageMv >= VBAT_OV_FAULT_MV) { next = POWER_FAULT; }		// 过压
			break;
		case POWER_LOW:
			if (Power_VoltageMv < VBAT_LOW_MIN_MV) { next = POWER_FAULT; }				// 继续跌落 → 故障
			else if (Power_VoltageMv >= VBAT_NORMAL_MIN_MV + VBAT_HYST_MV) { next = POWER_OK; }	// 回升 → 正常
			break;
		case POWER_FAULT:
			/*先确认过压已解除，再按电压回退到正常/低电*/
			if (Power_VoltageMv < VBAT_OV_FAULT_MV - VBAT_HYST_MV)
			{
				if (Power_VoltageMv >= VBAT_NORMAL_MIN_MV + VBAT_HYST_MV) { next = POWER_OK; }
				else if (Power_VoltageMv >= VBAT_LOW_MIN_MV + VBAT_HYST_MV) { next = POWER_LOW; }
			}
			break;
	}

	/*消抖：候选状态需连续出现 POWER_DEBOUNCE_N 次才正式切换*/
	if (next != Power_Candidate)
	{
		Power_Candidate = next;
		Power_CandidateCnt = 0;
	}
	else if (Power_Candidate != Power_State && ++ Power_CandidateCnt >= POWER_DEBOUNCE_N)
	{
		Power_State = Power_Candidate;
		Power_UpdateLED();

		/*状态切换时向主机上报一次*/
		switch (Power_State)
		{
			case POWER_OK:	Serial_SendString("PWR:OK\r\n");	break;
			case POWER_LOW:	Serial_SendString("PWR:LOW\r\n");	break;
			case POWER_FAULT:
				Serial_SendString("PWR:FAULT\r\n");
				if (POWER_FAULT_BRAKE_EN)					// 故障：立即请求主机刹车
				{
					Serial_SendString("BRK\r\n");
					Power_LastBrakeTxTick = Timer_TickMs;
				}
				break;
		}
	}

	/*故障期间周期性重复发送刹车请求（防丢帧）*/
	if (POWER_FAULT_BRAKE_EN && Power_State == POWER_FAULT
		&& (int32_t)(Timer_TickMs - Power_LastBrakeTxTick) >= 1000)
	{
		Power_LastBrakeTxTick = Timer_TickMs;
		Serial_SendString("BRK\r\n");
	}
}

/**
  * 函    数：获取当前电源状态
  * 参    数：无
  * 返 回 值：电源状态，见 Power_State_t
  */
Power_State_t Power_GetState(void)
{
	return Power_State;
}

/**
  * 函    数：获取最近一次电池电压
  * 参    数：无
  * 返 回 值：电池电压（mV）
  */
uint16_t Power_GetVoltage(void)
{
	return Power_VoltageMv;
}
